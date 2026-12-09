# Y5b の報告: 決まった gem を全端末に入れた (2026-12-09)

> 状態: 完了 | 更新: 2026-12-09 | mruby-eval (picoruby-eval と替える)・enum-ext・hash-ext・object-ext・numeric-ext・compar-ext・data・struct・catch・fiber・enumerator・enum-lazy を共通の gembox に入れ、全端末に入った。picoruby-eval の写しと core-ext の重なる 7 メソッドを外した (引数なしの `merge!` が ArgumentError になるなど 6 つの違いは上流に合わせる、ユーザ決定)。Fiber の決まりを「入れてよい」に改め、Retro の普通のアプリの区画を 532 KB にした。sig に約 110 のメソッドと 6 つのクラスを足した。内蔵 RAM は増えていない。flash は y5 の rec より Retro・Modern で +45 KB (sig の型 db の分)

指示は ../instruction_y5b.md。測定と推奨は y5.md、決定は plan.md の「決まったこと (2026-12-09)」。

## 0. まとめ

| 項目 | 結果 |
|---|---|
| 入れた gem (1 章) | 共通の gembox (`lib/upstream/family_mruby.gembox`) に mruby の gem 13 個 (mruby-binding は前から依存で入っていた)。y5 の rec と同じ組み合わせ。全端末の build config と checkpoint の表の組み立てが同じ gembox を読む |
| 外したもの (1・2 章) | picoruby-eval (gembox の行)、`lib/upstream/patch/picoruby-eval` の写しと setup.rake の行、core-ext の 7 メソッド (Array#count・Hash#key・merge!・to_h・nil の to_i・to_f・to_h) |
| core-ext と上流の違い (2 章) | 35 の呼び方を比べ、6 つが違った。動きが変わるのは引数なしの `merge!` (self → ArgumentError) と、CRuby に合うようになった 2 つ (frozen のハッシュへのブロックつき `merge!`、ブロックつきの `to_h`)。残り 3 つは例外の文言。ユーザ決定で上流に合わせた (上書きしない) |
| Fiber の決まり (3 章) | doc/reference/mruby_task_fiber.md を「入れてよい」に書き換え。y4a・y5 の結果と、今も禁止のこと (1 つの context を Task と Fiber で共有させる) を書いた |
| Retro の区画 (4 章) | NARYAv3 の普通のアプリの区画 512,000 → 544,768 B (532 KB)。Headless の S3 (StickS3・AtomS3R) は 500 KB のまま。PSRAM の割り振りへの響きなし (S3 の区画は全部静的。同時に開けるアプリの数・大きい区画は同じ) |
| sig (5 章) | 既存の 8 ファイルに足し、6 ファイル (Comparable・Struct・Data・Fiber・Enumerator・Binding) を新しく作った。「ブロックなしは NotImplementedError」の注記 (Enumerator が無かったため) を直した |
| 内蔵 RAM (6 章) | 全機種で増えていない (基準 develop より DIRAM -464〜-4,004、y5 の rec と同じ値) |
| flash (6 章) | y5 の rec に対して、エディタのある 3 機種 (NARYAv3・TAB5・NARYAv4) が +45.0〜45.2 KB (sig の型 db の分)、エディタの無い Headless 2 機種は -1.4〜-1.5 KB (core-ext の 7 メソッドの分) |
| 確認 (6 章) | `rake regress` host 44/44・描画 290/290。`regress:size` ok。`regress:run` は基準 (develop) との比べで FAIL のまま (y4f・y5 と同じ見え方、基準は更新していない)。`regress:checkpoint WEB=0` ok (前に運べたものは全部運べる。新しく入った Fiber・Enumerator・Data・Struct も一時的なアプリで運べた。運べないものは見つからなかった)。`regress:screens` 35/35 |
| gem の動き (6.5) | y5 の確かめを sim (Retro) の一時的な試験のアプリで 1 回: 42/42 ok (y5 の 34 項目の形に、ブロックなしの 4 つと Task の中の Fiber の 3 つを足した)。eval_free も ok |

## 1. 入れたものと外したもの

- `lib/upstream/family_mruby.gembox` の Optional の後ろに、`conf.gem gemdir:` で mruby-binding・mruby-eval・mruby-enum-ext・
  mruby-hash-ext・mruby-object-ext・mruby-numeric-ext・mruby-compar-ext・mruby-data・mruby-struct・mruby-catch・mruby-fiber・
  mruby-enumerator・mruby-enum-lazy (上流の stdlib.gembox と同じ書き方。y5 の rec と同じ組み合わせ)。依存 (enum-lazy → enumerator・
  enum-ext、hash-ext → array-ext) は名前で解ける (array-ext は各 build config が前から入れている)。
- picoruby-eval の行を外し、`lib/upstream/patch/picoruby-eval/src/mruby/eval.c` (3.4.0 の irep の直し、上流 #622 でマージ済み) と
  rakelib/setup.rake のその行を外した。mruby-eval は irep を GC に返すので、`flash/app/test/eval_free.app.rb` は sim (Retro) で
  全部 ok (`eval("1 + 1")` と階の大きさの proc の増え 0、eval が作ったメソッド・クラス・proc は GC の後も動く)。
  doc/eval_irep_leak/plan.md と doc/reference/picoruby_upstream_pr_candidates.md に 1 行ずつ足した。
- picoruby サブモジュールの中の `picoruby-eval/src/mruby/eval.c` には前の setup の写しが残っている (もうビルドに入らない。
  サブモジュールを上流に合わせ直すときに消える)。
- gembox の注釈 (Fiber を入れない理由) を「Task の中の Fiber は動く。context を共有させない」に直した。

## 2. picoruby-fmrb-core-ext の重なり

### 2.1 比べ方

一時的な試験のアプリ (35 の呼び方、コミットしていない) を、sim (Retro) で 3 つの版で流した。(a) gem を入れる前 (core-ext だけ)、
(b) gem を入れて core-ext から 7 つを外した版、(c) gem を入れて core-ext もそのままの版。CRuby 3.4 でも同じものを流した。

### 2.2 違ったもの

| 呼び方 | 前 (core-ext) | 今 (mruby の ext) | CRuby |
|---|---|---|---|
| `h.merge!` (引数なし) | self を返す | **ArgumentError** "wrong number of arguments (given 0, expected 1+)" | self を返す |
| `frozen_h.merge! { }` (引数なし、ブロックつき) | self を返す (例外なし) | FrozenError | FrozenError |
| `h.to_h { \|k, v\| [v, k] }` | ブロックを無視して self | 変換したハッシュ | 変換したハッシュ |
| `h.merge!(1)` | TypeError "Integer cannot be converted to Hash" | TypeError "no implicit conversion of Integer into Hash" | ext と同じ |
| `h.merge!(1) { }` | 上と同じ文言 | TypeError "Hash required (Integer given)" | "no implicit conversion ..." |
| `a.count(1, 2)` | ArgumentError "(given 2, expected 0..1)" | ArgumentError "(given 2, expected 0)" (上流の文言の誤り) | "0..1" |

- 同じだったもの (29): 引数なし・引数あり・ブロックつき・引数とブロックの両方 (引数が勝つ) の count、`==` で数えること、
  ブロックの中で配列を変えたとき、Hash#key (見つからない・`==`・最初のキー・引数なしの ArgumentError)、引数 1 つ・2 つ・
  ブロックつき・自分自身の merge!、frozen のハッシュへの merge! (引数あり)、引数なしの to_h が self を返すこと、
  to_h・nil の to_i・to_f・to_h (毎回新しいハッシュ) と、それぞれに引数を渡したときの ArgumentError。
- 例外のクラスはどれも同じ。動きが変わるのは引数なしの `merge!` だけで、sig (`merge!: (Hash other)`) に載っている形ではない。
- (c) は (b) と 35 項目すべて同じだった。core-ext の読み出し専用の表は ext の定義の後ろに回るので、ext を入れた時点で core-ext の
  7 つは呼ばれていなかった。外して減るのは flash だけ。
- ユーザ決定 (2026-12-09): 上流に合わせる。`merge!` の上書きは足さない。

### 2.3 外したもの

- `lib/gems/picoruby-fmrb-core-ext/src/core_ext.c` から 7 つの関数と表を外した。残りは Integer#[]・Module#name・Kernel#proc・
  relinquish (重なる gem が無いもの。class-ext・proc-ext は候補でない)。
- ホストの試験 (`test/core_ext`) は、ホストの mruby に同じ ext の gem (array-ext・enum-ext・hash-ext・object-ext) を入れ、同じ
  項目をそれに対して流すようにした。ブロックつきの to_h と引数なしの merge! (ArgumentError) を足した (57 項目)。

## 3. Fiber の決まり

doc/reference/mruby_task_fiber.md を書き換えた。

- 決まり: mruby-fiber・mruby-enumerator・mruby-enum-lazy を全端末に入れる。アプリは Fiber・外部イテレータ・ブロックなしの
  each_slice・with_index・lazy を使ってよい。
- 根拠: 前の決まりの元になった 3 つの壊れ方 (`Fiber.current` と `Enumerator#next` の後に VM を閉じると不正な free、Fiber の中で
  タイムスライスが尽きると Task が黙って止まる、Task の中の `Fiber#transfer` で残りが走らない) が、新しい mruby (f601369b9) で
  ホスト (y4a、ASan を含む)・sim と Retro の実機 (y5) のどれでも起きない。上流の mruby-task の README も「Fiber はどこでも普通に
  動く」に変わった。
- 今も禁止: 1 つの `mrb_context` を Task と Fiber で共有させること (`status` の同じ値をスケジューラと mruby-fiber が読み書き
  する)。Ruby のアプリの書き方では起きず、C の gem で context を直接いじるときの注意。transfer で入った Fiber・C から resume した
  Fiber の中では `Task.pass`・`sleep` などが使えないこと (mruby-task の README の決まり) も書いた。
- 入れた後の sim (Retro) で、アプリの本体での `Fiber.current`、Task の中の Fiber の resume、`Fiber#transfer` で戻ることを
  確かめた (6.5)。

## 4. Retro の区画

### 4.1 変えたもの

`components/fmrb_common/include/fmrb_mem_config.h` の `FMRB_MEM_POOL_SIZE_USER_APP`: S3 の分岐を Retro と Headless に分け、
Retro (NARYAv3) を 500 KB (512,000 B) から 532 KB (544,768 B) にした。Headless (`FMRB_HW_FAMILY_MINI`、StickS3・AtomS3R) は
500 KB のまま (決定は Retro の区画。このマクロを読むのは fmrb_mem の fmrb_mempool.c だけで、そこは hw の定義を受ける)。
大きい区画 (1 MB) は変えていない。sim・ネイティブ版・ブラウザ版・Modern は別の分岐で変わらない。

y5 の実機の値 (Board Tour、rec の版) に当てると、実行中 (デスクトップだけ) 365,816 B は 71.4% → 67.2%、巡回の終わり
381,224 B は 74.5% → 70.0%。

### 4.2 PSRAM の割り振りへの響き

| 項目 | 値 | 響き |
|---|---|---|
| S3 のアプリの区画の確保 | 普通 1 つ・大きい 2 つ、全部静的 (PSRAM の .bss) | 静的な分が 32 KB 増え、PSRAM のヒープの空きが 32 KB 減るだけ |
| 同時に開けるアプリの数 | 3 (普通 1 + 大きい 2) | 変わらない (区画の数は同じ) |
| 大きい区画 | 1 MB x 2 | 変わらない |
| ほかの静的な使い道 (SYSTEM・KERNEL・SYSTEM_APP・OVERLAY・エディタの文書・/tmp・ログ) | 500 KB・500 KB・800 KB・500 KB・1 MB・512 KB・128 KB | 変わらない |
| PSRAM のヒープの空き (y5 の NARYAv3 の実機のログ) | 起動直後 1,364,276 B、アプリ 3 つを開いた最小 1,213,672 B | 広げた後は最小で約 1,181,000 B の見込み |

区画を書いている文書 (doc/reference/app_memory.md の表と S3 の節、gc_monitoring.md、ruby_network_api_design.md) を直した。
実機での確かめはしていない (指示どおり)。

## 5. sig

既存のファイルに足したもの:

| ファイル | 足したもの |
|---|---|
| enumerable.rbs | sort_by・sum・group_by・each_slice・each_cons・tally・min_by・max_by・minmax・each_with_object・flat_map・filter_map・first・take・drop・take_while・drop_while・zip・find_index・none?・one?・count・uniq・lazy |
| hash.rbs | dig・fetch・slice・except・transform_values・transform_keys・compact・invert・update。merge! (いくつでも・ブロック)・to_h (ブロック) の形を直した |
| object.rbs | then・yield_self・tap・itself・instance_exec・instance_eval (文字列も) |
| kernel.rbs | catch・throw・binding。eval に binding・file・line |
| integer.rbs | even?・odd?・zero?・positive?・negative?・digits・pow・gcd・lcm・bit_length・clamp |
| float.rbs | clamp・positive?・negative? |

新しいファイル: comparable.rbs (clamp・between?)、struct.rbs (Struct.new・members・to_a・values・to_h・[]・[]=・each・size・==)、
data.rbs (Data.define・with・members・to_h・==)、fiber.rbs (Fiber.new・resume・Fiber.yield・alive?・Fiber.current・transfer)、
enumerator.rbs (with_index・with_object・next・peek・rewind・size・Enumerator.new)、binding.rbs (eval・local_variable_get・set・
local_variables・receiver)。

- 実装 (mrblib と C の定義) を読んで引数を書いた。要約は 111 バイト以内 (全部の sig で確かめ、超えているのは前からある
  fmrb_midi.rbs の 2 行だけ)。
- 直した注記: 「ブロックなしは NotImplementedError (Enumerator が無い)」と書いていた 10 か所 (Array#combination・permutation・
  reverse_each・select、Hash の見出しと each_key、Dir.foreach・Dir#each・each_child、Integer#step) を「ブロックなしは Enumerator を
  返す」に。実装はどれも `to_enum` を返す形で、sim で Array#select・combination・Hash#each_key・Dir.foreach を確かめた。
  Enumerable#inject・sort の「sum・sort_by は無い」も直した。Hash の見出しは「既定値は渡せない」をやめ、fetch と Hash.new を書いた。
- sig を直した後は `rake clean` してからビルドした。

## 6. 確認

### 6.1 rake regress

host 44/44 (core_ext の試験を直した後。直す前は core_ext が Array#count の NoMethodError で落ちた。ホストの mruby に ext の gem が
無かったため)、描画 290/290。

### 6.2 rake regress:size ALL=1 FIRMWARE_ONLY=1

ok (基準 develop 4452d6c5 との比べで内蔵 RAM が増えていない)。y5 の rec (y5 の時の json) との比べ:

| | NARYAv3 | TAB5 | NARYAv4 | STICKS3 | ATOMS3R |
|---|---:|---:|---:|---:|---:|
| app の像 | 7,434,720 | 7,579,648 | 7,558,656 | 5,697,424 | 5,682,688 |
| y5 の rec との差 | +45,008 | +45,152 | +45,152 | -1,504 | -1,440 |
| 区画の空き | 953,888 (11.4%) | 743,424 (8.9%) | 764,416 (9.1%) | 790,640 (12.2%) | 805,376 (12.4%) |
| DIRAM (基準との差) | 121,083 (-464) | 129,232 (-464) | 124,706 (-490) | 110,523 (-4,004) | 110,159 (-4,004) |

- y5 の rec との差は全部 libmruby の中 (TAB5 の size-components で +45,155)。sig の型 db (`picoruby_ti_builtin_database.c`、
  picoruby-ti の gem) が大きくなった分: 前と今の sig から作った db をホストでコンパイルすると text 455,866 → 502,313 (+46.4 KB)。
  エディタの無い Headless 2 機種 (FMRB_EDITOR=0) は db を持たないので増えず、core-ext の 7 メソッドの分だけ減った。
- DIRAM は y5 の rec と同じ値 (TAB5 129,232・NARYAv4 124,706・STICKS3 110,523・ATOMS3R 110,159)。
- 一番空きが少ないのは TAB5 の 8.9% (y5 の all と同じくらい)。

### 6.3 rake regress:run

基準 (develop) は更新していない。基準との比べは y4f・y5 と同じく FAIL のまま (コンパイル直後が sim の GC の頁の段差で +26〜35 KB、
Modern の system_desktop が +33.5 KB、Transfer +47.5 KB)。逆に実行中の Kamon・MML・StackChan Remote・FlappyDemo は基準より
17〜29 KB 少ない (y4f の減らした分)。Retro の sim (64 ビット) の主な値:

| | 値 |
|---|---|
| 控え (idle → closed) | kernel 131K → 149K、desktop 292K → 301K |
| 実行中 | Kamon 479K、MML 471K、StackChan Remote 458K、FlappyDemo 496K、Transfer 783K |
| コンパイル直後 (used / peak) | Kamon 479,984 / 616,552、MML 475,880 / 572,152、StackChan Remote 463,880 / 548,232、FlappyDemo 510,096 |

(y5 は同じ日の base との差で見た。rec の Kamon は base +5,992。今回は y5 の時の値の控えが無いので、基準との比べだけを載せる。)

### 6.4 rake regress:checkpoint WEB=0

ok (standard・mruby の 2 構成とも、5.1 分)。前から運べていた場面は全部運べる (再起動・待ってから・断る・ファイルを開いたまま
断る・Window・自分で頼む・shell・別のネイティブ版へ・Window の移動・テーマ・言語・requires・Asterism での移動・断られ方)。
「names alike」は 4860 (y4f) → 5083 (足した gem のクラスとメソッドの名前の分)。

道具の場面は Fiber・Struct・Data を持たないので、新しく入ったものは一時的な試験のアプリ 3 つ (コミットしていない) で、
ネイティブ版 (標準の構成) の `fmrb_native.rb app checkpoint <pid> --restart` で確かめた。

| 運んだもの | 結果 |
|---|---|
| 止まっている Fiber (resume の途中で `Fiber.yield`)、`(1..1_000_000).each` の `next` の途中、`lazy.map`、Data の値、Struct の値 (書きかえた後) | 運べた。起動し直した後、Fiber・Enumerator は止めた所の次から (fib 9 → 10、enum 9 → 10)、Struct の欄も続きから。像 29,721 B |
| Task が Fiber の中で `sleep_ms` で待っている間 | 運べた。Fiber の中の数え (k 9 → 10) と本体が続く。像 24,090 B |
| C で書かれた繰り返し (`times`・`upto`・`step`・`each_char`・`each_byte`・Hash#each) の Enumerator を `next` の途中で | 運べた。`times`・`upto`・`step` は続きから進む |

**運べないもの (新しく入ったもの): 見つからなかった。** 前に運べたもので運べなくなったものも無い。今の決まりで断られるもの
(C の関数から呼ばれたブロックの中で頼む・開いた File を持つ、など) は前と同じで、gem を入れたことで増えたものは無い。
ブラウザ版との場面 (WEB=0 で飛ばした) と実機は流していない。

### 6.5 gem の動き (sim、一時的な試験のアプリ)

y5 6 章の 34 項目を、入れた版の sim (Retro) で 1 回流した。y5 の 34 項目の形 (eval 4・enum-ext 8・hash-ext 5・object-ext 3・
numeric-ext 6・compar-ext 1・data と struct 2・catch 1・enumerator と lazy 4) に、regexp が無いこと 1、ブロックなしで Enumerator が
返ること 4 (Array#select・combination・Hash#each_key・Dir.foreach)、Task の中の Fiber 3 (`Fiber.current`、Task の中の Fiber の
resume、`Fiber#transfer` で戻る) を足して 42 項目。**42/42 ok**。regexp は入れていないので y5 の regexp の 4 項目は「Regexp が
無い」1 項目にした。続けて `flash/app/test/eval_free.app.rb` も全部 ok。試験のアプリは消した (コミットしていない)。

### 6.6 rake regress:screens

35/35 通過 (Retro 9・Modern 9・ブラウザ版 5・ネイティブ版 7・ネイティブ版のキー 5、12.6 分)。エディタの 1 打鍵とアプリの開閉を含む。

## 7. 残件 (Y6 へ)

- family-mruby-apps の app-guide と skill の「無いもの」の一覧を直す (sort_by・sum・dig・tap・Struct・Fiber・Enumerator・catch・
  文字列の instance_eval などが使えるようになった。Regexp は無いまま)。
- リリースノートの Highlights: Fiber・Enumerator・足した gem・eval のエラーの位置。引数なしの `Hash#merge!` が ArgumentError に
  なったことを書く。
- sig の型 db が Retro・Modern で +45 KB。flash の空きは TAB5 で 8.9%。減らすなら db の持ち方 (要約の文字列の重なりなど) を見る。
- Retro の実機で 532 KB の区画を確かめる (Board Tour の実行中が 67% 前後になるか)。ユーザが求めたら。
- regexp は内蔵 RAM の増え (シンボルのリストが書き換えられる配列になる分) を直してから改めて (y5 2.3)。

## 親の検収 (2026-12-09)

- コミット 6 つ。範囲の外の変更なし、個人の値なし。区画の変更は fmrb_mem_config.h の Retro の枝だけで、Headless (FMRB_HW_FAMILY_MINI) は 500 KB のまま。
- 親が `rake regress` を流し直した: host 44/44、描画の記録 290/290。
- 型 db の +45 KB (エディタのある 3 機種、TAB5 の区画の空き 8.9%) はユーザに伝えて判断を聞く。
