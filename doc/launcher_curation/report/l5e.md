# L5e の報告: Spinel のデスクトップのプールが増え続ける理由と、実機で読み直しが遅い理由

> 状態: 済 (原因の特定まで。直しは Spinel のランタイムと Spinel の C の口にあり、デスクトップでは直せないので入れていない) | 更新: 2026-12-11 | コミットはこの report だけ。計測の一時の差分は戻した

## 1. 結論

- **プールが増える元は Spinel の回収の決まり**で、デスクトップの Ruby が物を持ち続けているのではない。
  1. `GC.start` (Spinel の組み込み) は「予定どおりの 1 回」で、部分の回収のことが多く、しかも**文字列を回収しない**
     (文字列の山は自分の閾値を超えたときだけ sweep し、古い世代の文字列は 8 回に 1 回の文字列の major でしか解放しない)。
     デスクトップの読み直しの後の `GC.start` (settle_scanned_apps)・64% の `collect_some`・70% の水位の `GC.start` は、
     どれも文字列のゴミをほとんど片付けない。
  2. 閾値がプールの大きさを知らない。オブジェクトの閾値は回収の後に「生きている量 (文字列を含む) × 2」へ上がり、sim では
     1.2〜1.4 MB (1,536 KB のプールの 80〜93%)、文字列の閾値は 400〜570 KB、古い文字列の major の門 (backstop) は
     **固定の 1 MB** (プールより大きいか同じ)。自動の回収はほぼ起きない。
  3. その結果、読み直しのたびに捨てた文字列 (前の走査の道のり・表示名・ディレクトリの一覧) が若い文字列 (sy) と古い文字列
     (so) に溜まり、文字列の major が来るまで下がらない。
- sim の Modern (TAB5、Spinel のデスクトップ、1,536 KB) で読み直し 30 回: 読み直しの後のプールは **42% → 52% (10 回) →
  62% (20 回) → 97% (27 回)** と上がり、28 回目に文字列の major が走って 48% に落ちた。回収の後の最小の量は 416〜1,194 KB。
  ESP32 の 1 MB のプールでは、閾値と古い文字列の門がプールを越えるので major の前に使い切り、確保の失敗はそのまま
  `sp_oom_die` (回収してやり直さない) → L5d の abort になる。
- **本当に生きている物は平ら**。`GC.start` を「全部の回収 + 文字列の sweep + 文字列の major」にした一時の差分では、30 回の
  読み直しの後のプールが 30〜32% で平ら (回収の後 362〜390 KB)。内訳はオブジェクト 389 個・約 72 KB、文字列 約 15 KB、
  残り約 290 KB は回収の外の確保 (配列・Hash の中身の領域・ランタイムの表・estalloc の見出し) で、これも増えない。
  デスクトップのキャッシュ・ログ・アイコンが溜まっている形は無い。
- **P4 の遅さの元は、Spinel の `Dir#read` が 1 項目ごとに `stat()` を払っていること**。Spinel のデスクトップの
  `Dir.open`/`read` は fmrb_spinel_host.c の `hal_readdir` → `fmrb_hal_file_readdir` を通り、この HAL は size/mtime を
  埋めるために項目ごとに stat する (LittleFS で 1 項目 7.4 ms、doc/reference/boot_performance.md)。mruby のデスクトップの
  `Dir#read` は mruby の dir HAL (lib/upstream/hal-esp32-dir/dir_hal.c) で、readdir だけで stat しない。
  sim で数えると 1 回の読み直しで Spinel は **readdir の中の stat が 423 回**、mruby は 0 回。ほかのファイルの操作
  (open 121 回・stat 132 回) は両方同じ。423 回 × 約 4.6 ms ≒ 1.95 s が L5d の走査の差 (5,736 − 3,653 = 2,083 ms) に合う。
  PSRAM・-Os・回収の回数・文字列の操作の多さではない (アプリが平らに並ぶ分類では Spinel の方が同じか速い。4 章)。
- 直しはどちらもデスクトップの外 (Spinel のランタイムと Spinel の C の口)。デスクトップの側で済む直しは無かったので、
  デスクトップは変えていない。

## 2. 測り方

- sim の Modern: `rake clean:linux` → `FMRB_HW_TARGET=TAB5 FMRB_APP_ENGINE_DESKTOP=spinel rake build:linux`。
  起こし方と操作は L5c と同じ (probe.py で注入の socket へ直接、ランチャーを開いて F5 を 30 回、各回 1.5 秒落ち着くまで待つ)。
  一度目の起動は graphics-audio の解像度の持ち越しで落ちるので、二度目から測った (道具は tmp/l5e/run.sh)。
- 回収の中身: components/fmrb_spinel_rt/spinel_rt/sp_gc.c の `sp_gc_collect` の終わりに、1 回ごとに次を stderr へ出す行を
  **一時的に**足した (`L5E_GC`): プールの used (mrb_get_estalloc_stats)、全部/部分、オブジェクトの live・古い世代・
  古いリストの数、閾値、若い文字列 (sy)・古い文字列 (so)・文字列の閾値・古い文字列の門・文字列の major の回数、回収の時間。
  デスクトップの行はプールの大きさ (1,572,864) で選んだ。読み直しごとの表は tmp/l5e/per_reload.rb。
- ファイルの操作の回数: components/fmrb_hal/platform/posix/fmrb_hal_file_posix.c に open・stat・opendir・readdir の中の
  stat の数を数える行を一時的に足し、Spinel は `/app` の opendir の行で、mruby (`FMRB_APP_ENGINE_DESKTOP=mruby`、
  `rake clean:linux` から) は gdb で動いているプロセスの数を 5 回の読み直しの前後で読んだ (tmp/l5e/gdbfs.sh)。
- 一時の差分は全部戻した。写しは tmp/l5e/l5e_experiment.patch (gitignore) に残した。

## 3. プールの増え方 (sim の Modern、読み直し 30 回)

### 3.1 直す前 (今のランタイム)

| 回 | 読み直しの後 | 回収の回数 | うち全部 | 文字列の major (累計) | 回収の後の最小 (B) | オブジェクト live | 若い文字列 sy | 古い文字列 so |
|---|---|---|---|---|---|---|---|---|
| 1 | 42% | 3 | 0 | 1 | 426,008 | 81,216 | 23,602 | 40,309 |
| 5 | 34% | 3 | 3 | 2 | 468,912 | 75,192 | 0 | 49,009 |
| 10 | 52% | 1 | 1 | 2 | 704,240 | 71,960 | 133,350 | 108,323 |
| 15 | 54% | 1 | 1 | 3 | 740,056 | 71,960 | 147,860 | 125,554 |
| 20 | 62% | 1 | 0 | 3 | 870,232 | 87,560 | 131,177 | 201,882 |
| 21 | 73% | 14 | 11 | 3 | 921,024 | 69,128 | 353,498 | 201,882 |
| 25 | 69% | 7 | 1 | 3 | 883,192 | 77,672 | 65,323 | 285,070 |
| 27 | **97%** | 19 | 2 | 3 | 1,223,424 | 69,400 | 526,696 | 285,070 |
| 28 | 48% | 4 | 2 | **4** | 550,968 | 71,688 | 84,190 | 123,631 |
| 30 | 70% | 5 | 1 | 4 | 864,224 | 68,856 | 234,006 | 141,167 |

(オブジェクト・文字列の数は、その回の最後の全部の回収の後。)

- オブジェクトはどの回も約 70〜90 KB・380〜530 個で増えない。増えるのは文字列だけ。
- 21〜27 回目は 64%・70% の門で `GC.start` が 1 回の読み直しに 7〜19 回走り、全部の回収も 11 回あるのに、sy・so は
  下がらない。オブジェクトの回収はできているが、文字列の山はその閾値 (403〜570 KB) を超えるまで sweep されず、古い文字列は
  major まで残る。28 回目の major で so が 285 KB → 124 KB、回収の後が 1,223 KB → 551 KB に下がった。
- 閾値 (直す前、21〜27 回目のころ): オブジェクト 1.23〜1.43 MB、文字列 403〜570 KB、古い文字列の門 1,048,576 (固定)、
  全部の回収の間隔 1〜8、文字列の major の間隔 8。回収 1 回は 0.05〜0.7 ms (sim)。

### 3.2 何が残っていたか (1 回の読み直しで)

- 読み直し 1 回で出るゴミは約 200〜280 KB、大半が文字列 (63 本のアプリの道のり `"#{path}/#{f}"`、`Dir#read` の名前、
  表示名、ログの文字列、.app.toml を読んだ Hash の中身)。走査の途中で一度 sweep を越えた文字列は古い世代へ上がり、
  次の読み直しで @launcher_apps が置き換わると古い世代のゴミになる。
- 生きている物の床 (3.3 の force で測った数): オブジェクト 389 個・約 72 KB、文字列 約 15 KB、回収の外の確保 約 290 KB、
  合わせて 362〜390 KB。30 回で増えない。**デスクトップの持ち物 (キャッシュ・ログ・アイコン) ではない**。
- Spinel のランタイムの取りこぼし (解放されない確保) も見当たらない: 文字列を回収しきれば床へ戻る。取りこぼしではなく
  「回収しない決まり」の問題。

### 3.3 直し方を試した (一時の差分、どれも戻した)

| 案 | 読み直しの後 (30 回) | 回収の後の最小 | 1〜10 回の平均 → 21〜30 回の平均 | 回収/読み直し | 読み直しの中央値 |
|---|---|---|---|---|---|
| 直す前 | 34〜97% | 416〜1,194 KB | 518 → 841 KB | 4.9 | 668 ms |
| A. 予算を床に固定 (環境変数 `SPINEL_GC_OBJ_BUDGET=fixed`・`SPINEL_GC_STR_BUDGET=fixed`・`SPINEL_GC_STR_MAJOR=fixed`・`SPINEL_GC_STR_MAJOR_KB=64`) | 30〜39% | 416〜481 KB | 453 → 435 KB | **340** | 685 ms |
| B. 閾値と古い文字列の門と「全部の回収を強いる伸び」の幅を、初期値 (pool/32) の 4 倍 (pool/8) で頭打ち | 31〜58% | 411〜734 KB | 537 → 583 KB | 2.3 | 678 ms |
| C. `GC.start` を全部の回収 + 文字列の sweep + 文字列の major に | **30〜32%** | **362〜390 KB** | 381 → 365 KB | 3.9 | 669 ms |

- A は平らになるが回収が 70 倍 (1 回の読み直しで 340 回)。sim の合計は 198 ms で、ESP32 では払えない。採らない。
- B はのこぎりの山を抑える (最大 58%) が、まだ上下する。自動の回収のための安全の柵。
- **C が効く**。デスクトップが既に呼んでいる `GC.start` (settle_scanned_apps の 1 回と 64%・70% の門) だけで、
  回収の後のプールが床で平らになる。回収 1 回の最大は 6.3 ms (sim)。受け入れ条件の「30 回で平ら」は C で満たした
  (ただしランタイムの一時の差分で。採っていない)。
- 推す形は C + B: `GC.start` で全部を片付け、自動の回収の閾値はプールに見合う所で頭打ちにする。加えて確保が失敗したら
  全部の回収をしてやり直す (今は `sp_mem_malloc` が NULL で即 `sp_oom_die`)。

### 3.4 デスクトップの側で済まない理由

- Ruby から文字列の sweep・major を起こす口が無い (`GC.start` も `FmrbApp.gc` = `fmrb_spx_app_gc` → `sp_gc_collect` も
  予定どおりの 1 回)。GC.start を何度呼んでも文字列は閾値を超えるまで sweep されない (3.1 の 21〜27 回目)。
- A の環境変数の口はランタイムの大域の変数 (`sp_gc_*_budget_fixed`) で、ESP32 には環境変数が無く、カーネル・エディタの
  インスタンスにも効いてしまう。
- 走査で作る文字列を減らすのは、ゴミの量を減らすだけで、溜まる仕組みは変わらない (回数が延びるだけ)。

## 4. P4 で読み直しが遅い理由

### 4.1 sim で数えたファイルの操作 (読み直し 1 回あたり)

| | open | stat (直接) | opendir (HAL) | readdir の中の stat |
|---|---|---|---|---|
| Spinel のデスクトップ | 121 | 132 | 34 | **423** |
| mruby のデスクトップ | 121 | 132 | 0 (mruby の dir HAL) | **0** |

- 違いは `Dir#read` の経路だけ。Spinel: `sp_Dir_read` (sp_cold.c) → `io_readdir` = fmrb_spinel_host.c `hal_readdir` →
  `fmrb_hal_file_readdir` (項目ごとに `stat`、FS の lock の中)。mruby: `mrb_hal_dir_read` (dir_hal.c) → `readdir` のみ。
  デスクトップは名前しか使わない (launcher.rb `read_dir_entries`)。
- doc/reference/boot_performance.md の実測は readdir 1 項目 7.4 ms (stat の分)。そこに「ランチャーの Dir.read は mruby の
  dir HAL なので払っていない」とあり、Spinel のデスクトップに替えたことでこの前提が外れた。

### 4.2 L5d の実機のログとの突き合わせ (3 回目の読み直し、P4-Nano)

| 分類 | 中身 | mruby | Spinel |
|---|---|---|---|
| /app/demo (平ら、アプリ 15 本) | 最初のアプリ → 最後 | 412 ms | 395 ms |
| /app/tool (平ら、7 本) | 同 | 165 ms | 158 ms |
| /app/basic (平ら、4 本) | 同 | 71 ms | 57 ms |
| /app/game (束のディレクトリ 6 つ、12 本) | 同 | 327 ms | 673 ms |
| /app/usr (束のディレクトリ 14、14 本) | 同 | 665 ms | 1,781 ms |
| /app/demo | 分類に入ってから最初のアプリまで (39 項目の一覧) | 147 ms | 335 ms |

- 平らな分類 (1 本ずつ .app.toml を読み Hash と文字列を作る) は Spinel の方が同じか速い。差が出るのは、項目を多く
  読む所 (束のディレクトリの中の 11〜18 項目、分類の一覧) だけで、1 項目あたり約 4〜8 ms。AREA512 の 1 本は mruby 約 55 ms、
  Spinel 130〜200 ms (13〜18 項目 × 約 6 ms)。
- よって L5b・L5d の候補のうち、PSRAM のヒープとコードの速さ・-Os・文字列の操作の多さ・回収の回数は、遅さの元ではない
  (回収は sim で 1 回 0.3 ms 未満、平らな分類で差が無い)。sim で差が出なかったのは、ホストの FS の stat が µs だから。
- 見立ての確かめ (実機で 1 項目の時間を直に測る) は実機が要るのでしていない。

### 4.3 直し方 (触ってよい範囲の外なので入れていない)

- fmrb_spinel_host.c の `hal_readdir` が stat しない readdir を使う。案: file HAL に名前だけ返す
  `fmrb_hal_file_readdir_name` (各 platform の file HAL) を足し、`hal_readdir` はそれを呼ぶ。`fmrb_hal_file_readdir` の
  ほかの使い手 (ファイルマネージャー・BLE LS・FmrbFile.list) は size/mtime が要るので変えない。見込みは読み直しで約 2 s 短縮
  (mruby と同じ 4.6 s 前後)。

## 5. Spinel のランタイムの直しの所

fork (vendor/spinel、ブランチ fmrb-ext、fork の基は 2026-09-26) を直し、import_from_fork.rb で取り込む形になる。
lib/upstream の patch の仕組みは Spinel のランタイムには無い。上流の変更は丸ごとではなく、次を選んで取り込む案がある。

| 直すこと | fork の関数 | 上流 (upstream/master) | 取り込み方 |
|---|---|---|---|
| GC.start を全部の回収に | `sp_gc_collect_request` (sp_sched.c と fork だけの sp_nosched.c。ESP32 は後者)、`sp_gc_collect` の `full` の決め方 | **8ca9b2c475 (2026-11-17) "GC.start is a full collection"** (`sp_gc_full_next`) | 小さい (4 ファイル・数行)。そのまま選べる。sp_nosched.c にも同じ 1 行を足す |
| GC.start で文字列も片付ける | `sp_str_sweep_begin` (閾値の門と major の決め)、`sp_str_major_due` (sp_alloc.c) | 上流は **6e08d69348 (2026-11-19) "Collect String payloads with their owning objects"** で文字列の別の山そのものを無くした (38 ファイル、−2,075 行)。fork の SP_MULTI_CTX の sp_ctx の文字列の欄とぶつかるので選んで取り込むのは重い | fmrb-ext の独自の直しが現実的: `sp_gc_full_next` が立っている回は `sp_str_sweep_begin` が閾値を見ずに major を選ぶ (3.3 の C と同じ数行) |
| 確保の失敗で回収してやり直す | `sp_mem_malloc`・`sp_mem_realloc` (fork だけの sp_ctx.c、NULL で即 `sp_oom_die`)、`sp_gc_alloc` | **991a15d8d7 (2026-11-23)** "An object allocation the heap has no room for collects before it gives up" (sp_slab.c の `sp_gc_alloc_or_collect`) | 考え方だけ使える。fork は SP_NO_SLAB なので、失敗を返す `sp_mem_try_malloc` を足し、オブジェクトと文字列の確保で全部の回収 → 1 度だけやり直す |
| 閾値をプールに見合う所で頭打ち | `sp_gc_retune_object`・`sp_str_retune`・`sp_str_sweep_end` の `sp_str_old_threshold` (sp_alloc.c)、`sp_gc_collect` の `SP_GC_OLD_GROWTH_SLACK` (4 MB 固定)、`sp_alloc_instance_init` の古い文字列の門 1 MB | 無い (上流も 4 MB のまま。653df21894 は最初の閾値を build で決める口だけ) | `sp_instance_config` に上限 (例: `heap_limit`) を足し、fmrb_app_spawner.c がプールの大きさを渡す。3.3 の B は pool/8 で試した |

- 上流への PR の理由は上流の関心で書ける: CRuby の `GC.start` は全部の回収 (文字列を含む)、固定の大きさのヒープ
  (ulimit・コンテナ・マイコン) で閾値と 4 MB・1 MB の幅がヒープを越える。PR 台帳 (pr_candidates.md) には足していない。

## 6. 道具の結果

```
host: 45 suites, 45 passed, 0 failed (69.6 s)
regress: 368 runs (87 scenes on 6 profiles), 368 passed, 0 failed (1.2 s)
```

- デスクトップは直していないので `rake regress:screens` は流していない。

## 7. 残り

- **Retro も同じ決まりの上にいる**。sim の Retro (NARYAv3 の構成、58 本、sim のプールは 1,536 KB) で 30 回の読み直しも
  30% → 60% ののこぎりで、文字列の major でだけ下がる (tmp/l5e/retro_core.log)。実機の Retro は 800 KB なので、読み直しを
  続けると同じく使い切るおそれがある (実機では確かめていない)。
- Spinel のランタイムの直し (5 章) と hal_readdir の直し (4.3) は、どちらも今回の触ってよい範囲の外。入れるかは親・ユーザが
  決める。入れたら、sim で 30 回の読み直しと、実機 (P4-Nano) で L5d の比べのやり直しが要る (焼くのは親の判断)。
- L5c の 64% の門の `collect_some` (Spinel では GC.start 1 回) は、5 章の 1・2 が入れば効くようになる。入るまでは文字列には
  効かない。
- 計測の一時の差分は戻した (`git status` でソースの変更なし)。写しと道具・ログは tmp/l5e/ (gitignore)。
- build-linux/ は既定 (Retro、NARYAv3、Spinel のデスクトップ) で作り直した。sim は止めた。実機は触っていない。
