# SH3 の報告: S3 でシェルの VM プールが起動直後から埋まる件

> 状態: 完了 | 更新: 2026-12-11 | 3.5.1 から同じ (最近の退行ではない)。ESP32 では mruby の mrb_ro_data_p が常に偽で、ファームに入っている irep (gem の mrblib と、シェルのプログラム約 97 KB) を VM ごとにプールへ写していた。S3 で mrb_ro_data_p をファームの .flash.rodata で答えるようにし、シェルの待機中の使用量は 537,392 → 441,944 B、最大の空きは 6,032 → 101,336 B。cat・less の後も pwd に応える。内蔵 RAM は変わらない

## 1. 結論

| 項目 | 結果 |
|---|---|
| 1. 前からか | **前から**。3.5.1 と今 (4a4eb641) で、同じ測り方の値がほぼ同じ (2 章)。二分探索はしていない |
| 2. 何が使っているか | 空の VM (gem の初期化) 約 322 KB + シェルの irep の読み込み約 163 KB + アプリの初期化約 35 KB。irep の分は、ファームの中にある byte code と文字列をプールへ写した分 (3 章) |
| 3. 直し | S3 で `MRB_USE_CUSTOM_RO_DATA_P`。irep はファームの中を指したまま使う。動きは変わらない。シェルの生きている量 519 KB → 422 KB (4 章) |
| 3. cat・less | 直した後、`cat /help/en.md` → `pwd` → `less /help/en.md` (G・PgUp 2 回・g・Space・b・q) → `pwd` がすべて通った。直す前は 3.5.1 も今も cat の 0.1 s 後に NoMemoryError で shell_task が終わった (5 章) |
| 4. 黙って死ぬシェル | シェルの Ruby で shell_task を `rescue Exception` で包み、ログと画面に出すようにした。土台 (mruby-task / picoruby-fmrb-app) の案は 6 章 |

- 止まる条件には当たらない (仕様は変えていない。内蔵 RAM は +0。端末は上がる。画面の操作は台本の入力で代えた)。
- P4 には入れていない (P4 で試していないため)。P4 でも同じだけ減るはずなので、入れるかどうかは親・ユーザが決める (7 章)。

## 2. 3.5.1 と今の比べ

端末は S3 (NARYAv3、busid 3-2.3.2)。焼く前に毎回 `fmrb_remote_usb.rb target --build <build> 3-2.3.2` が 3-2.3.2 を返すことと、
esptool の chip_id で `Chip is ESP32-S3 (QFN56) (revision v0.2)` を確かめた。どれも app_only (storage は焼いていない)。

起動のしかた: /etc/system_conf.toml の `startup_app` を `default/shell` にし (S3C と同じくシリアルのファイル転送で。USB ホスト PC の
`fmrb_remote_usb.rb run` が capture を止めて再開する)、デスクトップが上がるとシェルが開く。終わってから元の中身に戻した
(md5 efb5cb6b… で確認、次の起動で `startup_app = ""`)。

3.5.1 は v3.5.1 のタグから一時の worktree (/home/kishima/fmrb/wt/sh3-351) で、今と同じ構成 (`FMRB_HW_TARGET=NARYAv3`、
build/fmrb_build_options.json が同じ) で組んだ。終わってから worktree と build/ は消した。

測り方は 2 つ。

- **A. 周期ダンプ** (`fmrb_app:` の FM-Shell 行、入力なしで起動から 2 s 後から 10 s ごと)。
- **B. 計測の一時版** (コミットしていない): C で mrb_open の直後と mrb_read_irep の直後にプールの値をログに出し、シェルで
  `GC.start` の前後の `FmrbApp.pool_used` を出す。シェルへの入力は on_update から on_event に key_down を渡す台本
  (4 s 待つ → ls → pwd → cat /help/en.md → 60 s 後に pwd → less /help/en.md → G・PgUp・PgUp・g・Space・b・q → pwd)。
  3.5.1 にも同じ差分を当てて組んだ。

B の値 (B 同士で比べる):

| 段 | 3.5.1 | 今 (4a4eb641) | 差 |
|---|---:|---:|---:|
| mrb_open の後 (空の VM) | 321,704 | 322,008 | +304 |
| mrb_read_irep の後 | 481,848 (+160,144) | 484,760 (+162,752) | +2,912 |
| 待機中、GC の後 (生きている量) | 515,528 | 519,104 | +3,576 |
| ls の後、GC の後 | 516,576 | 520,088 | +3,512 |
| cat /help/en.md | 0.02 s 後に NoMemoryError | 0.1 s 後に NoMemoryError | |

- 差の 3.5 KB はシェル自身のコードの伸び (SH1 の cat の分割読み、SH2 の less、File#seek の分) と見る。gem の側 (空の VM) は 0.3 KB。
- プールは 532 KB (544,768 B)。どちらも生きている量だけで 95% で、断片を合わせると最大の空きは 2〜13 KB。
- A の値 (今のファーム、計測なし): Used 537,392、Peak 538,696、Largest 6,032 (ユーザが見た 542,704 / 1,816 と同じ並び)。
- 参考: 3.5.0-18 の P4 (プール 1 MB) の capture でもシェルは 540,360〜546,640 B。8 月 (2.0.1) の P4 では 353,080 B。
  指示書の「P4 では 353 KB」はこの古い値で、その後の gem の追加 (上流追従) などで空の VM が大きくなっていた。

## 3. 何が使っているか

| 中身 | 量 (今) | 何か |
|---|---:|---|
| 空の VM | 322,008 B | mrb_open の中の gem の初期化。C で定義するクラスとメソッドに加え、各 gem の mrblib (Ruby で書いた部分) の irep を読む |
| シェルの irep | 162,752 B | shell_irep (RITE で 96,881 B、`-g` で組むので行の情報を含む) を mrb_read_irep で読む |
| アプリの初期化 | 約 35 KB | クラスの定義 (メソッドの proc)、ShellApp.new、窓・フォントの準備、Task |

要になるのは irep の読み方。mruby の `mrb_read_irep` は `mrb_ro_data_p(bin)` が真なら irep をその場で使い (byte code は
`MRB_ISEQ_NO_FREE` で指すだけ、文字列の定数は static、シンボル名も写さない)、偽ならすべてをプールに写す。mruby の
`mrb_ro_data_p` は Linux・macOS のリンクの配置にしか既定が無く、ESP32 では常に偽 (`#define mrb_ro_data_p(p) FALSE`) だった。
そのため byte code・文字列・シンボル名が VM ごとに写されていた。gem の mrblib も同じなので、mruby の VM はどれも空の状態から
その分を払っていた。

- 履歴 (`@history`) は S3 では表示行の 3 倍 (約 45 行) で切っていて、量は小さい。フォント・Linux 用の端末は待機中には無い。
- sim は 64 ビットで値が違うので使っていない (指示どおり実機の値で判断した)。

## 4. 直し

`perf(mruby): S3 ireps in the firmware are used in place, not copied into the pool` (45027ef4)。

- `lib/upstream/mruby-ro-data-esp32/ro_data.c`: `mrb_ro_data_p(p)` は `_rodata_start <= p < _rodata_end` (アプリの像の
  .flash.rodata、ESP-IDF の sections.ld の記号)。DROM の窓全体にしないのは、S3 では外部 RAM (VM のプールそのもの、0x3C… に
  ある) と mmap した区画 (littlefs) も同じ番地の空間に写されていて、そこの中身は変わりうるため。
- `MRB_USE_CUSTOM_RO_DATA_P` と `MRB_LINK_TIME_RO_DATA_P` を S3 の rake の構成 (lib/upstream/family_mruby_esp32.rb) と CMake
  (mruby_abi_defines.cmake) の両方に。後者は picoruby の r2p2 の構成と同じで、無いと mruby/value.h が宣言の後に FALSE の
  マクロを置く (最初の組み立てはこれで失敗した)。ソースは picoruby-esp32 の CMakeLists.txt で S3 のときだけ組む。
- checkpoint の表をホストで作る構成 (family_mruby_ckpt_table.rb) では 2 つの定義を外す (ホストには _rodata_* が無い)。
  checkpoint は irep を中身のハッシュで見分け (checkpoint_irep_hash)、静的な文字列の印はハッシュに入らないので、表は変わらない。
- 動きは変わらない: 書き換える文字列は mruby が書く前に写す (str_modify)。ファームの外から読んだ irep (ファイルのアプリ、
  コンパイルしたスクリプト) は従来どおり写す。

値 (S3、同じ測り方):

| 段 | 直す前 | 直した後 | 差 |
|---|---:|---:|---:|
| B: mrb_open の後 | 322,008 | 304,416 | −17,592 |
| B: mrb_read_irep で増えた分 | 162,752 | 83,400 | −79,352 |
| B: 待機中、GC の後 | 519,104 | 422,280 | −96,824 |
| B: ls の後、GC の後 | 520,088 | 423,272 | −96,816 |
| A: 待機中の Used (計測なし、最終のファーム) | 537,392 | 441,944 | −95,448 |
| A: 待機中の Largest | 6,032 | 101,336 | |

- 空の VM の −17.6 KB は gem の mrblib の分で、シェルに限らず S3 の mruby の VM すべてに効く (ファイルから読むアプリも)。
- 内蔵 RAM: M1 の各段が直す前と同じ (boot_start 320,292 から spawn:FM-Shell 121,516 まで差 0。BLE の 2 段だけ ±116 B の
  揺れで、起動ごとに動く値)。ファームは +128 B。
- 回帰: `rake regress` (ホスト 45 suites、描画 368 runs) が通った。

## 5. cat・less の確認

画面の操作の代わりに、2 章 B の台本で on_event にキーを渡した (キーボードからの key_down と同じ入口。less のキーも
handle_less_key に届く)。直した後のファーム (計測の版) での値:

| いつ | GC の前 | GC の後 |
|---|---:|---:|
| cat /help/en.md の 60 s 後 | 442,344 | 431,048 |
| その後の pwd | 436,064 | 430,760 |
| less /help/en.md の中 | 478,320 | 450,512 |
| less で G・PgUp・PgUp・g・Space・b の後 | 465,992 | 450,944 |
| q の後の pwd | 459,168 | 433,512 |

- cat の後と less の後の `pwd` がどちらも `Command: pwd` として処理された (shell_task が生きていて次の行を読んだ)。cat の間の
  Peak は 465,576 B、less の間は 480,120 B で、プールの 88% まで。NoMemoryError・crash の印は 0。
- 画面の見え方 (less の画面が出た・pwd の答えが表示された) は目で見ていない。Retro は遠隔で画面を撮れない。

## 6. シェルのタスクが例外で終わったとき

### 入れたもの (シェルの Ruby の中)

`fix(shell): say so in the log and the window when shell_task dies` (b552d55c)。on_create の Task の中で shell_task を
`rescue Exception` で包み、`shell_task ended by NoMemoryError: ...` をログ (error) に出し、窓に
`Shell stopped (NoMemoryError). Close and reopen the shell.` の行を足す。行を足すのに失敗しても何もしない。
計測の版で同じ包み方をして、3.5.1 と直す前の今のファームで NoMemoryError を受けられることを確かめた
(`shell_task died: NoMemoryError`)。最終の版の文言の表示は、例外を起こす手段が無いので実機では見ていない。

### 土台の案 (実装していない。親・ユーザに諮る)

シェル以外のアプリでも、`Task.new` で作ったタスクが StandardError 以外 (または rescue していない例外) で終わると、
mruby-task は例外を Task の結果 (t->result) に入れるだけで何も出さない。

- **案 1 (推奨)**: mruby-task の patch (lib/upstream/patch/mruby/mruby-task.patch) で、タスクが例外を結果にして STOPPED に
  なる所 (task.c の execute_task の後、`t->c.status = MRB_TASK_STOPPED` の所) から、弱いシンボルのフック
  (例 `mrb_task_ended_by_exception(mrb, t)`) を呼ぶ。Family mruby の側 (main/app/fmrb_app.c) がそれを定義し、
  `[アプリ名] Task <name> ended: <クラス>: <メッセージ>` をログに出す。main_task の例外と同じく set_last_error と
  notify_error_to_kernel に回せば、カーネルの既存のエラー表示に乗る。NoMemoryError のときは log_pool_usage("at NoMemoryError")
  も出す。どのアプリにも効き、Ruby の側の書き足しが要らない。
- **案 2**: picoruby-fmrb-app の FmrbApp に、main_loop の各周回で自分が作った Task の状態を見て、例外で終わったものを
  `on_task_error(task, exc)` (既定はログと窓の下の 1 行) に渡す。Ruby だけで済むが、Task の一覧を持つ仕組みと周回ごとの
  費用が要る。
- どちらでも、タスクを作り直すかどうかはアプリが決める (シェルは今回、作り直さず閉じて開き直してもらう形にした)。

## 7. 残り

- P4 (Modern) にも同じ直しが入れられる (P4 の構成 family_mruby_esp32p4.rb・CMake の esp32p4 の分岐に同じ 2 つの定義と
  ro_data.c)。P4 は試していないので入れていない。
- シェルの irep は `-g` (行の情報) で組んでいる。外すとさらに減るが、例外の行番号が出なくなるので、仕様の変わる案として
  ここでは入れていない。
- 直した後の S3 で、ファイルから読む mruby のアプリ (PicoRuby demo など) は動かしていない。gem の mrblib はシェルの中で
  使われていて動いている。

## 8. 終わりの状態

- 端末: y8/patchify の b552d55c と同じ中身 (コミットの直前に組んだもの。計測の差分なし) を app_only で焼いたまま。
  storage は焼いていない。/etc/system_conf.toml は元の中身 (md5 efb5cb6b…、`startup_app = ""`)。デスクトップが上がっている。
- capture: USB ホスト PC で動かしたまま (焼くたびと設定の書き換えのたびに止めて再開した)。
- ログ: fmruby-core/tmp/sh3/ (gitignore): head_idle.log (今の A)・head_diag.log (今の B)・v351_diag.log (3.5.1 の B)・
  fix_diag.log (直した後の B)・final_idle.log (最終の A)・diag.patch (計測の一時の差分)・sc_shell.toml / sc_orig.toml。
- USB ホスト PC の作業場所に送ったファイル (fmrb_serial_fs.rb・設定の 2 つ) は消した。
- 一時の worktree /home/kishima/fmrb/wt/sh3-351 と build/ は消した。/home/kishima/fmrb/wt/stack-s1 には触っていない。
