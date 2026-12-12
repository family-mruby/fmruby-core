# fmrb_app.c を分ける (アプリの土台の C の整理)

> 状態: 進行中 | 更新: 2026-12-12 | S1 済 (fmrb_app.c を 6 ファイル + 内部ヘッダ、report/s1.md、内蔵 RAM +0)。次は S2: task を実行系ごとに分け、main/app をサブディレクトリに整える

## 目的

mruby のアプリの土台の C、main/app/fmrb_app.c が 4,195 行 (2026-12-11) になった。少しずつ機能を足してきた結果で、
今は 1 ファイルに次のものが同居している。

- コンテキストのプール (g_ctx_pool) と状態の遷移・世代の数 (ps_gen・window_list_gen)
- アプリのタスクの main loop と mruby の実行 (execute_mruby、自動起動の断り)
- エラーの保存と、カーネルへの知らせ (last_error、notify_error_to_kernel。TE1 のフックもここ)
- 公開 API (起動・停止・回収 fmrb_app_reap・待ち合わせの時間切れ)
- Window の形 (frameless の当たり判定 hit shape)
- MessagePack の手書きの詰め (音符など、MessagePack.pack を避ける速い道)

困ること: 読む人が全体を追わないと直す場所が決まらない。差分が 1 ファイルに集まり、並行の作業がぶつかる。
受け持ちの境界 (どの関数がどの状態を触ってよいか) がファイルで示されない。

## 方針

- 動きを変えない分割だけをする (関数の中身は移すだけ。名前の整理は別の段)。
- 受け持ちごとに main/app/ の下のファイルへ分ける。案: fmrb_app_pool.c (コンテキストと状態)、fmrb_app_task.c
  (main loop・mruby の実行)、fmrb_app_error.c (エラーと知らせ)、fmrb_app_window.c (形・hit shape)、
  fmrb_app_pack.c (MessagePack の詰め)、残りの公開 API は fmrb_app.c。
- ファイルの間で共有する static は、main/app の中だけの内部ヘッダ (fmrb_app_internal.h) に出す。公開ヘッダは変えない。
- 内蔵 RAM・flash の大きさを増やさない (static の関数がファイルをまたぐとインライン化が変わるので、regress:size と
  regress:run で前後を比べる)。
- linux・wasm・hosted・native の各ビルドの CMake / rake のソースの一覧も合わせて直す。

## スコープ

- 対象: main/app/fmrb_app.c。同じ傾向の大きいファイル (fmrb_app_checkpoint.c 1,451 行、fmrb_boundary_gfx.c 1,285 行、
  fmrb_spx_app.c 1,155 行、fmrb_app_spawner.c 1,069 行) は、この段の結果を見てから考える。
- 対象外: Ruby の側の基底 (picoruby-fmrb-app の fmrb-app.rb・Spinel の fmrb_app_base_spinel.rb) の整理。
  二重の手入れ (mruby と Spinel の基底を並べて保つ費用) は別の課題として残す。

## 受け入れ条件

- `rake regress`・`regress:screens`・`regress:run`・`regress:size ALL=1` が分ける前と同じ (基準を変えない)。
- 各機種の ESP32 のビルド、sim・ネイティブ版・ブラウザ版のビルドが通る。
- fmrb_app.c が 1,000 行ほどまでになり、各ファイルの冒頭に受け持ちが 1〜2 行で書いてある。

## 未確定事項

- 分ける単位 (上の案のままか)。着手の時期。

## 関連

- doc/archive/launcher_curation/report/te1.md (エラーのフックを fmrb_app.c に足した段)、report/s1.md (_spin の直し)。
- doc/codebase_tidy/plan.md (アプリの書き方と置き場の整理、完了)。

## S2: 実行系ごとに task を分け、サブディレクトリに整える (2026-12-12 ユーザ: 「ついでにサブディレクトリ作ってもよい」)

S1 の後も fmrb_app_task.c (1,315 行) に、実行系ごとの VM の作成と実行が同居している (create_vm_mruby・create_vm_lua・
create_vm_micropython、execute_mruby_script・execute_mruby_checkpoint・execute_lua_script・execute_micropython_script・
execute_basic_script・execute_native_function (Spinel)・release_spinel_gems)。main/app も 27 ファイルが平らに並ぶ。

- task の共通の部分 (main loop・読み込み・後始末・自動起動の断り) は fmrb_app_task.c に残し、実行系ごとのファイルへ分ける。
  案: `main/app/engine/` に `engine_mruby.c` (checkpoint の再開を含む)・`engine_spinel.c`・`engine_lua.c`・
  `engine_micropython.c`・`engine_basic.c`。task とは内部ヘッダの小さな表 (create・execute・release) でつなぐか、今の
  switch のまま関数を呼ぶかは、大きさ (regress:size) で決める。ビルドの条件 (FMRB_LUA など) はファイル単位にできる。
- main/app を受け持ちでサブディレクトリに分ける。案:
  - `core/` (fmrb_app・pool・task・error・window・pack・spawner・shell・transfer・internal.h)
  - `engine/` (上の実行系)
  - `boundary/` (fmrb_boundary_*、Ruby・他言語から C への境界)
  - `spx/` (fmrb_spx_*、Spinel のアプリの C の側)
  - `checkpoint/` (fmrb_app_checkpoint*、fmrb_compile_stack は実行系か checkpoint かを読んで決める)
- 動きは変えない。受け入れ条件は S1 と同じ (`rake regress`、regress:size が基準と同じ (内蔵 RAM +0)、
  linux・wasm・native・ESP32 のビルド)。ソースの一覧 (main/CMakeLists.txt・hosted/hosted.cmake) と、パスを名指しする
  文書・道具 (tools/boundary の生成先など) を直す。
- 未確定: サブディレクトリの分け方 (上の案のままか)、実行系の表を入れるか。
