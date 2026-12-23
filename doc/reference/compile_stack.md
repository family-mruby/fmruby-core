# Ruby のコンパイルを動かすスタック

> 状態: 完了 | 更新: 2026-12-23 | ESP32 (P4・S3) では、mruby のコンパイル (アプリの読み込み・require・eval) を、システムのプールに取った PSRAM の 32 KB のスタックの上で動かす (3.5.1 から)。入れ子が深くて 32 KB に入らないソースは、あふれる前に構文エラーで断る。仕組み・守ること・測った値。経緯は doc/picoruby_sync/report/y7.md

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

1. 起動時に、システムのプール (`fmrb_sys_malloc`、PSRAM) から 38 KB (使える 32 KB と、断るための控え 6 KB) を 1 つ取り、`0xa5`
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
- コンパイラに、入れ子 1 段ごとに自分を呼ぶ関数を足すとき・上流から来たときは、`pm_stack_low()` を
  見る所を通るようにする (次の節)。`rake compile_depth:test` が、見ないで深くなる書き方を見つける。

## 深すぎる入れ子を断る (2026-12-23)

Prism もコード生成も、入れ子 1 段ごとに自分を呼ぶ。どちらにも段数の上限 (256) があるが、256 段には
数百 KB のスタックが要る。32 KB では先にスタックがあふれ、かっこ 30 段のアプリを開くと端末ごと再起動していた。

段数の上限を下げる直し方は採らない。1 段が使う量は書き方で 10 倍以上違い (かっこと足し算 約 1.6 KB、
`if` 約 0.7 KB、`a + b + c …` の 1 項 約 0.46 KB、正規表現のかっこ 約 0.1 KB)、いちばん重いものに合わせると、
今動いている `.rb` を断ることになる。そこで**段数でなく、スタックの残り**を見る。

- コンパイラは、深くなる所で `pm_stack_low()` を聞く。弱い定義は `false` を返すだけで、sim・ネイティブ版・
  ブラウザ版・mrbc はこれのまま。ファームの強い定義は `main/app/fmrb_compile_stack.c` にあり、
  sp が共有のスタックの底から 6 KB 以内なら `true` を返す (P4・S3 で同じ)。
- `true` のときは、段数の上限を超えたときと同じ道へ入る。Prism は `nesting too deep`、正規表現は
  `parse depth limit over`、コード生成は `too complex expression` など。どれも行番号の付いたエラーで、
  そのアプリだけが終わる。
- 控えの 6 KB は 32 KB の**外に足した**。前から 32 KB に入っていたソースは、1 つも断られない。
- 聞く所: Prism の `parse_expression`・`parse_pattern` (段数の検査と同じ所)・
  `parse_required_destructured_parameter` (`|((a, b), c)|`)・`pm_conditional_predicate` (`if a && b && …`)、
  正規表現の 2 か所、コード生成の段数の検査 5 か所と `gen_massignment`・`pattern_deconstructs`。
  差分は `prism-stack-check.patch` と `mruby-compiler-stack-check.patch`。
- PicoAOT の作るところ (`paot_make`) も同じスタックで同じ Prism を使うので、同じように守られる。
  断ったときは機械語を作らず、続く mruby のコンパイルが結果を決める。

控えの大きさは、聞く所から次に聞く所までの間に使う量で決まる。GCC の呼び出しの図では、コンパイラ自身の分は
最長で P4 2,336 B・S3 2,240 B。その下に C ライブラリ (数の変換、エラーの表示) と、割り込みのレジスタの分が載る。
P4 用の機械語を qemu で動かし、60 通りの書き方を 10〜3,000 段で試したとき、いちばん深くて 34,952 B
(38,912 B のうち) だった。

かっこ 256 段をそのまま通すには約 400 KB が要る。システムのプールは S3・P4 とも 500 KB なので、
スタックを広げるだけの直し方は成り立たない。

| 書き方 | 通る段数 (P4、メソッドの中) |
|---|---|
| かっこだけ `((1))` | 42 |
| かっこと足し算 `(a + (a + 1))` | 19 |
| `if` | 41 |
| `do` のブロック | 23 |
| 配列・ハッシュ | 54 |
| メソッド呼び出し `f(f(a))` | 39 |
| かっこの無い足し算の項 | 63 |

P4-Nano で確認した (2026-12-23): 20 段は今までどおり動く。30・100・300 段はアプリだけが終わり、端末は動き続け、
直後のアプリもコンパイルできる。

見ていないもの: コンパイルのスタックの外で Prism を呼ぶところ (エディタの色付けと型の検査)。タスク自身の
スタックで動き、`pm_stack_low()` は `false` のまま。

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
- PSRAM はシステムのプールから 38 KB + 16 B (2026-12-23 に控えの 6 KB を足した)。

## 関係するもの

- `.app.toml` の `task_stack_kb` (main/app/fmrb_app_spawner.c): アプリのタスクのスタックを広げる口。
  これまで溢れたのは主にコンパイルの場面だったので (2026-12-10 ユーザ)、上げているアプリは下げられる
  見込み (リリースの後に洗う)。
- Prism の 1 段あたりの使い方を減らす差分: lib/upstream/patch/compiler/prism-infix-noinline.patch
  (rakelib/setup.rake の `setup_patch` が当てる)。
