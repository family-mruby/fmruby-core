# D2c 報告: ネイティブ版の 640x360 を実機にそろえ、sig にあって実装に無いメソッドを足した

> 状態: 完了 | 更新: 2026-12-07 | fmruby-core (ブランチ feature/native-fs-sig、push していない) で、ネイティブ版を 640x360 で起動したとき宣言の無い全画面アプリの間だけ 426x240 に切り替わるようにし、sig にあって実装に無かった 11 メソッドをアプリの VM に足し、`Integer#round` の負の桁を直した (上流の修正の写し)

## 直した物

| | 中身 | コミット |
|---|---|---|
| 1 | ネイティブ版の 640x360 で、宣言の無い全画面アプリの間だけ 426x240 | 3034dba3 |
| 2 | `Integer#round` の負の桁 (mruby e9063c11b の写し) | 248d78ac |
| 3 | sig にあって実装に無かったメソッド (新しい gem picoruby-fmrb-core-ext)、`GC.reset_stat` をどのビルドにも、host の試験。Kernel の 2 つも読み取り専用の表へ (VM プールを減らす) | d823002e・aaa1ec33 |
| 4 | sig を実装の形に (`Hash.new`・`FmrbGfx#text_width`)、`String#__ljust_rjust_argcheck` を外す | 81ab0425 |
| 5 | この報告 | (この報告のコミット) |

## 1. 640x360 の切り替えの経路

P4-Nano の決まり (doc/reference/fullscreen_hires.md・doc/modern_resolution R1b) は 2 か所で効いている。

1. **カーネルが画面を選ぶ所**: `fmrb_app_screen_mode_size` (main/app/fmrb_app.c)。全画面の一番上に来たアプリの
   `fullscreen_flags` を見て、切り替える大きさを返す。基本が 640x360 で `fullscreen_hires`・`fullscreen_any_size`
   のどちらも無ければ 426x240。カーネル (Spinel の fmrb_spx_kernel) はこれで `SET_SCREEN_MODE` を出し、表示が
   切り替える。待つ・打ち切る・遅れて出た絵を受ける・Window に戻る / park / 終わると戻る、はどれも表示側の
   決まりで、大きさの向きに依らない。
2. **表示 (display_local) が基本の絵から外す所**: `canvas_left_out`。切り替えの前後に、426x240 の全画面アプリの
   canvas を 640x360 の基本の絵へ 2 倍で左上に描かないようにする。

どちらも `FMRB_MODERN_RESOLUTIONS` (Modern の実機と Modern の sim) か `!FMRB_PLATFORM_HOSTED` で閉じていた。
ネイティブ版 (hosted) の表示は P4 と同じ display_local なので、表示の切り替えそのもの (別の framebuffer を
作って差し替える・入力の座標を合わせる) は前から 426x240→640x360 の向きで動いていて、逆向きも同じ道で通る。

直し方: 「基本の 640x360 から 426x240 へ切り替えるか」を 1 つの関数 `fmrb_app_high_screen_switches_down()`
(fmrb_app.c) にし、上の 2 か所がこれを聞く。

- `FMRB_MODERN_RESOLUTIONS` のビルド: 前と同じ (system_conf が 640x360 なら真)。
- ネイティブ版: 画面が 640x360 で、機械の定義の `screen.form` が固定の大きさ (`fullscreen_w == 0`) のとき真。
  `screen.form = "output"` (合成器の出力から決まる画面) がたまたま 640x360 になったときは偽のまま
  (そこでは宣言の無い全画面アプリは自分で 426x240 のまま、出力に単独で置かれる。L9e の決まり)。
- ブラウザ版: 偽 (640x360 のページは今までどおり全画面アプリにそのまま 640x360 を渡す)。

**ブラウザ版との違い**: ブラウザ版の 640x360 のページでは、宣言の無い全画面アプリも 640x360 を受け取り、
426x240 には切り替えない (範囲外として変えていない)。ネイティブ版の 640x360 は P4-Nano と同じに 426x240 になる。
426x240 向けに描いたアプリは、ブラウザ版の 640x360 では左上に寄るか、自分で on_resize を読んで広げる必要がある。

確認 (ネイティブ版、`set: ["screen.form=640x360"]`):

| 操作 | 画面 |
|---|---|
| 起動 | 640x360 のデスクトップ |
| 宣言の無い全画面のゲーム (raycaster) を開く | 426x240 (ログ `Screen mode: PID 4 takes the 426x240 screen`、`screen mode: 426x240 owner=3 (owner presented, waited 6ms)`) |
| 閉じる | 640x360 のデスクトップ |
| `fullscreen_hires` の hires_test | 640x360 のまま |
| エディタを開いて F11 (全画面、`fullscreen_hires`・`fullscreen_any_size`) | 640x360 のまま |

文書: doc/reference/fullscreen_hires.md (状態行・「ネイティブ版も今までどおり」の所・Config の節)、
native/machine/native_machine.h の `screen.form` の注釈。

## 2. 足したメソッド

D2b の表のうち、親の決定の 11 個。どれも C で、新しい gem `lib/gems/picoruby-fmrb-core-ext` に置き、共通の
gembox (`lib/upstream/family_mruby.gembox`) に足した (実機・sim・ネイティブ版・ブラウザ版のどれにも入る)。
picoruby の submodule は直していない (setup.rake の mirror で差し込む)。

| メソッド | 中身 |
|---|---|
| `Array#count` | 引数なしは要素の数。`count(obj)` は == の数、`count { }` は真の数 (CRuby と同じ)。sig にも 2 つの形を足した |
| `Hash#key(value)` | 値が == の最初の印、無ければ nil |
| `Hash#merge!(h, ...)` | 自分に取り込んで self。複数の Hash と、両方にある印のブロック `{ \|k, old, new\| }` も受ける |
| `Hash#to_h` | self |
| `Integer#[](n)` | n ビット目 (0 か 1)。負の n は 0、幅を越えると符号 |
| `NilClass#to_i`・`to_f`・`to_h` | 0・0.0・新しい {} |
| `Class#name` | Module#name として置いた (`String.name`・`obj.class.name`・`A::B`)。無名のクラスは nil |
| `Kernel#proc` | ブロックを Proc で返す。ブロックが無いと ArgumentError |
| `Object#relinquish` | Kernel に置いた。`Task.pass` の関数をこのメソッドの枠でそのまま呼び、true を返す (mruby/c の名前) |
| `GC.reset_stat` | 前は計測用のビルド (`MRB_GC_PROFILE`) にだけあった。どのビルドにも置き、計測用でなければ何もしない (lib/upstream の gc.c)。sig の説明も直した |

- 上流の gem (mruby-hash-ext・object-ext・class-ext・proc-ext・enum-ext) を足す手もあったが、それぞれ数十の
  メソッド (一部は Ruby の本体) が全部のアプリの VM に入る。要る 11 個だけを C で持った。
- 方法表: クラスにも Kernel にも読み取り専用の表 (`MRB_MT_INIT_ROM`、VM ごとにクラス 1 つで小さい層 1 枚) を
  足した。初めは Kernel の 2 つを普通の表に入れていたが、Kernel の表がちょうど満杯で 2 倍に広がり、VM ごとに
  約 450 バイト多くかかった (下の測り)。Kernel は Object に include されていて、include 側が表の先頭の
  ポインタを写して持つので、層は「書ける先頭の後ろ」にだけ入れる (先頭が読み取り専用なら普通の表に入れる。
  今のビルドではどれも後ろに入る)。
- **Spinel**: Spinel (vendor/spinel の今の版) で同じ名前を書いて動かした。`count`・`count(2)`・`key`・`merge!`・
  `to_h`・`5[0]`・`nil.to_i/to_f/to_h`・`String.name`・`proc`・`15.round(-1)` (20) は Spinel に元からある。
  `relinquish` と `GC.reset_stat` は無い (コンパイルで断られる)。Spinel で作るのは組み込みのカーネル・
  デスクトップ・エディタだけで、どれも使わないので足していない (足すなら Spinel 側の仕事)。

### String#__ljust_rjust_argcheck は sig から外した

picoruby-mrubyc の `mrblib/string.rb` にある ljust・rjust の引数検査の内部メソッドで、mruby/c の写しから sig に
入っていた。アプリの VM (mruby) には無く (mruby の ljust は C)、名前も内部用。補完の候補に出る理由が無いので
外した。

### 形を実装に合わせた sig

- `Hash.new`: `(?untyped default) ?{ (Hash, untyped key) -> untyped } -> Hash`。説明を「既定値・ブロックが渡せる、
  既定値は 1 つを使い回す」に。
- `FmrbGfx#text_width`: `(String text, ?Symbol family, ?Integer size) -> Integer`。family・size を渡すとその字で測る
  (選び直しはしない)。家の skill fmrb-app-new は D2b で「引数 1 つ」にしたが、1 つで使う分には今も正しい。
  `font_height` も実装は `(family = nil, size = nil)` で sig は引数なし (指示の外なので触っていない)。

## 3. `15.round(-1)` が 5 を返す原因

picoruby が持つ mruby (f56d44ecc、2026-07) の `int_round` (src/numeric.c) は、余り c を引いた値 a を作った後、
**切り上げないときにも `a = c` をしていた** (c は切り上げのときだけ和を入れる一時の変数)。そのため 14 は 4、
15 は 5 になった。もう 1 つ、半分 (15 の 5) を `b/2 < c` で比べていて、ゼロから遠い方へ丸めていなかった。
`ceil`・`floor` は同じ形でも a に戻していて正しい。

上流の mruby は 2026-08-29 の **e9063c11b** "numeric.c: round an Integer to a negative number of digits correctly"
で直していて、picoruby の今の master が指す mruby (f601369b) にも入っている。よって**上流へ出す PR は要らない**。
直した関数を `lib/upstream/patch/picoruby-mruby/lib/mruby/src/numeric.c` (全体の写し、`fmrb: backport` の印) に
置いた。picoruby の pin を e9063c11b より後へ進めたら、この写しは消してよい (setup.rake の注釈に書いた)。

## 試験

- **host**: `test/core_ext/run.rb` (`rake core_ext:test`、`rake test` に入れた)。submodule の mruby と lib/upstream の
  上書きを `tmp/core_ext/src` に写して (submodule には書かない)、この gem だけを入れた小さな host の mruby を作り、
  `check.rb` の 55 項目を動かす。初回は作るのに約 40 秒、2 回目からは変わった所だけ (0.4 秒)。mruby-task は
  入れていない (ポートが実機用) ので、relinquish は答え (true) だけで、Task.pass の側はネイティブ版で見た。
- **ネイティブ版のアプリの VM** (D2b と同じ手、/home に探りのアプリを置いて動かし、消した):
  `count=4/2/3 key=b/nil merge!={"a" => 6, "b" => 2, "c" => 3} to_h=true bit=101 nil=0/0.0/{} name=String/FmrbApp
  proc=8 relinquish=true gc=nil round=20/10/-20/1300 hashnew=0`。relinquish の前に作った Task は relinquish の
  中で動いた (`task ran` が先に出た)。Kernel を読み取り専用の層にした後も、proc・relinquish (Task が動く)・
  count・key・nil.to_i・Hash.name・6[1] をもう一度呼んで同じ答えを見た。

| 何を | 結果 |
|---|---|
| `rake regress` (1 の後) | host 43 組・描画 308 すべて通過 |
| `rake regress` (2〜4 の後、perf の後も) | host 44 組 (core_ext を含む)・描画 308 すべて通過 |
| `rake native:test` | 通過 |
| `rake regress:screens` | 35 通過 / 0 失敗 (retro 9・modern 9・web 5・native 7・native-keys 5、12.2 分) |
| `rake regress:run` | 下の VM プール |

## VM プールと RAM

同じコミットで gem を外したビルドと比べた (`rake regress:run ONLY=modern`、gembox の 1 行だけを外して流し、戻した)。
Modern の sim (64 ビット) で、mruby の VM を持つアプリは**どれも 1 VM あたり +384 バイト** (起動直後の compile 点も、
デスクトップ・Services・Kamon・MML・StackChan Remote・Spinel Hello・FlappyDemo・Transfer も同じ)。
Lua・Python・TinyGo のアプリは 0。カーネルの数字は ±800 ほど揺れる (アプリと同じ向きにそろわない、揺れの内)。

| 形 | 1 VM あたり |
|---|---|
| gem 無し | 0 (基準) |
| Kernel の 2 つを普通の表に (d823002e) | +832 |
| Kernel も読み取り専用の層に (aaa1ec33、今の形) | **+384** |

384 バイトは層 6 枚 (Array・Hash・Integer・NilClass・Module・Kernel、それぞれ表の頭と片付け用の節で 2 回の確保)。
実機 (32 ビット) ではポインタが半分なので、これより小さい見込み (測っていない)。`GC.reset_stat` は GC の表が
14 から 15 になるだけで、容量 16 の中に収まり増えない。

`rake regress:run` は基準 (test/regress/sim_baseline.json、D2b より前) との比較で FAIL になる。差には D2b までの
変更 (FmrbUI の text_field ほか) も入っている。基準は更新していない (人が確かめてから)。

Retro の sim (`ONLY=retro`、今の形) は基準より +600〜+900 (デスクトップ +832〜+888、Kamon +792、MML +896)。
gem 無しの Retro は流していない (Modern で同じコミットの差を取ったので、時間を回さなかった)。差のうち 384 が
この gem、残りは D2b までの変更と見ている。

- **内蔵 RAM**: 増えるのは VM プール (実機では PSRAM) の中だけ。足した C は関数と `const` の表 (flash) で、
  static の変数は無い。fmrb_app.c の関数も変数を持たない。ESP32 のビルドをしない指示なので `regress:size` は
  流していない (読みの上で内蔵 RAM は増えない)。

## ビルド

lib/ と sig を直したので、linux・ネイティブ版・ブラウザ版・host の libmruby
(`components/picoruby-esp32/picoruby/build/` の family-mruby-native・family-mruby-wasm・host・family-mruby-linux)
と build-linux の libpicoruby-esp32.a を消して作り直した。**ESP32 の libmruby (esp32p4・ckpt-table-esp32p4) は
消していない**。次に ESP32 を作る前に `rake clean` が要る (しないと古い型 db と、この gem の無い libmruby が入る)。

## 残件

- ブラウザ版の 640x360 のページは切り替えない (P4-Nano・ネイティブ版と違う)。そろえるかは別の決定。
- `FmrbGfx#font_height` も sig と実装の形が違う (実装は family・size を受ける)。
- picoruby の pin を進めたら `lib/upstream/patch/.../numeric.c` の写しを消す。
- 家の MCP の native_up の説明 (「Screen 426x240」) は D2b の残件のまま。640x360 では宣言の無い全画面アプリが
  426x240 になることも書くとよい。
- picoruby の submodule の中の `lib/mruby/bin/mrbc` (gitignore の中の、別の作業の scratchpad を指していた
  シンボリックリンク) を、試しの host ビルドが一度書き換えたので消した。追跡物ではない。
