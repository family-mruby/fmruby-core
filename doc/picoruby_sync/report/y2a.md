# Y2a の報告: 版を上げ、sim (Linux) が上がって rake regress が通るまで (2026-12-08)

> 状態: 完了 | 更新: 2026-12-08 | pin を上げ、上書き 70 を 48 にした。sim は Retro・Modern とも上がり、エディタの 1 打鍵と補完が通る。`rake regress` 通過。picoruby-ti と mruby-checkpoint の手当ては手元のブランチのコミットで、push が要る

指示は ../instruction_y2a.md。棚卸しは y1.md と y1_a.md・y1_b.md・y1_c.md。

## 0. まとめ

| 項目 | 結果 |
|---|---|
| pin | picoruby `39c6c132984c`、mruby `f601369b9`、mruby-compiler `27a47f9` (Prism `ca15cb3d`)、estalloc `dd3988a` (picoruby-machine/lib/estalloc)、mruby-bin-mrbc `9cab78f` |
| 上書きの数 | 70 → 48 (esp_littlefs を除く)。外した 22 + src/machine.c (分からない、上流の版をそのまま使う) で -23、mruby-dir の mrbgem.rake で +1 |
| `rake build:linux` | Retro・Modern (FMRB_HW_TARGET=TAB5) とも通る |
| sim | Retro・Modern とも上がる。エディタを開いて打鍵、構文の色付け、`x.` からの補完 (String のメソッドの一覧) が出る。flappy が動く。core のログに abort・ABI の不一致なし |
| `rake regress` | host 44 suites 全部通過、描画の記録 312 runs 全部通過 (基準の更新なし) |
| 流していないもの | regress:size・regress:run・regress:screens・ESP32 のビルド (指示どおり) |

親に判断してほしいこと (詳しくは 6 章):

1. **picoruby-ti と mruby-checkpoint の直しは、どちらも手元 (vendor/ の checkout) のブランチにしかない**。pin はそのコミットを指している。push するまで、ほかの checkout・CI の `rake ti:setup`・`checkpoint:setup` は取りに行けずに止まる。
2. `Kernel#rand` は今の意味 (picoruby-rng) を保つ形にした (4 章)。どちらに揃えるかは Y4 でユーザが決める。

## 1. 上書きごとの結果

### 1.1 外した (22)

| まとまり | ファイル | 理由 (y1 どおり) |
|---|---|---|
| mruby 本体 | src/string.c・src/numeric.c | 上流 258ef78dc・e9063c11b |
| mruby-task | mrbgems/hal-posix-task/src/task_hal.c | どのビルドも組んでいなかった |
| コンパイラ | mruby-compiler-codegen.c | mruby-compiler 27a47f9 が a2c72afb を含む |
| picoruby-mruby | mrbgems/mruby-io/mrblib/file_constants.rb | 差が無く、mruby-io も入れていない |
| gem | picoruby-env の ports/posix/env.c、picoruby-sandbox の mrbgem.rake、picoruby-net-websocket の mrbgem.rake、picoruby-socket の src/mruby/ssl_socket.c | 上流が同じことをした |
| picoruby-machine | README.md・example 2 つ・include/machine.h・ringbuffer.h・mrblib/io.rb・machine.rb・signal.rb・ports/common・ports/rp2040・sig 2 つ・src/mrubyc/machine.c (13) | 手を入れていない上流の写し |

あわせて、src/machine.c (y1 で「分からない」) も外し、上流の版を使う。picoruby-machine は丸ごとの置き換え
(`setup_mirror`) をやめて、変えたファイルだけを重ねる (`setup_overlay "lib/upstream/patch/picoruby-machine"`)
形にした。これで estalloc の submodule (picoruby-machine/lib/estalloc) を消さなくなった (y1_b の計画に響くこと 1)。
lib/upstream/replace/ は無くなった。

### 1.2 作り直した (33)

| 上書き | したこと |
|---|---|
| mruby.h | `switch_requests` の 2 つを `mrb_task_state` の末尾 (trace の口の後) に、`safepoint_hook`・`gc_root_hook` を `bytecode_decoder` の後に。パッチの機械的な当て直しは前者を別の構造体に置いたので手で直した |
| vm.c | 下の 2 章 |
| gc.c | 根の口を `root_scan_phase` の最後に。`GC.reset_stat` はどのビルドでも定義 (今のまま) |
| task.h | `task_request_switch`・`task_switch_requests` を `switching_` の定義の後に (機械的な当て直しは trace の `#ifdef` の中に置いたので手で直した) |
| task.c | 新しい版の `switching_ = TRUE` 12 か所を全部 `task_request_switch` に (Task#raise の 1 か所を含む)。`wake_up_join_waiters` は今と同じく「立っていても数える」。U4 の写しは外した。tick の下半分は写しに残した (3 章) |
| task_queue.c | 3 か所を置き換え |
| mruby-dir の ports/posix/dir_hal.c | 新しい版に file HAL の解決と作業 dir を当て直した。features の header は上流 (posix) のもの |
| picoruby-mruby の mrbgem.rake | mruby-io を外す。プロファイルは上流 bcce62cb の前の形 (posix・wasm は BASELINE、ほかは CONSTRAINED_BASELINE と HEAP_PAGE_SIZE=128) に戻し、メソッドキャッシュを入れない (ユーザ決定) |
| alloc.c → picoruby-machine の src/mruby/alloc.c | 上流の置き場で上書き。VM ごとのヒープ (`fmrb_get_current_est`)、`mrb_get_estalloc_stats`・`mrb_get_estalloc_usage`・`picorb_abi_mrb_state_size` もここへ。src/heap.c (`picorb_heap_*`、プロセスに 1 つ) は上流のまま。Family のビルドで呼ぶものは無い (picoruby-uart と rp2040 だけ) |
| estalloc.c → picoruby-machine の lib/estalloc/estalloc.c | 新しい estalloc に `used_now`・`peak`・`last_fail`・`fails` と `est_take_usage` を当て直した。`est_take_statistics` が DEBUG の外に出たのは上流に入っていた |
| compile.c | `mrc_load_string_cxt` の NULL の守り 3 行 |
| prism_xallocator.h | Prism 2 の新しい形に Family の口 (`fmrb_prism_realloc`/`_calloc`) を当て、上流の「大きさ 0 なら 1 バイト」を口の前に置いた (`mrc_prism_malloc`/`_calloc`) |
| ccontext.c | Family の口の実装を新しい版に。`global_mrb` は上流どおり `MRC_THREAD_LOCAL` |
| cdump.c | `*_reps_N` の const 1 行 |
| build.rb | `write_version_c` を新しい版に。version.c.in から作るので `picorb_release_date()` も入る |
| eval.c | `mrb_irep_decref` の 1 行 |
| json.rb | 上流の版そのもの。例のコメントの MAC と製造番号だけ伏せた |
| gpio.c | 上流の `pin_num` (mrb_int で受ける) の上に GPIO_claim と読み取りの例外を当て直した |
| i2c.h | Family のエラーの値を上流の -2・-3 と重ならない -4〜-7 にずらした (proxy は名前で返すので proxy は変えていない) |
| i2c.c | close と理由ごとのメッセージ |
| mbedtls の mrbgem.rake | 新しい版を元に、判定をビルド名にする所だけ (古い写しは R2P2 の submodule の初期化を古い形に戻していた。今回は上流の形) |
| http_client.rb | Family の写しに上流の 3 つ (`require 'uri'`、URI::HTTP でなければ ArgumentError) を当てた |
| websocket の client.rb | 新しい版に Family の 3 つ (101 の判定、Host のポート、受信の待ち) |
| require の mrbgem.rake・require.c | 機械的に当て直し |
| socket の mrbgem.rake | 新しい版を元に作り直した。ESP-IDF のビルド名の判定、`PICORB_PLATFORM_POSIX=1`、picoruby-machine の依存を外す、**IO 版 (PICORB_SOCKET_IO・mruby-io・mruby-errno) の分岐を外す** |
| socket.c | `ESP32_PLATFORM` の除外と `TCPSocket.timeout_ms` |
| picoruby-machine の include/hal.h・mrbgem.rake・ports/posix/machine.c・src/mruby/machine.c | 機械的に当て直し。board_millis の checkpoint のずれは手で (`mrb_uint64_value` になった行) |
| picoruby-machine の ports/esp32/machine.c | Family の写しに新しい sleep の API (`Machine_sleep_timer`・`Machine_sleep_gpio`、上流の esp32 の版と同じ) を入れ、古い `Machine_sleep`・`Machine_deep_sleep` を外した。ESP32 は未ビルド (Y2c) |
| picoruby-machine の mrblib/kernel.rb | **Family の写しをそのまま**使う (上流の差は io-console が無ければ何もしない 1 行と steep の注釈だけ) |

### 1.3 新しく足したもの

- `lib/upstream/patch/picoruby-mruby/lib/mruby/mrbgems/mruby-dir/mrbgem.rake`: mruby-io の依存を外す (ユーザ決定 (a))。
- `lib/upstream/hal-esp32-dir/include/dir_hal_features.h`: seek・tell・chroot を 3 つとも宣言する (今と同じく、
  メソッドはあって呼ぶと ENOSYS の例外)。ネイティブ版は setup.rake が hal-dir-fmrb の写しの include/ にこれを入れる
  (`resolve_external_hal!` が provider にこのヘッダを求めるため)。ESP32 は build config (rake) と
  components/picoruby-esp32/CMakeLists.txt に include の道を足した。
- 全部の build config (linux・native・wasm・esp32・esp32p4) に `MRC_USE_THREAD_LOCAL`・`PM_ARENA_INITIAL_SIZE=2048`・
  `PM_CONSTANT_POOL_MIN_CAPACITY=128`。

### 1.4 そのまま (14)

mruby-task の src/gc.c・ports/freertos/task_hal.c・ports/posix/task_hal.c、picoruby-mruby の include/hal.h・
src/file_ext.c、gpio.h・gpio.rb、picogem_init.c.erb、yaml の mrbgem.rake、socket の ports 4 つ、
picoruby-machine の ports/posix/hal.c (古い注釈「hal-posix-task が持つ」だけ直した)。

## 2. vm.c

- 上流 9c3b108ab の確かめの場所 (飛び 4 つ、メソッド・ブロックの入口、C 関数の戻り、OP_CALL・OP_BLKCALL の後、
  `INIT_DISPATCH`) の `RETURN_IF_TASK_STOPPED` を、Family の 2 段 (速い側は 2 つ読んで分岐、遅い側
  `task_stop_requested()`) に置き換えた。どの場所も直後が `JUMP` なので、computed goto の共通のラベル
  `L_TASK_CHECK` は「`ci` を取り直して `JUMP`」で終える (前は `optable[insn]` へ飛んでいた)。switch の版は
  その場で `ci` を取り直す。`task_across_c_boundary` は上流の `mrb_task_across_c_boundary` に。
- 時間の区切りの自給 (`MRB_TASK_TICK_SELF_SUPPLY`) は同じ確かめの場所で数える。**間隔 65536 は値を変えず、
  意味が「命令の数」から「確かめる場所の数」に変わった** (注釈にも書いた)。確かめる場所は命令より疎なので、
  同じ値なら自給の呼び出しは前より間遠になる。測り直しは Y4。
- `MRB_USE_REDUCTION` は入れていない。入れると上流の `reduction_expire()` が `switching` を直に立て、
  checkpoint の数え上げ (`task_request_switch`) を通らない。入れるときはそこも当てる (Y4 の判断の材料)。
- U2 の写しは外した (上流 461fff85d)。
- 自給は sim の既定では入らない (`FMRB_TASK_SELF_TICK` が空) ので、sim では動かしていない。ホストで
  dispatch 2 通り × 自給あり・なしの 4 通りを `-fsyntax-only -Wall` で通した。ブラウザ版 (自給が既定) は Y2c。
  この検査で直した後 (7 章の fuzz の件)、Retro を作り直して `rake regress` と sim (エディタの打鍵) をもう一度通した。

## 3. task.c の tick の下半分を scheduler_hook へ移さなかった (撤回した案)

指示は「`mrb_task_set_scheduler_hook` で写しを小さくできるならそうする」。移さなかった理由:

- 上流の picoruby-machine の `src/scheduler_service.c` が、この口を自分の持ち物として多重化する設計になった
  (picoruby-irq・picoruby-ble は口を直に使わず `picorb_scheduler_service_add` を使う。hal.h の注釈も「口を
  直に使わない」)。HAL から直に口を取ると、後で irq などを入れたときに取り合いになる。service に載せる手も
  あるが、service は static な表と持ち主を 1 つ持つ「VM は同時に 1 つ」の作りで、Family の VM ごとと合わない。
- 口は `mrb_task_run_once` と root からの `Task.pass` (`task_run_one_iteration`) でも呼ばれ、そこで tick が
  進むようになるのは挙動の変化。
- 移しても、自給の「execute_task の後」の 1 か所は口が無く写しに残る。

写しの差は今と同じ大きさ (数え上げ 12 か所 + 下半分)。scheduler service を VM ごとにする話と一緒に考えるのが筋。

## 4. 乱数 (Kernel#rand)

- 新しい mbedtls と net-websocket が picoruby-random を引き、mruby-random (C の `Kernel#rand`) が入る。
  gem の初期化の順で mruby-random が picoruby-rng より後になり、**`rand` (引数なし) が Integer から Float に
  変わっていた** (sim で確認。`rand(2.5)` も Float から Integer に)。
- 今の意味 (picoruby-rng) を保つため、net の gem を入れる build config (linux・native・esp32・esp32p4) で、
  picoruby-rng に picoruby-random への依存を足した (`rng.add_dependency 'picoruby-random'`)。依存は初期化の順を
  決めるので、picoruby-rng の mrblib (Kernel#rand) が後から定義する。sim で `rand` が Integer、`rand(2.5)` が
  Float、`rand(10)` が Integer に戻ったことを確かめた。
- 副作用: picoruby-random・mruby-random・mruby-random-urandom が net を入れる機種に入る (上流の依存の変化そのもの。
  大きさは Y4)。ブラウザ版は net の gem を入れないので変化なし。
- どちらに揃えるかは Y4 でユーザが決める (指示どおり)。

## 5. y1 の見立てと違った点

1. **picoruby-ti の Prism 2 への移行を Y2a でした** (y1 は Y3)。sim のビルドだけでなく `rake test` の
   `ti:test` が mruby-compiler の Prism を使うので、これをしないと regress が通らない。量は 12 ファイル・
   +103/-46 行で、半日の内。やり方は mruby-compiler と同じく Prism の internal の header を使い
   (src/base/picoruby_ti_prism.h)、パーサはスタックのまま `pm_parser_init(arena, parser)` …
   `pm_parser_cleanup`・`pm_arena_cleanup`、visitor は `PM_VISIT_DESCEND`/`SKIP` を返す小さな包み、場所
   (location) はポインタから「位置と長さ」へ。ホストの試験 (test_eval・test_suggest・test_call_context・
   test_builtin) は全部通る。sim で補完が出ることも見た。
2. **y1 が拾っていなかった Prism 1 の利用: picoruby-syntax-highlight** (lib/gems、エディタの色付け)。
   公開の API (`pm_arena_new`・`pm_parser_new`・`pm_parser_lex_callback_set`) に移し、場所を位置と長さで読む形に。
   SymbolNode の `value_loc` は `content_loc` になった。sim で色付けが前と同じに出る。
3. **mruby-checkpoint のコンパイルの止まり方が y1 の表より多かった**: `ci->nk` (y1 の表どおり) に加えて、
   `mrb_packed_int_decode` の引数 (終わりを渡す)、`MRB_STR_BINARY` の廃止 (文字列の encoding の番号へ)、
   mruby の debug info の builder の削除 (ecb5c3c2b、`mrb_debug_info_alloc`・`_append_file`)。コンパイルを
   通す最小の合わせ方にした: nk の 1 バイトに kw の 1 ビットを書く、builder は restore の中に static で写す。
   image の形も中身も変えていない (Y2b)。
4. **bin/mrbc が作られなくなった** (y1 の「分からない」の答え)。新しい build の仕組みは cross build の mrbc を
   `build/mrbc/default/bin/mrbc` に作る (名前は MRB_INT32・MRB_NO_FLOAT の有無で、Family はどちらも無い)。
   古い `bin/mrbc` は消した host build を指すリンクで、Retro は mruby の kernel を CMake で mrbc に通さないので
   気づかず、Modern (mruby のデスクトップ) で止まった。main/ruby/compile_ruby_to_bytecode.cmake と
   rakelib/hosted.rake・native.rake の道を新しい置き場に直した (ネイティブ版とブラウザ版は Y2c で確かめる)。
5. **picoruby.h が `mrb_open_with_custom_alloc` を `PICORB_ALLOC_ESTALLOC` のときしか宣言しなくなった**。CMake の側は
   その define を持たないので、main/app/fmrb_app.c が estalloc_mruby.h を直に include する。
6. **Prism 2 の生成ヘッダの置き場** (y1_b の予想どおり picoruby/build/prism/include)。CMake の
   `target_include_directories` に足した (`INCLUDE_DIRS` は無い dir を嫌い、libmruby を作る前の構成で止まるので)。
7. mruby-dir: Dir.glob は前は「無い」(NoMethodError) だったが、今は定義があり、呼ぶと File::FNM_* が無くて
   NameError になる。「使えない」のは同じ。
8. JSON: `\u` の途中で文字列が終わるときのメッセージが、上流の json.rb では
   `Invalid hex in unicode escape: "` になった (前は `Incomplete unicode escape sequence`)。どちらも
   JSON::ParserError。test/api_fixes の期待値を上流の文言に直した。
9. test/app_uart は上流の picoruby-uart の test/uart_test.rb を読んで Family の UART に流していた。上流の
   試験は 6 → 26 になり、多くは Family の UART に無いもの (IRQ、押し戻しとその時刻、clear_rx_buffer)。
   c932f70b の 6 つの試験を test/app_uart/upstream_uart_test.rb に写して、それを読む形にした。
10. src/mruby/alloc.c の `mrb_alloc_statistics` (PicoRubyVM.memory_statistics など) の Hash に、上流と同じく
    `max_free` が増える。

## 6. 手元にしかないコミット (push が要る)

| リポジトリ | 置き場 | ブランチ | コミット | 元 |
|---|---|---|---|---|
| picoruby-ti のフォーク | vendor/picoruby-ti | prism2 | 278f525 | fmrb-dev の 5c5a04c |
| mruby-checkpoint | vendor/mruby-checkpoint | mruby-f601369 | 92dfca0 | main の b0ca8c0 |

lib/upstream/PICORUBY_TI_PIN と MRUBY_CHECKPOINT_PIN はこのブランチとコミットを指す。vendor/ は git に入らない
ので、**この 2 つの checkout を消すとコミットも消える**。push (と、ti は fmrb-dev への取り込み) はユーザの作業。
`checkpoint:setup` は HEAD が pin と違うと pin を取りに行って checkout し直すので、作業の途中は
`MRUBY_CHECKPOINT_DIR=<checkout>` で上書きして回した。

## 7. 踏んだ罠

- **Prism の submodule の中に古い生成物が残る**。Prism 1 の時代に作られた include/prism/ast.h などが ignore
  されて残り、新しい Prism の include より先に拾われて `prism/defines.h` が無いと止まる。picoruby の
  mruby-compiler/lib/prism と、mruby の中の mruby-compiler/lib/prism の両方で `git clean -fdx` した。
- **vendor/ti_prism (ti の試験用の Prism) は libprism.a があると作り直さない**。消して作り直した。さらに
  Rakefile は「include/prism/diagnostic.h が無ければ生成する」と見ていたが、Prism 2 ではこれは生成物でなく
  元からあるので生成が走らなかった。判定を ast.h に直した。
- **tmp/core_ext (test/core_ext のホストの mruby) は写すだけで消さない**ので古い木が残る。消して作り直した。
- build config を変えても libmruby は作り直されない (CMake は .a が無いときだけ作る)。gem の順を変えた後は
  family-mruby-linux の libmruby.a を消した。`rake clean` は ESP32 の libmruby と build/ の .a も消すので使わず、
  Linux の分 (picoruby/build/family-mruby-linux・host) だけ消した。
- 古い picoruby-mruby/lib/estalloc の checkout (旧 submodule) が作業ツリーに残っている。どのビルドも読まない。
- 機械的なパッチの当て直し (fuzz) は、似た形の別の場所に hunk を置くことがある。mruby.h・task.h・estalloc.c
  (`#if` の重複)・vm.c (自給の局所変数が別の関数に入った) で起きた。vm.c の分は自給を入れたビルドでしか
  表に出ないので、ホストの構文の検査で見つけた。
- sim_up は .env の HW_TARGET から大きさを期待するので、環境変数で TAB5 を作った sim は「426x240 だが 320x240 を
  期待」で断る (スタックは上がっている)。graphics-audio の大きさの持ち越しで 1 回目は 320x240 で上がり、
  2 回目で 426x240 になった。

## 8. 残件

Y2b (checkpoint):
- mrb_callinfo の `kw`・`given`、mrb_context の `svars`・`base_level`、`mrb->giv`、GC の根の khash、REnv の bidx、
  mrb_task の `parked`・`raise`、image の版、checkpoint の表。今の手当ては「コンパイルが通る」だけ。
- `MRB_USE_REDUCTION` を入れるなら `reduction_expire()` の `switching` を数え上げに通す。

Y2c (ブラウザ版・ネイティブ版・ESP32):
- ESP32: CMake が src/machine.c を別にコンパイルしている件 (上流の版は ESTALLOC のとき mruby/alloc.c を
  include する。CMake の側には `PICORB_ALLOC_ESTALLOC` が無いので今は何も起きない見込みだが、リンクで確かめる)。
  picoruby-random の ports/esp32/random.c を PICORUBY_SRCS に。esp32 の machine.c の新しい sleep の API。
- hosted.cmake (ブラウザ版・ネイティブ版) の dir_hal_features.h の道と Prism の生成ヘッダの道。ネイティブ版は
  hal-esp32-dir/dir_hal.c を CMake で組むので要る見込み。
- rakelib/wasm.rake の `emar d ... allocf.o` (上流が allocf.c を外すようになった)。
- 自給の vm.c を実際に動かす (ブラウザ版が既定で使う)。

Y3:
- picoruby-ti の Prism 2 は済み (push と fmrb-dev への取り込みだけ)。
- socket の mrblib が使う `Signal.__dispatch_pending`: picoruby-machine を重ねる形にしたので、上流の signal.rb
  (`__dispatch_pending`・Kernel#trap) がそのまま入った。POSIX では `trap(:INT)` で sim のプロセスに SIGINT の
  ハンドラが入る作り。sim では試していない。

Y4:
- 自給の間隔 (65536) の測り直し、mrb_state の大きさ・VM プール・ファームの大きさ (Prism 2 で増える見込み)、
  メソッドキャッシュ、`Kernel#rand` の揃え方、`MRB_USE_REDUCTION`。
- P4 での JSON.parse の前後の測定 (計画の Y0。json.rb は上流の版になった)。

その他:
- picoruby-machine を重ねる形にしたので、上流の nrf52 の port・sig/kernel.rbs・test/ が写しの中に入る (どの
  ビルドも組まない)。
- 上流の json.rb は `\u` を `pack('U')` で組む。mruby-pack の無い機種 (サポート中断中の ATOM_DISPLAY) では
  再開のときに手当てが要る (y1_c どおり)。

## 9. コミット

fmruby-core (feature/picoruby-sync):

1. `build(picoruby): follow picoruby 39c6c132984c and mruby f601369b9` — pin と上書きの作り直し・外し、setup.rake、
   build config、CMake、mrbc の置き場、fmrb_app.c。
2. `refactor(editor): syntax highlight and the type engine on Prism 2` — syntax_highlight.c、PICORUBY_TI_PIN、
   ti の試験用 Prism の生成の判定 (Rakefile)。
3. `build(checkpoint): pin the gem's compile fix for mruby f601369b9` — MRUBY_CHECKPOINT_PIN。
4. `test(api_fixes,app_uart): follow upstream json.rb and picoruby-uart's test`。
5. `docs(picoruby_sync): report on following picoruby and mruby up to the sim` (この文書)。

1 だけでは ti と checkpoint の pin が古くビルドが止まる。2・3 まで入れた状態で通る。

## 親の検収 (2026-12-08)

- 差分: 範囲の外の変更なし。main と components の C は fmrb_app.c の include 1 行と CMake だけ。個人の値なし。
- `rake regress` を親が流し直した: host 44/44、描画の記録 312/312。
- sim (Retro) が上がり、`flash/app/test/eval_free.app.rb` の 9 件が全部通った (eval の増え方 0)。
- 気づき: 同じ試験アプリの mem_used が 3.4.0 の sim (457392) より約 94 KB 大きい (551632、64 ビットの sim)。
  新しい mruby・新しい gem (picoruby-random・mruby-random ほか)・Prism 2 のどれの分かは未確定。Y4 の
  regress:run (アプリごとの VM プール) で内訳を見る。
