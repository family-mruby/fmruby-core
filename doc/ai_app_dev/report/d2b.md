# D2b 報告: D2 で見つかった本体の不足を直した

> 状態: 完了 | 更新: 2026-12-07 | fmruby-core (ブランチ feature/ai-dev-fixes、push していない) で FmrbUI の text_field が日本語を受け、ネイティブ版が 320x240・640x360 の画面で上がり、sig の核のクラスに実装にある 227 メソッドを足した。家の skill fmrb-app-new を 3.2.0 に合わせ、family-mruby-apps (ブランチ ai-app-dev) の MCP の screenshot に切り出しを足した

## 直した物

| | 中身 | コミット |
|---|---|---|
| 1 | FmrbUI の TextField が UTF-8 のバイトごとの key_down (ime の確定・かなモード) を集め、文字がそろったら足す。Backspace は 1 字ずつ (`String#length`・`[]` が文字で数えるので前のままで字単位)。`max` は半角の桁で数える (ASCII と半角カナは 1、ほかは 2)。ASCII の打ち方は前と同じ | daf4a5e0 |
| 2 | ネイティブ版の機械の定義の `screen.form` が 320x240 と 640x360 も受ける | 7fb2bf2e |
| 3 | sig の核のクラスに 227 メソッドを足した | c754ca74 |
| 4 | 家の `.claude/skills/fmrb-app-new/SKILL.md` (git 管理の外なのでコミットは無い) | — |
| 5 | family-mruby-apps の MCP の `screenshot` に `x y w h out` | 15e1c5c (ai-app-dev) |

### 1. text_field の日本語

- 集め方はシェル (`shell.app.rb` の `utf8_feed`) と同じ形: 先頭のバイトで残りの数を決め、続きのバイトを足し、
  途中で別のキーが来たら作りかけを捨てる。1 バイトの文字列は `" ".dup` + `setbyte` (Spinel のデスクトップの
  ファイル選択も同じ FmrbUI を使うので、両方の VM にある物だけで書いた)。
- `max` を桁にしたのは指示の「幅は字の幅で数える」から。ASCII だけなら前と同じ数なので、使っている所
  (talk_client・serial_terminal・receiving・ファイル選択・regress の fmrbui_sheet) の動きは変わらない。
  `set_field_text` で入れた文字は今までどおり `max` で切らない。
- 試験: `test/fmrb_ui/run.rb` に 13 項目 (バイトの組み立て、漢字の Backspace、桁の上限、半角カナ、途中のキー、
  全角の字の後のカーソル)。ネイティブ版で、かなモードで「abにほんごz」を打ち、Backspace 2 回、「あいう」を足すと
  `max: 12` で「う」が断られ、Enter で `[abにほんあい] len=7 bytes=17` がログに出た。

### 2. ネイティブ版の画面の大きさ: 選び方

**既存の `--set screen.form=WxH` (と機械の定義の `[screen] form`) に 2 つの値を足しただけ**にした。

- 画面の大きさはもともと機械の定義が決め、system_conf の `display_width/height` より勝つ
  (`fmrb_kernel.h`: 「ユーザの /etc は機械をまたいでついて回るが、画面はそうでない」)。system_conf に足すと
  この決まりとぶつかるので、引数 (`--set`) の側にした。新しい引数名は作っていない。
- 断っていたのは `native_machine_check` の 1 か所だけだった。カーネル・表示・合成は大きさを引数で受けていて、
  他は何も変えずに上がった。
- **640x360 では全画面のアプリはどれも 640x360 のまま** (ブラウザ版の 640x360 のページと同じ)。P4-Nano の
  「宣言の無い全画面アプリの間は 426x240 に切り替える」は入れていない。それを入れるには `fmrb_app_screen_mode_size`
  の `FMRB_MODERN_RESOLUTIONS` の枝をネイティブ版にも開き、`screen.form = "output"` (合成器の画面がちょうど
  640x360 になる場合) と分ける判断が要るため (残件)。
- パッケージ版の利用者へ: `--help` に 3 つの形を載せた。**man のページはパッケージに無い** (.deb を見た。
  `/usr/bin/family-mruby` と session の台本だけ)。代わりに既定の system_conf (`system_conf_native_release.toml`、
  利用者の /etc に写る物) と `config/machines/sdl.toml` の注釈に、大きさを選ぶ場所と `--set` の例を書いた。
  起動の台本 (launcher) は引数をそのまま渡すので、`family-mruby --set screen.form=320x240` で効く。
- 試験: `test/native/main.c` に 320x240・640x360 を受ける 2 項目。ネイティブ版を 320x240 と 640x360 で上げ、
  デスクトップと全画面のゲーム (shooter) が画面いっぱいに出るのを撮って見た。落ちた印 (Guru・abort) は 0。

### 3. sig の抜け

ネイティブ版 (3.2.0 の次のこのブランチ、標準の構成) でアプリを動かし、`instance_methods(false)`・
`private_instance_methods(false)`・`singleton_methods` を核のクラスごとに書き出して sig と突き合わせた
(実機・sim・ブラウザ版も mruby の gem の組は同じ: string-ext・array-ext・sprintf・pack・math・time ほか)。
足した物は名前の順で近い宣言の隣に置いた。要約は 111 バイト以内、例は 39 桁以内。素直な物は例だけ、
つまずく物 (Regexp を受けない gsub、ブロックが要る combination、引数 1 つの concat など) は散文も付けた。
挙動はすべて実際に呼んで確かめた。

| クラス | 足した物 |
|---|---|
| String (53) | `%` `+@` `-@` append_as_bytes ascii_only? b between? byteindex byterindex bytesplice capitalize(!) casecmp(?) center chop(!) chr codepoints concat count delete(!) delete_prefix(!) delete_suffix(!) dump each_codepoint gsub(!) hex insert lines next(!) oct partition prepend replace reverse(!) rpartition scrub slice! squeeze(!) sub(!) succ(!) swapcase(!) tr_s(!) unpack unpack1 upto |
| Array (52) | `*` `<<` append assoc bsearch bsearch_index combination compact(!) concat delete difference dig fetch fetch_values fill filter! find flatten(!) index insert intersect? intersection keep_if map! pack permutation prepend product rassoc repeated_combination repeated_permutation replace reverse(!) reverse_each rfind rindex rotate(!) select! size slice! to_h transpose union values_at |
| Enumerable (17) | all? any? collect detect entries find find_all grep include? inject max member? min partition reduce reject select sort |
| Hash (19) | assoc default(=) default_proc(=) each_value include? member? rassoc rehash reject(!) replace select(!) shift size store value? |
| Integer (14) / Float (12) | between? ceil div divmod fdiv finite? floor infinite? next quo step succ truncate upto / between? ceil div divmod fdiv finite? floor infinite? nan? quo step truncate |
| Symbol・Range・Proc・true・false・Exception | name to_proc / begin end include? member? / [] arity / & ^ \| (両方) / exception set_backtrace self.exception |
| Object (19) | attr_writer clone define_singleton_method frozen? instance_of? instance_variable_defined?・get・set instance_variables kind_of? methods object_id public_send send singleton_class |
| Kernel (11) | Array Float Hash Integer String caller eval fail format require usleep |
| Module (12)・Class (2)・File | alias_method ancestors class_eval const_get const_set constants define_method include? instance_methods method_defined? module_eval undef_method / new superclass / self.path |

- **受け手の無い関数 (`Integer()`・`format` など) は Kernel に置いた**。初めは Object に置いたら `rake ti:test`
  が 1 か所落ちた: エンジンの補完の候補は 64 個までで、型が 2 つの合併だとそれぞれ 32 個。`obj.` の候補に
  Object の物が混ざって String の `bytes` が 32 個に入らなくなった。エンジンは Kernel の物を受け手無しの呼び出し
  にだけ出し `obj.` には出さないので、Kernel に置くのが本来の形で、試験もそのまま通った。
- わざと足さなかった物: `_` で始まる名前、暗黙の変換とパターン照合の約束 (to_str・to_int・to_hash・
  deconstruct・deconstruct_keys)、hash・eql?、呼ばれる側のフック (method_added など)、一覧の反射
  (private_methods・public_methods・singleton_methods・local_variables・global_variables など)、Enumerator が
  要る物 (to_enum)、バッククォート、`!~` (Regexp が無い)、gets・getc、binding、iterator?、extern、
  require の内部 (load・load_file・load_paths・require_file・required?)、Dir.chroot、IO.open・sysopen、
  File.sysopen、`Integer.new` などの作れない new、Kernel の `self.` の写し (format・sleep など)。

#### sig にあって実装に無い物 (直すかは親が決める)

| sig の宣言 | 実際 |
|---|---|
| `Array#count` | NoMethodError (Enumerable にも無い) |
| `Hash#key`・`Hash#merge!`・`Hash#to_h` | NoMethodError (`merge` は有る) |
| `Integer#[]` | NoMethodError |
| `NilClass#to_i`・`to_f`・`to_h` | NoMethodError |
| `Class#name` | NoMethodError (`String.name` が呼べない。`to_s`・`inspect` は有る) |
| `Kernel#proc` | NoMethodError (`lambda` と `Proc.new` は有る) |
| `Object#relinquish` | NoMethodError (この VM には無い) |
| `GC.reset_stat` | NoMethodError |
| `String#__ljust_rjust_argcheck` | 内部用の名前が sig に載っている (上流の写し) |

意図どおりの物 (残してよい): Object の attr_accessor・attr_reader・include・private・public (クラスの本体で
Module の物が呼ばれる)、Kernel の yield・`->` (構文)、Enumerable#each (取り込む側が持つ)。

形が実装と違う物: `Hash.new` は sig が引数なしだが実装は既定の値とブロックを受ける (`Hash.new(0)` が動く)。
`FmrbGfx#text_width` は sig が引数 1 つだが実装は `(str, family = nil, size = nil)`。`max(n)` は受けない
(sig も受けない形で正しい)。sig の README の「既にある宣言は変えない」に従い、どれも触っていない。

ついでに見つけた実装の不具合: **`15.round(-1)` が 5 を返す** (20 のはず。`ceil(-1)`・`floor(-1)` は正しい)。

### 4. 家の skill (fmrb-app-new)

- `Array#pack` 無し → 有る (3.2.0 から)、`String#unpack` も有る。
- `text_width(str, :default)` → sig の形 (引数 1 つ) に合わせ、「今 set_font で選んでいる字で測るので、描くのと
  同じ字を選んでから測る」に。
- 3.2.0 で測った「無い物・有る物」の一覧 (Regexp・Struct・Enumerator、sort_by・sum・count・zip、Hash#fetch・
  merge!、Integer#clamp・even?・`[]`、nil.to_i、proc、Class#name / gsub・format・pack・inject など) と、
  `method_defined?` で確かめる手を足した。
- text_field が日本語を受けること、ネイティブ版を 320x240・640x360 で上げて窓が収まるかを見る手を足した。
- 他の API の名前 (`@gfx.`・`@ui.`・`FmrbApp.` ほか) は sig に全部あった。

### 5. family-mruby-apps の screenshot の切り出し

- `screenshot` に `x`・`y`・`w`・`h`・`out` を足した。撮った画面から矩形を切り出して `out` (この checkout の中の
  .png だけ) に書き、答えの絵は切り出した物にした (書いた物をモデルが見られる)。中身は `fmrb_dev.rb crop` の
  処理を `tools/fmrb_dev/crop.rb` に移して両方から使う。
- skill (fmrb-app) の店の絵の手順を MCP の切り出しに替え、CLI の crop は MCP の外の手として残した。
  app_env の段は「ランタイム (426x240) で動かして見たアプリは modern を確認済みとして書く」に。
- README の道具の表、mcp_smoke に 1 項目 (120x80 を切り出し、答えの絵とファイルの大きさを見る)。

## 確かめた結果

| 何を | 結果 |
|---|---|
| `rake regress` | host 43 組すべて通過、描画の記録 308 通過 |
| `rake native:test` | すべて通過 (machine の 2 項目を含む 564 項目ほか) |
| `rake ti:test` (型の db を作る) | 通過 |
| `ruby test/fmrb_ui/run.rb` | 通過 |
| `rake regress:screens` | 35 通過 / 0 失敗 (modern 9・retro 9・web 5・native 7・native-keys 5、12 分。エディタの 1 打鍵を含む) |
| ネイティブ版で text_field に日本語・Backspace | 上の 1 のとおり |
| ネイティブ版を 320x240・640x360 で起動 | デスクトップと全画面のゲームが画面いっぱい |
| family-mruby-apps の `rake` / `ruby tools/mcp_smoke.rb` | 通過 / all passed (切り出しの項目を含む) |

ビルド: sig と lib/ を直したので、linux・ブラウザ版・ネイティブ版の libmruby を消して作り直した
(`components/picoruby-esp32/picoruby/build/` の family-mruby-linux・family-mruby-wasm・host と
build-linux の libpicoruby-esp32.a)。**ESP32 の libmruby (esp32p4 ほか) は消していない** (graphics-audio の
ビルドと重ねないため)。次に ESP32 を作る前に `rake clean` が要る (しないと古い型 db と古い fmrb-ui.rb が入る)。

## 残件

- ネイティブ版の 640x360 で、宣言の無い全画面アプリを P4-Nano のように 426x240 へ切り替えるか (上の 2)。
- family-mruby-apps のランタイム (runtime_up) は 3.2.0 の .deb なので、まだ大きさを選べない。3.3.0 を
  release.env に入れたら runtime_up に画面の大きさの引数を足し、skill の「Screen sizes」節を直せる。
- 家の MCP (tools/mcp) の native_up の説明は「Screen 426x240」のまま (範囲の外なので触っていない)。
  `set: ["screen.form=320x240"]` で選べることを書くとよい。
- sig にあって実装に無い物・形の違う物 (上の表) と `Integer#round` の負の桁。
- man のページは無い。要るならパッケージに足す (今は `--help` と system_conf の注釈だけ)。
- 試しの探り (アプリのメソッド一覧を書き出す probe) はネイティブ版の /home に置いて動かし、消した。
