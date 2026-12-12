# L5f の報告: Spinel のデスクトップの readdir の stat と、回収の決まり (プールの使い切り) を直す

> 状態: 済 (sim で確認。実機は未確認) | 更新: 2026-12-11 | Spinel の fork はローカルのブランチ fmrb-ext-gc にだけコミットし、**push していない**。SPINEL_PIN は push されていないコミット 18d9e992b5 を指す

## 1. 結論

- **readdir の stat を無くした**。Spinel の `Dir#read` (fmrb_spinel_host.c の `hal_readdir`) は、名前だけを読む
  新しい HAL `fmrb_hal_file_readdir_name` (esp32 と posix。linux の sim・ネイティブ版・ブラウザ版は posix) を通る。
  sim の Modern で 1 回の読み直しの readdir の中の stat は **423 → 0** (名前の読み出しは 423 回で同じ)。
  `fmrb_hal_file_readdir` (size/mtime を埋める) とその使い手 (BLE LS・FmrbFile.list・fs_bench) は変えていない。
- **回収の決まりを fork で直した** (L5e 4 章の C + B + 確保の失敗でやり直す)。
  1. `GC.start` は全部の回収 (上流 8ca9b2c475 を cherry-pick) で、その回の文字列の sweep は閾値を見ずに major。
     sp_sched.c と sp_nosched.c (ESP32) の両方。全部の回収と文字列の major の間隔は、この回を標本にしない
     (予定の外の回として数える)。
  2. `sp_instance_config.heap_limit` を足し、オブジェクトの閾値・文字列の閾値・古い文字列の門 (1 MB の床も)・
     全部の回収を強いる伸び (4 MB) を heap_limit/8 で頭打ち。fmrb_app_spawner.c がプールの大きさを渡す
     (カーネル・デスクトップ・エディタ。gem の 3 つ (raycast・fft・spinel_hello) は渡していない。6 章)。
  3. オブジェクトと文字列の確保がプールに入らないとき、全部の回収 (GC.start と同じ) をしてもう 1 度だけ確保し、
     それでも駄目なら今までどおり out of memory (上流 991a15d8d7 の考え方を、slab の無い SP_MULTI_CTX の道に)。
- sim の読み直し 30 回で、**回収の後のプールが平ら**になった。Retro 29〜30% (前は 30〜71%)、Modern 26〜32%
  (前は 34〜97%)。読み直しの時間は変わらない (中央値 Retro 616 → 616 ms、Modern 668 → 677 ms)。
- 回帰の道具は、regress:run の Modern の mruby のデスクトップ (この段の前から +13.5 KB で落ちる) を除いて通った (5 章)。内蔵 RAM は S3・P4 とも +0。

## 2. 変えたもの

### 2.1 fmruby-core

| ファイル | 中身 |
|---|---|
| components/fmrb_hal/fmrb_hal_file.h | `fmrb_hal_file_readdir_name(handle, name, cap)` の宣言 |
| components/fmrb_hal/platform/esp32/fmrb_hal_file_esp32.c | 同、readdir だけ (FS の lock の中、stat しない) |
| components/fmrb_hal/platform/posix/fmrb_hal_file_posix.c | 同 (sim・ネイティブ版・ブラウザ版) |
| components/fmrb_spinel_rt/fmrb_spinel_host.c | `hal_readdir` が名前だけの HAL を呼ぶ。`fmrb_spinel_instance_begin_limited` (heap_limit つき)。`fmrb_spinel_gc_full` は `sp_gc_full_next` を立てて回収するだけにした (閾値を 0 にして戻す細工が要らなくなった) |
| components/fmrb_spinel_rt/include/fmrb_spinel_host.h | `fmrb_spinel_instance_begin_limited` の宣言 |
| main/app/fmrb_app_spawner.c | Spinel の VM (カーネル・デスクトップ・エディタ) を heap_limit = プールの大きさで作る |
| components/fmrb_spinel_rt/spinel_rt/ | import_from_fork.rb で fork の 18d9e992b5 から取り込み (変わったのは sp_alloc.c/h・sp_ctx.c/h・sp_gc.c/h・sp_nosched.c・sp_sched.c・sp_slab.c と IMPORT_INFO) |
| components/fmrb_spinel_rt/SPINEL_PIN | branch: fmrb-ext-gc、commit: 18d9e992b5e714e939da691505f1197f73aad1f2 |

### 2.2 Spinel の fork (vendor/spinel、ローカルのブランチ fmrb-ext-gc、元は fmrb-ext の aaf58f5c53)

| commit | 中身 |
|---|---|
| effc8551ea | 上流 8ca9b2c475 "GC.start is a full collection" の cherry-pick (-x)。fork に無い `sp_gc_collect_fn` の周りとぶつかったので、フラグだけを残して解いた |
| a9318d6f13 | runtime: GC.start sweeps strings too, pool-sized budgets, collect before OOM (1 章の 1〜3。SP_MULTI_CTX ではフラグと heap_limit は sp_ctx の欄。`sp_mem_try_malloc` を sp_ctx.c に、`sp_gc_alloc_or_collect` を sp_alloc.c に) |
| 18d9e992b5 | test: test/multi_ctx/estalloc.sh に S5 (2 MB の estalloc のプールで約 4 MB の捨てる文字列を作る。予算をプールの大きさにした C1 は確保の失敗からの回収で最後まで走り、heap_limit つきの C2 は自動の回収で走る)。C1 は 3 を外すと out of memory で落ちることを確かめた |

- fork の確認: `make test-multi-ctx` は io_backend.sh だけ落ちるが、**元の aaf58f5c53 でも同じく落ちる** (この段の
  前からある失敗。中身は見ていない)。ほかは通る (check-mc-globals・check-mc-syms・smoke・link2・ext3・estalloc
  (S5 を含む)・lazy_slots)。単一の文脈の runtime で test/ の GC の .rb 62 本を流し、61 本が一致 (argv_gc は
  引数を渡す試験で、手で流した形では比べられない)。`make test` の全部は流していない。
- **push していない**。SPINEL_PIN は push されていないコミットを指すので、まっさらの clone の `rake spinel:setup` は
  この commit を取ってこられない。push はユーザの指示語を待つ。

## 3. sim の読み直し 30 回

測り方は L5e と同じ (tmp/l5f/run.sh: ランチャーを開いて F5 を 30 回、probe.py で注入。L5E_GC の一時の trace を
spinel_rt/sp_gc.c に、ファイルの操作の数を fmrb_hal_file_posix.c に足した。どちらも測った後に消した)。
「前」は L5e の記録 (tmp/l5e/retro_core.log・base_core.log。L5e の後はコードの変更が無い)。
Retro は既定 (NARYAv3、Spinel のデスクトップ)、Modern は `FMRB_HW_TARGET=TAB5 FMRB_APP_ENGINE_DESKTOP=spinel`。
sim のデスクトップのプールはどちらも 1,536 KB なので、heap_limit/8 = 192 KB。

### 3.1 まとめ

| | 読み直しの後 | 回収の後の最小 | 1〜10 回の平均 → 21〜30 回の平均 | 回収/読み直し | うち全部 (30 回で) | 1 回の回収の最大 | 読み直しの中央値 (走査) |
|---|---|---|---|---|---|---|---|
| Retro 前 | 30〜71% | 407〜918 KB | 520 → 687 KB | 2.7 | 48 | 0.38 ms | 616 ms (608) |
| Retro 後 | **29〜30%** | **351〜375 KB** | 371 → 352 KB | 4.0 | 45 | 0.18 ms | 616 ms (609) |
| Modern 前 | 34〜97% | 416〜1,195 KB | 518 → 842 KB | 4.9 | 57 | 0.69 ms | 668 ms (660) |
| Modern 後 | **26〜32%** | **369〜396 KB** | 389 → 370 KB | 4.0 | 45 | 0.22 ms | 677 ms (669) |

- 読み直し 1 回の回収は 4 回: settle_scanned_apps の `GC.start` 1 回 (全部 + 文字列の major) と、閾値の自動の回収 3 回。
  64%・70% の門 (L5c) には届かない。文字列の major は読み直しごとに 1〜2 回 (累計 42 回、前は 4 回)。
- 古い文字列 (so) は 11〜22 KB で止まり、若い文字列 (sy) は全部の回収の後 0。前は so が 285 KB まで溜まった。
- 閾値は頭打ちが効いている (Modern: オブジェクト 196,608 = 192 KB で 88 回、古い文字列の門 192 KB で 124 回)。
- Modern の時間の +9 ms (1.3%) は揺れの内と見る (Retro は同じ。回収の時間の合計は 1 回の読み直しで 1 ms 未満)。

### 3.2 読み直しごと (抜粋。数は L5e と同じく、その回の最後の全部の回収の後)

Retro 前:

| 回 | 読み直しの後 | 回収 | 全部 | 文字列の major (累計) | 回収の後の最小 (B) | オブジェクト | sy | so |
|---|---|---|---|---|---|---|---|---|
| 1 | 30% | 4 | 1 | 1 | 416,776 | 76,704 | 0 | 48,031 |
| 10 | 51% | 1 | 1 | 2 | 708,304 | 69,184 | 163,160 | 107,129 |
| 20 | 44% | 4 | 4 | 3 | 600,016 | 70,752 | 0 | 180,490 |
| 24 | 71% | 8 | 8 | 3 | 940,192 | 66,624 | 327,005 | 215,197 |
| 30 | 60% | 1 | 0 | 4 | 850,544 | 82,208 | 206,272 | 139,506 |

Retro 後:

| 回 | 読み直しの後 | 回収 | 全部 | 文字列の major (累計) | 回収の後の最小 (B) | オブジェクト | sy | so |
|---|---|---|---|---|---|---|---|---|
| 1 | 30% | 3 | 1 | 2 | 383,144 | 68,912 | 0 | 11,369 |
| 10 | 30% | 4 | 1 | 14 | 373,600 | 69,728 | 0 | 13,333 |
| 20 | 29% | 4 | 1 | 28 | 360,752 | 69,456 | 0 | 13,160 |
| 30 | 29% | 4 | 2 | 42 | 360,272 | 69,728 | 0 | 13,044 |

Modern 前は L5e 3.1 の表 (27 回目 97%)。Modern 後:

| 回 | 読み直しの後 | 回収 | 全部 | 文字列の major (累計) | 回収の後の最小 (B) | オブジェクト | sy | so |
|---|---|---|---|---|---|---|---|---|
| 1 | 26% | 4 | 2 | 2 | 383,256 | 70,264 | 0 | 22,054 |
| 10 | 32% | 4 | 1 | 14 | 394,664 | 71,960 | 0 | 14,064 |
| 20 | 31% | 4 | 1 | 28 | 379,096 | 71,416 | 0 | 13,490 |
| 30 | 31% | 4 | 2 | 42 | 379,096 | 71,416 | 0 | 13,937 |

### 3.3 ファイルの操作 (読み直し 1 回あたり、sim の Modern)

| | open | stat (直接) | opendir | readdir の中の stat | 名前だけの readdir |
|---|---|---|---|---|---|
| L5e (前) | 121 | 132 | 34 | **423** | — |
| L5f (後) | 121 | 132 | 34 | **0** | 423 |

Retro (58 本) は 1 回あたり open 111・stat 122・opendir 31・readdir の中の stat 0・名前 398。

### 3.4 pool/8 にした理由

- L5e の案 B と同じ数。sim では 3.1 のとおり床で平らで、回収は 1 回の読み直しで 4 回 (前の 4.9 より少ない) なので、
  これより締める理由は無かった。緩める (pool/4) と自動の回収の間にプールの 1/4 までゴミを持つことになる。
  数は fork の `SP_GC_HEAP_LIMIT_SHIFT` (既定 3) で、ビルドで変えられる。
- 実機の Retro のプールは 800 KB (sim は 64 ビットで物が約 2 倍なので 1,536 KB) なので、上限は 100 KB、閾値の
  初期値は 25 KB (pool/32)。比は sim と同じ。

## 4. ほかの Spinel のプログラムへの影響

- カーネル・エディタも heap_limit を受ける (同じ fmrb_app_run_spinel_vm)。カーネルとエディタの `GC.start` (あれば) も
  全部の回収 + 文字列の major になる。regress:screens (エディタの 1 打鍵を含む) が通り、regress:run で変更の前と後が幅の内なので、
  動きは変わっていない。
- `fmrb_spinel_gc_full` (debug server の gc、regress:run の控えの前) は、前は閾値を 0 にして文字列の門を開け、
  全部の回収の境目へ周期を進めていた。今は `sp_gc_full_next` を立てるだけで同じこと (両方の山・両方の世代・
  文字列の major、間隔は標本にしない) になる。
- gem の 3 つ (raycast・fft・spinel_hello) は `fmrb_spinel_instance_begin` のまま (heap_limit 0、頭打ちなし)。
  GC.start の変更と確保の失敗でのやり直しは gem にも効く。

## 5. 道具の結果

```
host: 45 suites, 45 passed, 0 failed (81.9 s)
regress: 368 runs (87 scenes on 6 profiles), 368 passed, 0 failed (1.3 s)
screens: 39 passed / 0 failed (retro 9/9, modern 9/9, modern-480 4/4, web 5/5, native 7/7, native-keys 5/5; 12.7 min)
retro   idle->closed: kernel 131K->150K, desktop 291K->299K (Spinel のデスクトップは基準より 1.6〜1.7 KB 少ない、moved)
modern  idle->closed: kernel 149K->159K, desktop 857K->857K, Services 510K->510K
  FAIL idle system_desktop used 863936 -> 877416 (+13480)   (running ほか 6 点も同じ +13.5 KB)
sim: 2 families, FAILED (6.3 min)
TAB5     129,232 +0         948 +0       7,594,576 +14,928     728,496 -14,928 (9%)
NARYAv3  121,083 +0         16,384 +0          104 +0       7,467,184 +32,464     921,424 -32,464 (11%)
size: 1 boards vs baseline 47ea37fe,b84ccf11, ok (TAB5 / NARYAv3 を 1 台ずつ流した)
```

- **regress:run の Modern の FAIL はこの段の前からある**。Modern の既定のデスクトップは mruby (857 KB) で、
  この段の変更を外した木 (git stash) で `rake regress:run ONLY=modern` を流しても、同じ 877,416 B (+13,480) で落ちた
  (基準 f4bcb0d9 の後の別のコミットの分。切り分けていない)。変更の前と後の Modern を比べると、カーネル −3.7〜+1.0 KB
  (幅 4 KB の内)、エディタ +56 B・スタックの空き −159 B (幅 512 B の内)、デスクトップ・サービスホスト・ほかのアプリは 0。
  Retro の Spinel のデスクトップは基準より 1.6 KB 少ない。基準の更新は親。
- **内蔵 RAM は S3 (DIRAM・IRAM・その他) も P4 も +0**。新しい状態は sp_ctx の欄 (プールの中) で、static は増やしていない。
- flash の +15〜32 KB は基準 47ea37fe (この段より 31 コードのコミット前) との差で、この段の分は切り分けていない
  (size-components で fmrb_spinel_rt は上位 6 に出ず、動いたのは libmain)。基準の更新は親。
- `rake regress:size ONLY=s3,tab5` は s3 という名前が無く TAB5 だけを流したので、NARYAv3 を `ONLY=narya_v3` で別に流した。

## 6. 実機で確かめる手順 (未実施)

1. Retro (NARYAv3、S3): `rake build:esp32` (既定) → flash (app_sync) → serial_start。デスクトップのランチャーを開き、
   F5 (読み直し) を 30 回。`rescan done, pool NN%` の行が 30 回とも同じくらい (前は上がり続けた) で、
   `out of memory`・`abort`・`Guru` が 0 件。
2. P4-Nano (NARYAv4) で Spinel のデスクトップ (`FMRB_APP_ENGINE_DESKTOP=spinel`): L5d の比べのやり直し。
   (a) 10 回を越えて読み直しても落ちない (L5d は 10 回目の後に 99% で abort)、(b) 走査の時間が mruby の
   デスクトップと同じくらい (L5d の 5,736 ms → 4.6 s 前後の見込み。束のディレクトリの分類 (/app/game・/app/usr)
   の差が消えるはず)。
3. エディタで大きいファイル (200 KB) に打ち込む (L5 の前の out of memory の場面。heap_limit で閾値が下がる向きの
   変化は無いが、エディタのプールにも効くので念のため)。

## 7. PR 候補 (台帳へは親が移す)

| 案 | 内容 | 最小再現 | 見込み |
|---|---|---|---|
| (U) GC.start が文字列を sweep しない | 上流は 6e08d69348 で文字列の別の山を無くしたので、上流の HEAD では起きない見込み。fork だけの直し | — | 上流で解消 (確かめていない) |
| (P) 固定の大きさのヒープで、回収の予算と門がヒープを越える | `heap_limit` (案)。上流にも 4 MB の伸びの幅・閾値の 2 倍の追従はあり、ulimit・コンテナ・マイコンで同じことが起きうる。上流の作法では config の欄でなく環境変数か build の定数が合うかもしれない | fork の test/multi_ctx/estalloc.sh S5 C2 (multi-ctx 専用) | 中 (上流の関心の書き方: CRuby の GC は malloc_limit の上限を持つ) |
| (P) slab の無い道で、確保の失敗が回収せずに落ちる | 上流 991a15d8d7 は slab の道だけ。fork の SP_MULTI_CTX (SP_NO_SLAB) の道の版 | S5 C1 | 対象外 (multi-ctx は上流に無い。F-1 と一緒に) |

## 8. 残り

- fork のブランチ fmrb-ext-gc の push (ユーザの指示語待ち)。push するまで SPINEL_PIN の commit は外から取れない。
  fork の既定のブランチ fmrb-ext へ早送りで入れるかも決めること。
- 実機の確認 (6 章)。
- gem の 3 つに heap_limit を渡すか (gem のプールは 128 KB 級で、古い文字列の門の 1 MB の床がプールより大きい)。
  gem の native のコード (lib/gems) を直すことになり、今回の触ってよい範囲の外なので入れていない。
- 確保の失敗でのやり直しは、オブジェクトと文字列の確保だけ。配列・Hash の中身の領域 (realloc) と _nogc の確保は、
  回収してよい点でないので今までどおり即 out of memory。
- fork の `make test-multi-ctx` の io_backend.sh は元から落ちている (中身は見ていない)。
- 作業の途中で PC が再起動した。変更を外して流していた比べの regress:run は流し直し、木は戻した (`ruby tools/regress/size.rb --restore`、git stash pop)。
- build-linux は既定 (Retro) で作り直した。sim は止めた。計測の一時の差分は消した (写しと道具・ログは tmp/l5f/、gitignore)。
