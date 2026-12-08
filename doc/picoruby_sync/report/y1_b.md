# Y1 の報告 (y1_b): picoruby-mruby の残り・コンパイラ・picoruby-machine・build の仕組み

> 状態: 完了 | 更新: 2026-12-08 | 調べるだけ。コードは変えていない

基準: picoruby `c932f70b` → `39c6c132984c`、mruby-compiler `10408c327` → `27a47f9`、
estalloc `971b7937` (picoruby-mruby/lib/estalloc) → `dd3988a` (picoruby-machine/lib/estalloc)。

## まとめ

対象 33 (picoruby-mruby 6・コンパイラ 5・build.rb 1・picoruby-machine の置き換え 21 ファイル)。

| 分け方 | 数 |
|---|---|
| 要らない | 15 |
| 作り直す | 14 (大 0・中 3・小 11) |
| そのまま | 3 |
| 分からない | 1 |

- 大きいのは 3 つ (いずれも中): **alloc.c (VM ごとの estalloc)** の置き場が上流で picoruby-machine へ移り、
  中身も「プロセスに 1 つのヒープ」(src/heap.c) に書き直された / **prism の割り当て口** (ccontext.c +
  prism_xallocator.h) が Prism 2 とスレッドごとの global_mrb に変わった / **src/mruby/machine.c** が
  sleep・trap・GC の一歩などで 183 行変わり、checkpoint の board_millis と当たる。
- 要らなくなるもの: codegen.c (上流 a2c72afb を含むことを確認)、file_constants.rb (旧と同一で、そもそも
  mruby-io を入れていない)、picoruby-machine の置き換えのうち手を入れていない 13 ファイル。
- 置き換え (picoruby-machine) は「丸ごと mirror」をやめ、変えたファイルだけを重ねる形に改めると数が減る。
  ただし estalloc の submodule と新しい src (heap.c ほか) の扱いを決める必要がある (下の「計画に響くこと」)。

## picoruby-mruby (lib/mruby 以外)

### 1. lib/upstream/patch/picoruby-mruby/mrbgem.rake — 作り直す (小)

- Family の変更 (無印): 上流の `build.posix?` のときの `add_dependency 'mruby-io'` を外す (picoruby-fmrb-io と
  衝突するため)。ESTALLOC_DEBUG の注記 (コメントだけ)。それ以外は旧と同じ。
- 上流の旧→新 (92 行、+29/-63): アロケータの選択 (tinyalloc・o1heap・tlsf・estalloc の取り込み) を丸ごと削除
  (c86fc07b、estalloc は picoruby-machine へ)。`MRB_INT64`・`MRB_NO_BOXING` を build config が決めていなければ
  付ける形に (944a35a2)。**マイコン向け (wasm・posix 以外) を `MRB_BASELINE_PROFILE` + `MRB_METHOD_CACHE_SIZE=64` +
  `KHASH_INITIAL_SIZE=16` に変えた** (bcce62cb。旧は MRB_CONSTRAINED_BASELINE_PROFILE でメソッドキャッシュ無し)。
  estalloc のとき `allocf.c` を libmruby に入れない。mruby-io の依存は残っている。
- 理由: mruby-io を外す変更はまだ要る。加えて、ESP32 の build config (family_mruby_esp32.rb・esp32p4.rb) と
  `components/picoruby-esp32/mruby_abi_defines.cmake` は `MRB_CONSTRAINED_BASELINE_PROFILE=1` を決めているので、
  上流のまま使うと BASELINE と CONSTRAINED が両方付き、メソッドキャッシュの有無で `sizeof(mrb_state)` が rake 側と
  CMake 側でずれうる (picorb_abi_mrb_state_size の検査で止まるはず)。プロファイルの部分は Family の決めを通す形に
  当て直す。メソッドキャッシュ 64 を採るなら mrb_state が 1 VM あたり約 1.3 KB (64 x 20 バイト) 増える
  (VM プールから取る) ので、採るかどうかは測ってからユーザが決める。
- 難しさ: 新しい版は短いので、mruby-io の行とプロファイルの分岐を直すだけ。1 時間以内。
- おまけ: 上流が allocf.c を外すようになったので、rakelib/wasm.rake の `emar d ... allocf.o` は要らなくなる見込み
  (範囲外、Y2 で確認)。

### 2. lib/upstream/patch/picoruby-mruby/include/hal.h — そのまま (上流の差 0 行)

- Family の変更 (無印、2 行): 上流が `ESP32_PLATFORM` を `PICORB_PLATFORM_ESP32` に改名した (6ac52844) 前の書き方の
  まま。つまり Family の写しは「改名を戻す」働きをしている。ESP32 の build config は `ESP32_PLATFORM` を定義し、
  `PICORB_PLATFORM_ESP32` は定義しない。この写しがあるので `hal_init` → `machine_hal_init` の付け替えが効き、
  Family の ports/esp32/machine.c の `machine_hal_init` と合う。
- 上流の旧→新: 変化なし。
- 理由: 上流のファイルが変わっていないのでそのまま使える。代わりに build config で `PICORB_PLATFORM_ESP32` を
  定義すればこの写しは要らなくなるが、その define は picoruby-socket (y1_c の範囲) の分岐も変えるので、
  今は勧めない。

### 3. lib/upstream/patch/picoruby-mruby/src/alloc.c — 作り直す (中)

- Family の変更 (無印、"family-mruby" の注記):
  - estalloc の `est` をモジュールの static から **タスクごと** (`fmrb_get_current_est` / `fmrb_set_current_est`、
    main/app の TLS) へ。mrb_basic_alloc_func・mrb_alloc_statistics・mrb_open_with_custom_alloc・
    mrb_alloc_set_critical_section がそれを読む。
  - 足した関数: `mrb_get_estalloc_stats` (est を引数で受ける)、`mrb_get_estalloc_usage` (est_take_usage を呼ぶ)、
    `picorb_abi_mrb_state_size` (rake 側と CMake 側の mrb_state の大きさの照合)。
    呼ぶ所: main/app/fmrb_app.c・fmrb_app_checkpoint.c・fmrb_spx_app.c、lib/gems/picoruby-fmrb-app/ports/esp32/app.c。
- 上流の旧→新: **ファイルが消えた** (364 行削除、c86fc07b)。estalloc の部分は picoruby-machine の
  `src/mruby/alloc.c` (mrb_basic_alloc_func・mrb_alloc_statistics・mrb_open_with_custom_alloc・
  mrb_alloc_set_critical_section) と `src/heap.c` (`picorb_heap_*`、**プロセスに 1 つの static な ESTALLOC**) に移った。
  `src/machine.c` が `PICORB_ALLOC_ESTALLOC` のとき `mruby/alloc.c` を #include し、`src/estalloc.c` が
  `lib/estalloc/estalloc.c` を #include する。include/alloc.h も消え、include/estalloc_mruby.h・picorb_heap.h に。
  682d6b69 "Share Estalloc heap setup across R2P2 VMs" のとおり、上流は複数 VM で 1 つのヒープを共有する設計で、
  Family の「VM ごとに別のヒープ」とは逆向き。
- 理由: Family の VM ごとのヒープは要る。上流のファイルが無くなったので、置き場を picoruby-machine 側へ移して
  作り直す。案: picoruby-machine の `src/heap.c` (picorb_heap_* が TLS の est を使う) か `src/mruby/alloc.c` を
  Family の版で上書きし、stats・usage・abi の 3 関数もそこへ移す。setup.rake の写す先も変わる。
- 難しさ: 中身は今の写しを移すだけに近いが、picorb_heap_* の API (ready・owns・usable_size・stat) を VM ごとの意味で
  埋める必要があり、ESP32 で CMake が src/machine.c を別にコンパイルしている件 (31 を参照) と絡む。半日。

### 4. lib/upstream/patch/picoruby-mruby/src/file_ext.c — そのまま (上流の差 1 行)

- Family の変更 (無印): File#fsync の本体を消して空の初期化だけにした (mruby-io を使わないので
  mrb_io_fileno が無い)。
- 上流の旧→新: 1 行 (`mrb_fixnum_value(0)` → `mrb_int_value(mrb, 0)`、b42acc80)。Family は消した部分なので影響なし。
- 理由: そのまま使える。

### 5. lib/upstream/patch/picoruby-mruby/lib/estalloc/estalloc.c — 作り直す (小)

- Family の変更 (無印、"family-mruby"): MEMORY_POOL に `used_now`・`peak`・`last_fail`・`fails` を足し、割り当て・
  解放・realloc の道で数える (track_used・track_fail)。`est_take_usage` (peak・最大の空きブロック・last_fail・fails)
  を足す。`est_take_statistics` を ESTALLOC_DEBUG の外に出す。
- 上流の旧→新 (estalloc.c 74 行・estalloc.h 35 行): **est_take_statistics が DEBUG の外へ** (b1345ba、Family の変更の
  一部が上流に入った)、`ESTALLOC_STAT` に `max_free` (最大の空きブロック、16b3076)、プールの頭の大きさを
  アラインに切り上げる `POOL_HEADER_SIZE` (5fa45b9)、検査を static assert に、壊れたブロック鎖で止まる、
  PLATFORM_64BIT の判定を UINTPTR_MAX で、ESTALLOC の padding を 64 ビットだけに。
- 理由: peak・last_fail・fails は上流に無いので残す。largest は上流の `stat.max_free` で代えられる
  (est_take_usage の walk は消せる)。
- 難しさ: 新しい estalloc.c に track_* の数か所を当て直すだけ。ただし置き場が `picoruby-machine/lib/estalloc/` に
  変わり、そこは submodule (下の「計画に響くこと」1)。1 時間以内。
- 注意: ESTALLOC 構造体 (stat に max_free が増える) とプールの頭の位置が変わる。checkpoint が est のプールを
  そのまま運ぶなら影響を受ける (y1_a で確認してほしい。fmrb_app_checkpoint.c は stats と usage を読むだけに見える)。

### 6. lib/upstream/patch/picoruby-mruby/mrbgems/mruby-io/mrblib/file_constants.rb — 要らない

- Family の変更: **無い** (mruby `f56d44ecc` の同じファイルと 1 バイトも違わない)。前回の追従の記録
  (doc/archive/work_picoruby_merge/triage_matrix.md の D3) でも「diff 無し」。
- 上流の旧→新: +6 行 (File.fnmatch の定数、26ec6b4aa)。
- 理由: 変更が無く、しかも Family は mruby-io をビルドに入れていない (picoruby-fmrb-io が add_conflict)。
  setup.rake の写しの行ごと外せる。

## コンパイラ (lib/upstream/patch/compiler/)

mruby-compiler は 96 コミット進み、**Prism 1 → Prism 2.1** になった (picoruby 側 48f5eede・eaa95924・9ad0b025)。
木は Prism の arena に作られ、`pm_node_destroy`・`pm_parser_free`・`pm_options_free` は無くなった
(`pm_parser_cleanup`・`pm_arena_cleanup`・`pm_options_cleanup`)。

### 7. mruby-compiler2-compile.c (→ src/compile.c) — 作り直す (小)

- Family の変更 (無印、3 行): `mrc_load_string_cxt` で parse の root が NULL なら NULL を返す。
- 上流の旧→新 (309 行、Prism 2 への書き換え): `mrc_load_file_cxt` には NULL の確認があるが、
  `mrc_load_string_cxt` には今も無い。木の解放は `mrc_prism_release_tree` (何もしない) に変わった。
- 理由: 守りは今も要る (Family の prism 割り当て口は VM の無いタスクで NULL を返しうる)。新しい版に 3 行当てる。
- 難しさ: 1 時間以内。上流に出せる直し (PR 候補)。

### 8. prism_xallocator.h (→ include/prism_xallocator.h) — 作り直す (小、9 と一緒に)

- Family の変更 (無印、"family-mruby"): `xmalloc` などを `mrb_malloc(global_mrb, ...)` から
  `fmrb_prism_realloc` / `fmrb_prism_calloc` へ向ける。
- 上流の旧→新 (+45/-3): `global_mrb` が `MRC_THREAD_LOCAL` に (`MRC_USE_THREAD_LOCAL` を定義したときだけ本当に
  スレッドごと)。**大きさ 0 の malloc/calloc に 1 バイトを渡す** (Prism が NULL を memcpy に渡す未定義動作を避ける)。
  C++ ABI のビルドで libc を使う `MRC_PRISM_LIBC`。`<stdlib.h>` の include。
- 理由: Family の 3 段の選び方 (後述) は上流のスレッドごとの global_mrb では足りない (VM の無いタスクがある)
  ので残す。ただし **大きさ 0 の扱いを取り込む必要がある**: 今の `fmrb_prism_realloc(NULL, 0)` は NULL を返すので、
  上流が直した未定義動作がそのまま残る。
- 難しさ: 9 と一緒に半日の内。

### 9. mruby-compiler2-ccontext.c (→ src/ccontext.c) — 作り直す (中)

- Family の変更 (無印、"family-mruby"、約 90 行): `fmrb_prism_realloc` / `fmrb_prism_calloc` /
  `fmrb_prism_set_scratch_allocator` を足す。選ぶ順は (1) 呼んだタスクが入れた一時の割り当て口 (エディタの
  型推論が文書のプールから parse する、`static __thread`)、(2) 呼んだタスクの VM (`fmrb_current_compile_mrb`、
  main/app/fmrb_app.c)、(3) VM の無いタスクでは mrb_basic_alloc_func (タスクの estalloc)。
  使う所: lib/gems/picoruby-fmrb-editor-core/ports/esp32/editor_ti_bridge.c。
- 上流の旧→新 (68 行): global_mrb がスレッドごと (選べる)、`mrc_ccontext_new` が `mrb_protect_error` で
  NoMemoryError のときに後始末、`pm_options_cleanup`・`pm_parser_cleanup`・`pm_arena_cleanup(&c->node_arena)` へ。
- 理由: Family の割り当て口は要る。上流の Prism 2 の後始末に合わせて当て直す。
- 難しさ: 当てる量は少ないが、Prism 2 では木が arena (picoruby の設定で 2 KB のブロック) に乗るので、
  エディタの一時の割り当て口と VM プールの使い方が変わる。上流の測定では 32 ビットで REPL 1 行あたり
  6 KB (Prism 1.9) → 10 KB (2 KB arena だけ) → 6 KB (`PM_CONSTANT_POOL_MIN_CAPACITY=128` も付けて)、ファームは
  flash で 52 KB 増。Family の build config にも `PM_ARENA_INITIAL_SIZE=2048`・`PM_CONSTANT_POOL_MIN_CAPACITY=128`
  を足すことになる。測って確かめるまで含めて半日。

### 10. mruby-compiler-cdump.c (→ src/cdump.c) — 作り直す (小)

- Family の変更 ("fmrb:"、1 行): 子の irep の表 `*_reps_N` を `const mrb_irep *const` にして flash へ置く。
- 上流の旧→新: 1 行 (`mrc_int code_len` → `size_t`)。上流は const を足していない (新しい mruby の
  `mrb_irep.reps` も `const struct mrb_irep *const *` なので、Family の直しはそのまま合う)。
- 理由: 新しい版に 1 行当て直すだけ。上流に出せる直し (PR 候補、内蔵 RAM の削減)。
- 難しさ: 1 時間以内。

### 11. mruby-compiler-codegen.c (→ src/codegen.c) — 要らない

- Family の変更: mruby の 0e6bac0e5a7e と 680084ac1275 の写し (case/in。`gen_pattern_bind`、shorthand `{a:}` の
  `push()`)。
- 上流の旧→新 (2985 行): `a2c72afb` が `27a47f9` の祖先であることを確認 (`git merge-base --is-ancestor`)。
  新しい codegen.c に `gen_pattern_bind` と「keep the value below cursp() for the sub-pattern」の `push()` がある。
- 理由: 上流が同じ直しを持つ。setup.rake の写しの行ごと外す。

## build の仕組み

### 12. lib/upstream/patch/picoruby-lib/build.rb (→ lib/picoruby/build.rb) — 作り直す (小)

- Family の変更 ("fmrb:"): src/version.c を中身が変わったときだけ書く (`write_version_c`)。
- 上流の旧→新 (+126/-5): `build_mrbc_exec` が mruby の include を足す / `common` に `#{build_root}/prism/include`
  (Prism の生成ヘッダの置き場) / **`conf.aot`** (Spinel を submodule `mrbgems/picoruby-aot/lib/spinel` から作る、
  `$SPINEL` で差し替え) と `aot?`・`aot_spinel` / `add_define_once` / **`conf.picoruby(alloc_estalloc: true,
  alloc_align: 8)` が `PICORB_ALLOC_ESTALLOC`・`PICORB_ALLOC_ALIGN=8` を既定で付ける** / wasm のデバッグを -O1 に。
  version.c を毎回書く所は変わっていない。
- 理由: version.c の直しは今も要る。新しい版に関数 1 つを当て直す。
- 難しさ: 1 時間以内。上流に出せる直し (PR 候補)。
- Family の build config はすでに `PICORB_ALLOC_ESTALLOC`・`PICORB_ALLOC_ALIGN=8` を付けているので、
  `add_define_once` で重ならない (重なっても同じ値)。

### build の仕組みのそのほかの変化 (上書きではないが Y2 に響く)

- **picoruby が mruby の build の仕組みを submodule から直接読む** (3f1f7716 "Use build system in mruby submodule")。
  picoruby 側の lib/mruby/*.rb と tasks/*.rake (core・libmruby・presym・toolchains など) は消え、
  Rakefile が `mrbgems/picoruby-mruby/lib/mruby/lib` と `tasks/` を読む。つまり mruby の 2574 コミット分の
  build の変化 (`generated_file`、`MRuby.resolve_mrbc_hosts`、`build.defines_final!` 以後だけ答える
  `has_define?` など) がそのまま入る。
- **cross build の mrbc**: 新しい仕組みは、`host` の build が無い cross build のために mrbc 用の build を内部で作る
  (`bind_mrbc_host`、`generate_mrbc_build`)。Family の build config は cross build 1 つだけで host を持たず、
  `conf.cc.host_command` (picoruby の拡張、残っている) で mrbc を作っている。rakelib/hosted.rake・native.rake は
  `components/picoruby-esp32/picoruby/bin/mrbc` を使う。これが新しい仕組みで同じ場所に出来るかは
  ビルドしないと分からない (分からない、Y2 の最初の sim のビルドで確かめる)。
- **`spec.aot`** (lib/picoruby/gem.rb): gem の mrbgem.rake で `spec.aot = true` と書くと、`conf.aot` を呼んだ
  target でだけ mrblib を Spinel で C の関数にする。picoruby-json・picoruby-regexp・picoruby-shell など 8 つの gem が
  `spec.aot = true` を持つ。**`conf.aot` を呼ばなければ何も変わらない** (`aot?` は `build.aot?` を見る) ので、
  Family の build config を変えなければ影響しない。上流の Spinel は matz/spinel の submodule で、Family の
  vendor/spinel とは別物 (取り入れるときは版の合わせ方が問題になる。Y5 の調べもの)。
- **Prism の生成物の置き場**: 生成した ast.h・internal/diagnostic.h などは submodule の中でなく
  `#{build_root}/prism/` に出来る。rake の build は common で見つけるが、**ESP-IDF の CMake
  (components/picoruby-esp32/CMakeLists.txt の 244・357 行) は `mruby-compiler/lib/prism/include` しか見ていない**。
  CMake 側で prism のヘッダを include するもの (picoruby-ti、エディタの橋) は build_root/prism/include を足す必要がある。
  また前の版で submodule の中に生成された古いヘッダが残っていると、そちらを拾う。
- `require_features` (gem.rb) が増えた: picoruby-require が mruby VM で「この名前でも require できる」一覧を出す。
  Family の picoruby-require の写し (y1_c) に関係する。

## picoruby-machine (lib/upstream/replace/picoruby-machine/、21 ファイル)

今は `setup_mirror` で丸ごと置き換えている (Family の写しに無いもの、上流の nrf52 port と sig/kernel.rbs は消える)。
Family が手を入れたのは 7 ファイルで、残りの 13 は旧 `c932f70b` と同じ (README・例・ringbuffer.h・machine.h・
io.rb・machine.rb・signal.rb・ports/common・ports/rp2040・sig 2 つ・src/machine.c・src/mrubyc/machine.c)。

上流の旧→新は 32 ファイル・+1771/-353。主な変化: estalloc とヒープ (src/estalloc.c・src/heap.c・src/mruby/alloc.c・
include/picorb_heap.h・estalloc_mruby.h・lib/estalloc)、**スケジューラの hook の多重化** (src/scheduler_service.c、
5aa5b223・520da383)、**sleep の API を 1 つに** (Machine.sleep(deep:, source:) と Machine_sleep_timer /
Machine_sleep_gpio、04c3cfb4)、**Kernel#trap と POSIX の SIGINT** (869c3c2d)、ring buffer を並行の書き手に安全に
(d07b57e2)、esp32 の tick の timer を 1 度だけ作りスピンロックで守る (50836a67)、mrb_int の幅の扱い
(b42acc80・4b6c4f8b・1a5438fc)。

| # | ファイル | Family の変更 | 上流の旧→新 | 分け方 |
|---|---|---|---|---|
| 13 | README.md | 無し | 73 行 (sleep の表) | 要らない |
| 14 | example/deep_sleep.rb | 無し | 削除 | 要らない |
| 15 | example/sleep.rb | 無し | 34 行 | 要らない |
| 16 | include/hal.h | 13 行 (case-D の `mrb_hal_task_take_pending_ticks`・`mrb_hal_task_register_vm` の宣言と注記) | +39 (scheduler service の宣言、`picorb_hal_cdc_*`) | 作り直す (小) |
| 17 | include/machine.h | 無し | 24 行 (sleep の新しい API) | 要らない |
| 18 | include/ringbuffer.h | 無し | 112 行 (並行の書き手) | 要らない (Family は使っていない) |
| 19 | mrbgem.rake | 25 行 (io-console と mruby-io の依存を外す、mruby-task・mruby の include path、`PICORB_PLATFORM_POSIX`) | +13 (estalloc の設定、`ESTALLOC_ALIGNMENT`・include path) | 作り直す (小) |
| 20 | mrblib/io.rb | 無し | 変化なし | 要らない |
| 21 | mrblib/kernel.rb | 18 行 (`require 'io/console'` を外し、STDIN などの定義を先頭へ) | 6 行 (`STDIN.extend(IO::ConsoleRead)`、const_defined? で守られている) | 作り直す (小) |
| 22 | mrblib/machine.rb | 無し | +64 (Machine.sleep) | 要らない |
| 23 | mrblib/signal.rb | 無し | 55 行 (trap、`__dispatch_pending`、Kernel#trap) | 要らない |
| 24 | ports/common/machine.c | 無し | 変化なし | 要らない |
| 25 | ports/esp32/machine.c | 224 行 (tick を mruby-task の freertos port へ移し、mruby では machine の仕事だけ。stdin の ring と reader task を外す、`machine_hal_init`) | 67 行 (スピンロック、timer を 1 度だけ、sleep の新 API) | 作り直す (小) |
| 26 | ports/posix/hal.c | 111 行 (tick・signal・irq を外す。FreeRTOS の HAL が持つ) | 変化なし | そのまま (差 0 行) |
| 27 | ports/posix/machine.c | 94 行 (io_raw_q の守り、delay を 10 ms の刻みで実時間まで、wasm の uptime を起動からに、`Machine_get_config_int`) | 26 行 (sleep の新 API) | 作り直す (小) |
| 28 | ports/rp2040/machine.c | 無し | 554 行 | 要らない (Family は使わない) |
| 29 | sig/machine.rbs | 無し | 21 行 | 要らない |
| 30 | sig/signal.rbs | 無し | 8 行 | 要らない |
| 31 | src/machine.c | 無し | 6 行 (`PICORB_ALLOC_ESTALLOC` のとき mruby/alloc.c を #include) | 分からない |
| 32 | src/mruby/machine.c | 44 行 ("fmrb: checkpoint" の board_millis のずれ、`FMRB_NO_IO_CONSOLE` の守り 4 か所、IO のインスタンスメソッドを定義しない) | 183 行 | 作り直す (中) |
| 33 | src/mrubyc/machine.c | 無し | 101 行 | 要らない (mruby/c は使わない) |

補足:

- 「要らない」の 13 は、手を入れていない上流の写し。置き換えを「変えたファイルだけ重ねる」形にすれば、上流の
  新しい版がそのまま入り、上書きとして数えなくてよくなる。mirror のままなら新しい版を写し直すだけ (手間は無い)。
- 16 (hal.h): Family の 2 つの宣言を上流の新しい版に足すだけ。scheduler service の宣言は
  `MRB_USE_TASK_SCHEDULER` の中にあり、害は無い。
- 21 (kernel.rb): Family は STDIN などを先頭で定義している (fmrb-io の IO.open を先に使うため)。上流の
  `STDIN.extend(IO::ConsoleRead)` は io-console が無ければ何もしないので、入れても入れなくてもよい。
- 25 (esp32): Family の版はほぼ独自で、上流の tick の直し (スピンロック・1 度だけ) は Family では mruby-task の
  freertos port (y1_a の範囲) の話になる。ここで要るのは、src/mruby/machine.c が呼ぶ
  `Machine_sleep_timer` / `Machine_sleep_gpio` を (古い `Machine_sleep`・`Machine_deep_sleep` の代わりに) 置くこと。
  上流の esp32 の版をほぼそのまま写せる。Family のアプリ・カーネルは Machine.sleep を使っていない。
- 27 (posix): 上流の `Machine_sleep_timer` は EINTR で残りを寝直す形。Family の delay と同じ問題
  (FreeRTOS の posix port の SIGALRM) への別の答えなので、Family の delay の刻みの書き方に揃えるかを決める。
- 31 (src/machine.c): 上流の版を取るだけなら要らないが、**ESP32 では CMake
  (components/picoruby-esp32/CMakeLists.txt 147 行) が src/machine.c を別にコンパイルしている** (rake の libmruby にも
  入る)。新しい版は `PICORB_ALLOC_ESTALLOC` のとき mrb_basic_alloc_func などを同じ .o に持つので、
  CMake 側の define 次第で、アロケータのシンボルを取りに libmruby の machine.o が引かれ、machine のシンボルが二重になる
  おそれがある。リンクしてみないと決められない。CMake 側から外せるか、alloc を別ファイルに分けるかを Y2 で決める。
- 32 (src/mruby/machine.c): 上流の変化は、`io_wait_for_input` で GC を一歩進める (`mrb_gc_scheduler_pending`・
  `mrb_gc_step`、新しい mruby の API)、sleep の新 API と `machine_sleep_raise_unless_ok`、board_millis と uptime_us を
  `mrb_uint64_value` に、Kernel#trap 用の `__trap_sigint`・`__sigint_pending?` (POSIX のときは SIGINT の
  ハンドラを入れる)、`mrb_fixnum_value` → `mrb_int_value`。Family の checkpoint の board_millis
  (`fmrb_app_checkpoint_millis_offset` を足す) は上流が書き換えた行そのものなので手で合わせる。
  `FMRB_NO_IO_CONSOLE` の守りと、IO のインスタンスメソッドを定義しない変更 (fmrb-io の File#write を守るため。
  外すとファイルへの書き込みが UART へ行く) はそのまま要る。Linux sim と ネイティブ版は `PICORB_PLATFORM_POSIX`
  なので、Ruby が trap(:INT) を呼ぶと sim のプロセスに SIGINT のハンドラが入る (FreeRTOS の posix port の
  シグナルと衝突しないか、Y2 で sim で確認)。半日。

## 計画に響くこと

1. **estalloc の置き場と picoruby-machine の mirror がぶつかる。** 新しい版では estalloc が
   `picoruby-machine/lib/estalloc` (submodule) にある。今の setup は picoruby-machine を
   `lib/upstream/replace/picoruby-machine` で mirror するので、そのままだと **submodule の estalloc を消してしまう**。
   置き換えを「重ねる」形 (setup_overlay、外したいファイルだけ消す) に改めるか、mirror に `keep: ["lib/estalloc"]`
   を付けるか、estalloc の写しを replace の中に持つかを決める。setup.rake の
   `setup_overlay "lib/upstream/patch/picoruby-mruby"` で写している estalloc.c と alloc.c は、写す先が
   picoruby-machine へ変わる。
2. **上流の新しい src (heap.c・scheduler_service.c・estalloc.c・src/mruby/alloc.c) は「VM は同時に 1 つ」の前提。**
   heap.c は static な 1 つのヒープ、scheduler_service.c は static な表と持ち主 (owner_) を 1 つ持つ。
   Family は VM ごとのヒープなので heap.c (か alloc.c) を Family の版で上書きする (新しい上書きが 1 つ増える。
   alloc.c の作り直しの行き先)。scheduler service は picoruby-irq と picoruby-socket の mruby-io 版
   (socket_io.c) だけが使い、どちらも Family は入れていないので今は関係ない。ただし Y5 で mruby-io の
   ソケットや irq を入れるなら、表を VM ごとにする必要が出る。picoruby-uart (Family はコメントアウト中) も
   picorb_heap_* を呼ぶ。
3. **Prism 2 で compile のメモリと flash が増える。** 上流の測定で firmware +52 KB (flash)、parse 中のヒープは
   設定次第で 6〜10 KB/行。Family の build config (ESP32 2 つ・linux・native・wasm) に
   `PM_ARENA_INITIAL_SIZE=2048`・`PM_CONSTANT_POOL_MIN_CAPACITY=128` を足すことになる (y1_c の build config の
   範囲と重なる)。Y4 の VM プールと size の表に必ず入れる。エディタの型推論の一時の割り当て口
   (editor_ti_bridge.c) の大きさも測り直す。
4. **picoruby-ti が Prism 1 の API を呼んでいる。** コピー先の src で `pm_parser_free` 8 か所・`pm_node_destroy` 4 か所。
   Prism 2 では無くなった (`pm_parser_cleanup`・arena の解放へ)。Y3 の picoruby-ti の手当ては、mruby の C API だけで
   なく Prism 2 への移行も含む (fork 側の作業。範囲外なので数えていない)。
5. **コンパイラの static な状態がタスクの間で共有される。** 新しい mruby-compiler には parse ごとの
   `presym_ids` (static な配列) が増え、global_mrb と合わせて、`MRC_USE_THREAD_LOCAL` を定義しないと
   **2 つのタスクが同時に compile すると互いのシンボルの番号を読む**。Family はアプリごとにタスクがあり同時に
   compile しうるので、全部の build config で `MRC_USE_THREAD_LOCAL` を定義すべき (ESP-IDF と Linux の
   FreeRTOS は `__thread` が効く。Family の ccontext.c の写しがすでに `static __thread` を使っている)。
   定義しない場合は今より悪くなる。
6. **マイコン向けの既定のプロファイルが変わった** (1 を参照: BASELINE + メソッドキャッシュ 64)。Family は
   picoruby-mruby の mrbgem.rake を上書きし続けるので自動では入らないが、上流は pico2_w で 10〜12% 速くなったと
   書いている。mrb_state が約 1.3 KB 増える代わりの速さなので、Y4/Y5 で測って選ぶ候補にできる
   (内蔵 RAM ではなく VM プール)。
7. **build の仕組みごと mruby の新しい版になる** (上の「build の仕組みのそのほかの変化」)。Family の build config・
   lib/gems の mrbgem.rake・rakelib (hosted.rake の bin/mrbc) が新しい build の仕組みで通るかは、Y2 の最初の
   sim のビルドまで分からない。Y2 の見積もりに「build を通すまで」の幅を取っておく。
8. **ESP32 の CMake の手当て** (範囲外の変更): prism の生成ヘッダの include path (build_root/prism/include) と、
   src/machine.c を CMake で別にコンパイルしている件 (31)。components/picoruby-esp32/CMakeLists.txt を直す。
9. **上流に出せる直し**: compile.c の NULL の守り、cdump.c の const (内蔵 RAM)、build.rb の version.c。
   いずれも小さく、上流が取れば次の追従で上書きが 3 つ減る (doc/reference/picoruby_upstream_pr_candidates.md へ)。
10. 上流の新しい mruby の API (`mrb_gc_scheduler_pending`・`mrb_gc_step`・`mrb_uint64_value`・`mrb_as_int64`・
    `mrb_int64_value`) を picoruby-machine が使う。mruby の版を上げれば揃うので問題ではないが、picoruby-machine だけを
    先に上げることはできない。
