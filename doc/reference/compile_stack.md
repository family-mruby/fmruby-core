# Ruby のコンパイルを動かすスタック

> 状態: 完了 | 更新: 2026-12-10 | ESP32 (P4・S3) では、mruby のコンパイル (アプリの読み込み・require・eval) を、システムのプールに取った PSRAM の 32 KB のスタックの上で動かす (3.5.1 から)。仕組み・守ること・測った値。経緯は doc/picoruby_sync/report/y7.md

## 何をしているか

アプリの本体の読み込み、実行中の `require`、`eval` は、どれも最後にコンパイラの入口
`mrc_load_string_cxt` (lib/upstream/patch/compiler/mruby-compiler2-compile.c) を通る。
入口は、読み解き (Prism) とコード生成をひとまとめにして `mrc_run_on_compile_stack(fn, arg)`
から呼ぶ。

- コンパイラの側の `mrc_run_on_compile_stack` は弱いシンボルで、`fn(arg)` を呼ぶだけ。
  sim・ネイティブ版・ブラウザ版・ホストの試験はこれのまま (スタックが大きい)。
- ファームは `main/app/fmrb_compile_stack.c` が強い定義を持つ。CMake は linux 以外のターゲットで
  だけこのファイルを組み、`boot.c` の `init_mem` が `fmrb_compile_stack_init()` を呼ぶ
  (呼ぶことでファイルがリンクされ、弱い定義を置き換える)。

ファームの定義がすること:

1. 起動時に、システムのプール (`fmrb_sys_malloc`、PSRAM) から 32 KB を 1 つ取り、`0xa5`
   (FreeRTOS がスタックを埋める値) で 1 回だけ埋める。鍵 (mutex) を 1 つ作る。
2. コンパイルのたびに鍵を取り、**同じタスクのまま**スタックポインタを 32 KB の上端へ移して
   `fn(arg)` を呼び、戻ったら元に戻して鍵を返す。コンパイルは端末全体で 1 つずつになる。
3. 領域が取れなかったとき・すでにその上でコンパイルしているときは、その場で `fn(arg)` を呼ぶ
   (3.5.0 までと同じ)。

## なぜ同じタスクのままか

コンパイラは「今のタスク」から、メモリの出どころを選んでいる
(mruby-compiler2-ccontext.c の `fmrb_prism_realloc`: タスクごとの `__thread` の確保の差し替え、
`fmrb_current_compile_mrb()` = タスクの TLS に載ったアプリの VM、VM の無いタスクはタスクの estalloc)。
コンパイル専用のタスクに頼むと、この 3 つが全部別のタスクのものになる。加えて、専用のタスクは
TCB とスタックの分の内蔵 RAM を常に使う (ユーザが認めない、2026-12-10)。

## 切り替えの作り

### P4 (RISC-V)

自前の `call_on_stack` (インラインのアセンブラ: sp を移し、古い sp を新しいスタックの先頭に置き、
`jalr` で呼んで戻す。呼び出しで壊れうるレジスタは浮動小数点のものまで全部 clobber に書く)。

スタックの範囲は TCB の `pxStack`・`pxEndOfStack` (StaticTask_t の `pxDummy6`・`pxDummy8`) にあり、
FreeRTOS はタスクに切り替えるたびに、ここからハードウェアのスタック監視 (`CONFIG_ESP_SYSTEM_HW_STACK_GUARD`)
と末尾の watchpoint (`CONFIG_FREERTOS_WATCHPOINT_END_OF_STACK`) を設定し直す。コンパイルの間は
範囲を「PSRAM の領域の底 〜 タスクの元のスタックの上端」にする。P4 では PSRAM (0x48..) が内蔵 RAM
(0x4ff..) より下にあるので、この範囲は両方のスタックを含み、sp を移す前後のどの時点で割り込みが
入っても監視に掛からない。PSRAM の領域の底より下へ溢れたときは、今までどおり監視が止める。
範囲を書き換える一瞬だけ、自分のコアの割り込みを止める (切り替えの途中でタスクが外されるのを防ぐだけなので、
コアをまたぐスピンロックは要らない。スピンロックは内蔵 RAM に置くことになる)。

### S3 (Xtensa)

窓のあるレジスタ (window ABI) で sp を移す所は、ESP-IDF のアセンブラ `esp_shared_stack_invoke_function`
(expression_with_stack_asm.S、15 行) を写した `fmrb_cs_xt_invoke` (変数から sp を読み、`callx4` で呼び、
setjmp した所へ `longjmp` で戻る)。IDF のものを借りないのは、それが IDF 自身の変数 (内蔵 RAM に約 80 B) を
読むため。写しは PSRAM に置いた自分の変数を読む。`esp_execute_shared_stack_function` と同じ手順で setjmp から
呼び、塗りつぶしだけを起動時に移した。
Xtensa の FreeRTOS が見るのは `pxStack` (下端) だけなので、コンパイルの間はそこを PSRAM の領域の底にする
(S3 でも PSRAM 0x3c.. は内蔵 RAM 0x3fc.. より下)。longjmp の後に読む局所変数は volatile にしてある。

## 守ること

- **`esp_execute_shared_stack_function` を PSRAM のスタックで使わない**。この関数は、切り替えるたびに
  スタック全体を `0xa5` で埋め、それを**臨界区間の中で**行う。P4 で 32 KB の PSRAM を渡すと、
  3 回目のコンパイルの切り替えの中 (コンパイルが始まる前) で両方のコアが止まり、ハードウェアの
  watchdog (`HP_SYS_HP_WDT_RESET`) で再起動をくり返した。正確な仕組み (もう一方のコアの flash の
  操作とキャッシュ) は確かめていないが、臨界区間の外で 1 回だけ埋める形にしたら起きなくなった。
- この関数の大きさの引数は **StackType_t の数 (ワード)**。バイトを渡すと 4 倍の範囲を埋め、上端も
  領域の外になる (最初の試しで踏んだ)。
- **コンパイルの中で flash を読み書きしない**。PSRAM のスタックで動くタスクは、自分で flash の操作を
  するとキャッシュが止まった瞬間に自分のスタックが読めなくなる。今のコンパイラはメモリ上の文字列を
  読むだけで、ファイルを読むのは呼ぶ側 (`require` の実装・`fmrb_app.c`) で、切り替えの外。コンパイラに
  ファイルや flash に触る処理を足すときは、切り替えの外へ出す (hw_proxy の
  `esp_ptr_external_ram(__builtin_frame_address(0))` の判定と同じ注意)。
- コンパイルは 1 つずつ。長いコンパイルの間、ほかのアプリのコンパイルは待つ。
- 32 KB を超える入れ子のコンパイルは、PSRAM の領域の底で監視に止められる (Stack protection fault)。

## 測った値 (2026-12-10)

| 端末 | アプリ | コンパイル | アプリのタスクのスタックの余り (16 KB) |
|---|---|---|---|
| P4-Nano (NARYAv4) | Chat (17,564 B、require 3 つ) | 通る (3.5.0 は溢れて再起動) | 4,960 B |
| NARYAv3 (S3) | PicoRuby demo (31,448 B、require 1 つ) | 0.22 秒で通る | 5,204 B |

- 余りは、もうコンパイルの分を含まない (実行中の最深の値)。
- 静的な内蔵 RAM の増えは 0 (regress:size、S3・Tab5)。変数はすべて PSRAM (`FMRB_EXT_RAM_BSS_ATTR`)。
  内蔵 RAM は鍵 (mutex) のヒープの分 (100 B 弱) だけ。
- **静的な内蔵 RAM を増やさないために**: このファイルに変数を足すときは PSRAM に置く。IDF の部品を借りると、
  その部品の変数がリンクされて内蔵 RAM が増えることがある (最初の版で S3 +120 B、regress:size が止めた)。
- PSRAM はシステムのプールから 32 KB + 16 B。

## 関係するもの

- `.app.toml` の `task_stack_kb` (main/app/fmrb_app_spawner.c): アプリのタスクのスタックを広げる口。
  これまで溢れたのは主にコンパイルの場面だったので (2026-12-10 ユーザ)、上げているアプリは下げられる
  見込み (リリースの後に洗う)。
- Prism の 1 段あたりの使い方を減らす差分: lib/upstream/patch/compiler/prism-infix-noinline.patch
  (rakelib/setup.rake の `setup_patch` が当てる)。
