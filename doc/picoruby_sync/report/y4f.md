# Y4f の報告: Retro の VM の基礎の増えを調べて減らした (2026-12-08)

> 状態: 完了 | 更新: 2026-12-08 | NARYAv3 の実機で、mruby の VM を開いた直後の生きている分は develop 307,448 → branch 328,184 (+20,736)。内訳は GC の頁 3 枚 (+7.8 KB、生きているオブジェクト +275)・mrb_state +1,568・gem の分 (json +3.3 KB、uri +2.0 KB、socket +1.6 KB、kernel-ext +1.3 KB ほか)。動きを変えずに 2 つ減らした: メソッドの表の余りを VM を開いた後に返す (-19 KB)、自前の gem の引数なしの `private` をやめる (Env -21 個、-1 KB)。Board Tour (512,000 B の区画) はコンパイル直後 66.6% → 62.9%、実行中 73.3% → 69.3% (develop 61.9%・66.3%)。速さは同じ、内蔵 RAM の増えなし。sim の実行中は y4e より 22〜26 KB 減った。regress・checkpoint WEB=0 は通過。選択の要るもの 5 つ (5 章)

指示は ../instruction_y4f.md。元の測定は y4a.md (sim の内訳)・y4b.md (実機の値と board_tour)・y4d.md (メソッドキャッシュ)。

## 0. まとめ

| 項目 | 結果 |
|---|---|
| 測り方 (1 章) | 一時的な道具 (コミットしていない): VM を開いた直後の使用量を全部の VM で 1 行、`Rand Check` の VM だけ gem の初期化の 1 つごとに完全な GC をかけて、使用量・生きているオブジェクトの種類ごとの数・GC の頁の数を出す。develop の木の写しと branch の両方に入れ、実機で board_tour を流した |
| develop → branch の内訳 (2 章) | 開いた直後の生きている分 +20,736: GC の頁 +3 枚 (約 7.8 KB。Proc +157・Env +61・クラス +11・特異クラス +11 ほか +275 個)、mrb_state +1,568 (キャッシュ 64 件 +1,280 を含む)、gem の分 (頁を除く) 合わせて約 +11 KB |
| 減らしたもの (3 章) | (1) メソッドの表を VM を開いた後に大きさに合わせる (lib/upstream の picoruby-machine の alloc.c、-19 KB)。(2) 自前の gem 17 ファイルで、引数なしの `private`・`protected` を `private def ...` に書き換えた (Env -21 個、-1 KB) |
| VM プール (4 章、Board Tour、512,000 B) | 開いた直後 334,248 → 314,208 (develop 308,808)。コンパイル直後 341,176 (66.6%) → 321,960 (62.9%) (develop 316,688、61.9%)。実行中 375,320 (73.3%) → 354,768 (69.3%) (develop 339,680、66.3%) |
| 速さ | vm_methods_bench の最良は前と同じ (loop 628・fib 128・so_lists 507・hash 242・bytes 710・json_parse 321 ms) |
| 内蔵 RAM | `regress:size FIRMWARE_ONLY=1 ONLY=naryav3` ok (DIRAM 121,083、基準 (develop) より -464 で y4a と同じ)。実機の M1\|boot_start も y4b の branch と同じ 320,292 |
| 確認 (6 章) | `rake regress` host 44/44・描画 290/290、`regress:run` (下)、`regress:checkpoint WEB=0` (下) |
| 利用者から見える動き | 変わらない (メソッドの見える範囲は全部のクラスで前と同じことを確かめた、3.2) |

## 1. 測り方

- 板は NARYAv3 (S3) だけ。USB ホスト PC のローカルにして、書き込み・シリアルの capture・ファイル転送をそちらで動かした。
- develop の木は、fmruby-core を家の作業の場所の tmp/ に写して develop に切り替えた (submodule と vendor の pin も develop に)。
  develop は `rake flash:keep_home_serial`、branch は MCP の flash (keep_home、serial) で焼き、/home は 2 回とも控えて戻した。
  その後の branch の版は app だけ焼いた (storage は同じ)。
- 試験のアプリ (board_tour・rand_check・task_turns・vm_methods_bench) はシリアルのファイル転送で /app/test に置き、
  `/etc/system_conf.toml` の `startup_app` を board_tour にした (終わったら消し、元の内容に戻した)。
- 一時的な道具 (コミットしていない。測った後に消した):
  - fmrb_app.c の VM を開いた直後に使用量を 1 行 (全部の VM、GC はかけない)。
  - mruby の gem_init.c の生成に、gem の初期化の 1 つごとに呼ぶ口を足した。`Rand Check` の VM のときだけ、そこで完全な GC を
    かけて、使用量・生きているオブジェクトの種類ごとの数・Env を持つ Proc の数・GC の頁の数を出す。Board Tour には GC を
    足さないので、Board Tour の値は y4b と同じ測り方になる (develop の値は y4b と同じ 316,688 が出た)。
  - ホストの 64 ビットの組み立て (checkpoint の表を作る組み立て) にも同じ道具を入れ、何が増えたか (Env を持つ Proc の中身、
    メソッドの表) の見当に使った。
- 「開いた直後」はアプリの本体を読む前、「コンパイル直後」はログの「VM pool after compile」、「実行中」は board_tour の
  最初の待ち (デスクトップだけ) の間の周期のダンプ (y4b と同じ)。

## 2. develop と branch の内訳 (実機)

### 2.1 全体

| 項目 | develop | branch (直す前) | 差 |
|---|---:|---:|---:|
| 開いた直後 (GC なし、Board Tour) | 308,808 | 334,248 | +25,440 |
| 開いた直後 (完全な GC の後、Rand Check) | 307,448 | 328,184 | +20,736 |
| 開いた直後のごみ (上の 2 つの差の目安) | 1,360 | 6,064 | +4,704 |
| sizeof(mrb_state) | 9,032 | 10,600 | +1,568 |
| GC の頁 (1 頁 128 個、約 2.6 KB) | 31 | 34 | +3 |
| 生きているオブジェクト | 3,887 | 4,162 | +275 |

- GC の頁は develop も branch も 1 頁 128 個だった (develop の main 側のヘッダの定義は 256 だが、gc.c は gem の中で 128)。
- 種類ごと (develop → branch): Proc 2,349 → 2,506 (+157)、Env 362 → 423 (+61)、クラス 228 → 239、特異クラス 318 → 329、
  モジュール 61 → 64、iclass 15 → 19、文字列 452 → 475、配列 71 → 73、ハッシュ 21 → 22、オブジェクト 4 → 5、istruct 0 → 1。
- mrb_state の +1,568 は、メソッドキャッシュ 64 件 (+1,280、y4d) と新しい mruby の欄 (+288)。

### 2.2 gem ごと (頁の段差を除いた分、B)

gem の初期化の 1 つごとに完全な GC をかけて数えた。頁が増えた段の 2,600 B は頁の分として引いた。

| gem | develop | branch | 差 | 生きているオブジェクトの差 | 中身 |
|---|---:|---:|---:|---:|---|
| mruby 本体 (gem の前) | 28,296 | 30,064 | +1,768 | +2 | mrb_state +1,568 |
| picoruby-json | 3,152 | 6,440 | +3,288 | +89 | 上流の新しい json.rb。Proc +49、attr の Proc と Env が 23 組 (JSON::State ほか)、クラス +3 |
| picoruby-uri (新しい gem) | 0 | 1,976 | +1,976 | +42 | 前は net-http の中にあった |
| picoruby-net-http | 13,920 | 12,800 | -1,120 | -25 | uri が外に出た分 |
| picoruby-socket | 3,240 | 4,840 | +1,600 | +39 | Proc +27 |
| mruby-kernel-ext | 88 | 1,384 | +1,296 | +8 | クラス 3 つ |
| picoruby-env | 736 | 1,344 | +608 | +29 | ENV のメソッドが Ruby で書かれた |
| picoruby-require | 376 | 920 | +544 | +9 | |
| picoruby-fmrb-app | 37,088 | 37,616 | +528 | +13 | Env +13 (3 章の 2) |
| mruby-random (新しい gem) | 0 | 472 | +472 | +1 | |
| mruby-binding | 432 | 832 | +400 | +6 | |
| picoruby-yaml | 504 | 832 | +328 | +17 | Proc +15 |
| mruby-array-ext・string-ext・dir | 1,136 | 1,760 | +624 | +19 | 新しい mruby の mrblib のメソッド |
| ほか (const・kernel・task ほか) | | | 約 +900 | | |
| 合計 | | | +12,912 | | 頁の分 (+3 頁、約 7.8 KB) と合わせて +20,736 |

- y4a の sim の見立て (オブジェクト +234、Proc +159、Env +60) と同じ形。sim では 1,024 個の頁 1 枚 (+41 KB) に見えた段差が、
  実機では 128 個の頁 3 枚 (+7.8 KB)。
- Env の +61 の中身 (ホストで Env を持つ Proc を調べた):
  - **引数なしの `private`・`protected` が、クラスの本体の Env を作る (+30)**。新しい mruby は、引数なしの `private` の効き目を
    eval やブロックからも見えるように、クラスの本体の Env に書く (class.c の `vis_scope_persist`、CRuby の cref と同じ考え)。
    そのため本体の Env がメソッドの Proc の上 (upper) に残る。30 のうち 22 は自前の gem (FmrbApp・FmrbUI・FmrbMidi ほか)、
    8 は上流の gem (Sandbox・Signal・Net::HTTP・Net::WebSocket ほか)。
  - attr_reader・attr_accessor の Proc と Env の組 (+27、json +23、uri +6、net-http -6 ほか)。attr のメソッドは 1 つごとに
    C の Proc と 1 つの値を持つ Env を作る (前の版も同じ作り)。
- 開いた直後のごみ (+4.7 KB) は、新しい mruby の `attr_*` が定義した名前の配列を返すようになったことほか。最初の GC で消える。

### 2.3 新しい mruby と関係なく大きいもの (メソッドの表)

ホストで全部のクラスのメソッドの表を数えた: 表 410 個に 3,245 件、確保は 5,072 件 (余り 1,827 件)。mruby の表は 8・16・32 ... と
倍に伸ばして返さない (class.c の `mt_put`)。実機では 1 件 12 B なので約 22 KB が使われない場所だった。develop も同じ作り
(develop の class.c の表も同じ) で、増えたのではなく前からあった分。

## 3. 減らしたもの

### 3.1 メソッドの表を VM を開いた後に大きさに合わせる (-19 KB)

- `lib/upstream/patch/picoruby-machine/src/mruby/alloc.c` (前からの whole-file copy) の `mrb_open_with_custom_alloc` で、
  `mrb_open()` の後に全部のクラス・モジュール・特異クラスの表を、確保を件数に合わせて縮める。縮めるのは割り当て器
  (`mrb_basic_alloc_func`、estalloc の realloc) を直に呼ぶ。`mrb_realloc` は失敗すると GC を始めるので、ヒープをなめている
  途中では使わない (estalloc の縮める realloc は失敗しない)。
  Family mruby のどの VM (アプリ・Services・checkpoint の表を作るホストの組み立て) もこの関数で開く。
- 動きが変わらない理由: 探す所は件数 (`size`) の分だけを走る (`mt_get`)。後からメソッドを足すと、件数から倍に伸びる
  (前と同じ規則)。読み出し専用の表 (ROM) は触らない。モジュールの表は include した iclass と同じものなので、モジュールの側で
  1 回だけ縮める。縮める realloc が失敗したら元の表のまま。
- 速さ: ヒープを GC なしで 1 回なめるだけ (`mrb_gc_each_live_object`、上流の API)。GC の時間は足していない。
- 副作用: 既にあるクラスにアプリが後からメソッドを足すと、倍に伸びる元が前より小さいので、伸びた後の大きさが前と違う
  (例: 100 件の表に 1 件足すと 200 件。前は 128 件の表に足して 128 件のまま)。checkpoint の表を作るホストの測定で、運べる
  アプリの基準が +256 B (116,120 → 116,376) になったのはこの分。アプリが自分のクラスに定義するメソッドは新しい表なので関係ない。
- 上流が表を縮める (か伸ばし方を変える) ようになったら外す (ファイルの注釈に書いた)。上流への PR の候補 (7 章)。

### 3.2 自前の gem の引数なしの `private` をやめる (Env -21 個、約 -1 KB)

- lib/gems の 17 ファイル (fmrb-app・fmrb-ui・fmrb-gfx・gfx_block・p5・fmrb-tilemap・fmrb-uart・fmrb-midi・fmrb-mml・fmrb-smf・
  picorabbit_renderer・midi_device・midi_mml・io・rx8900・rx8130・bmi270) で、引数なしの `private` (と `protected`) の行を消し、
  その後ろの同じ深さの `def` を `private def ...` にした (道具で書き換え、`def self.` や `attr_*` が混ざる所が無いことを確かめた)。
- picorabbit_parser.rb は、`private` の後が `def self.` だけ (引数なしの `private` は特異メソッドに効かない) なので触っていない
  (Env は 1 つ残る)。
- 動きが変わらないこと: ホストの組み立てで、名前のある全部のモジュール (302 個) の public・private・protected のインスタンス
  メソッドと、特異クラスの private の一覧を、書き換えの前と後で出して比べ、全部同じだった。NARYAv3 に入らない rx8130・bmi270 は
  書き換えた所を目で確かめた。

### 3.3 減らした量 (実機、Rand Check の VM、完全な GC の後)

| | 直す前 | 直した後 | 差 |
|---|---:|---:|---:|
| 開いた直後 (生きている分) | 328,184 | 308,040 | -20,144 |
| メソッドの表の確保 (件) | (ホストの見積もり 5,072) | 3,244 (余り 0) | |
| Env | 423 | 402 | -21 |
| 生きているオブジェクト | 4,162 | 4,141 | -21 |

develop (307,448) との差は +592 まで縮んだ。新しい mruby で増えた分 (2 章) はそのまま残り、前からあった余り (2.3) を返した分で
打ち消した形。

## 4. VM プール (実機、y4b と同じ測り方)

Board Tour (Retro の小さいアプリの区画、512,000 B):

| 時点 | develop | 直す前 | 直した後 |
|---|---:|---:|---:|
| 開いた直後 (GC なし) | 308,808 (60.3%) | 334,248 (65.3%) | 314,208 (61.4%) |
| コンパイル直後 (used / peak) | 316,688 / 349,400 (61.9%) | 341,176 / 375,128 (66.6%) | 321,960 / 355,904 (62.9%) |
| 実行中 (デスクトップだけの間のダンプ) | 339,680 (66.3%) | 375,320 (73.3%) | 354,768 (69.3%) |
| 実行中 (巡回の終わり) | 329,856 (64.4%) | 382,448 (74.7%) | 368,208 (71.9%) |

ほかのアプリ (大きい区画、コンパイル直後の used): Kamon 335,960 / 363,696 / 345,128、MML 334,024 / 361,024 / 342,704、
FlappyDemo 362,320 / 393,408 / 375,168、Task Turns 315,832 / 339,304 / 320,016、VM Methods Bench 343,384 / 368,024 / 349,640
(develop / 直す前 / 直した後)。

- 実行中の値は回収の時機で動く (y4b 6 章の 2)。巡回の終わりは、develop は途中で回収が走って下がり、branch は走らずに積み上がった
  ところで、直した後も 7 割を少し超える。
- 直した後の版 (道具なし) と道具入りの版で、Board Tour の値は同じだった (道具は Rand Check の VM でしか GC をかけない)。

## 5. 選択の要るもの (入れていない)

| # | 何を | 背景 | 選択肢 | 推奨 |
|---|---|---|---|---|
| 1 | Retro のメソッドキャッシュ | mrb_state の +1,280 B (VM ごと) は 64 件のキャッシュ (y4d) | 64 件のまま / 32 件 (-640 B) / なし (-1,280 B、y4b でメソッドの多い台本が 1〜6 割遅くなる側) | **64 件のまま**。1.3 KB に対して速さの差が大きい |
| 2 | VM を開いた直後の完全な GC | 開いた直後のごみが develop より +4.7 KB 多い (2.2)。コンパイル直後の値はこれを含む | 入れない / mrb_open の後に 1 回 GC (コンパイル直後 -4.7 KB の見込み、アプリの起動ごとに完全な GC 1 回の時間が足される。時間は測っていない) | **入れない**。コンパイル直後は 62.9% に戻り、最初の回収で消える分 |
| 3 | attr のメソッドの Env | attr の Proc は 1 つごとに Env を持つ (実機で 389 組、Env 1 つ約 44 B)。attr_accessor の読みと書きは同じ名前の Env を別々に作る | 何もしない / mruby の class.c を上書きして読みと書きで Env を共有 (約 -54 個、-2.4 KB) / 名前ごとに共有 (さらに -86 個ほど、表が要る) | **上流への PR の候補にして、上書きはしない**。class.c (約 5,700 行) の whole-file copy の手間に対して量が小さい |
| 4 | Retro で gem を外す | gem ごとの VM の分 (実機、頁を含む目安): picoruby-asterism 約 41 KB・fmrb-asterism 約 11 KB・asterism-zenoh 約 8 KB、fmrb-midi 約 30 KB、picorabbit 約 15〜20 KB、net-http 約 18 KB、socket 約 7 KB、net-websocket 約 7 KB、json 約 9 KB、mbedtls 約 4 KB、uri 約 2 KB | 今のまま / Retro だけ外す (アプリから使えなくなる) / 使うときに読む形に作り直す (大きい作業) | **今のまま**。Y5 で gem を足すときに、この表を見て一緒に決める |
| 5 | Retro の小さいアプリの区画 (512,000 B) | 直した後はコンパイル直後 62.9%、実行中 69.3% (巡回の終わり 71.9%) | 今のまま / 区画を広げる (PSRAM の割り振りが変わる) | **今のまま**。Y5 で gem を足して 7 割を超えるようなら改めて |

## 6. 確認

| 道具 | 結果 |
|---|---|
| `rake regress` | host 44 suites 44 passed、描画の記録 290 runs 290 passed (直し終えた後にもう一度流して同じ) |
| `rake regress:size FIRMWARE_ONLY=1 ONLY=naryav3` | ok。DIRAM 121,083 (基準 -464、y4a の branch と同じ)、IRAM 16,384 (+0)、app の像 7,307,328 |
| `rake regress:run` (基準は更新していない) | 基準 (develop) との比べで FAIL のまま (y4c 以降と同じ。コンパイル直後が sim の 1,024 個の頁の段差で +28 KB)。実行中は全部のアプリで y4e より 22〜26 KB 減り、develop より少ない (下の表)。2 回流して同じ数 |
| `rake regress:checkpoint WEB=0` | ok (standard・mruby とも、5.2 分。4860 names alike は前と同じ) |
| 実機 | crash の印 0 (5 回の起動)。M1\|boot_start internal 320,292 (y4b の branch と同じ)、IRAM free 123,536。最後の版で Kamon を startup_app にして小さい区画で開き、コンパイル直後 345,128 (大きい区画と同じ値)、落ちない |
| 速さ (vm_methods_bench の最良、ms) | 直した後 loop 628・fib 128・so_lists 507・hash 242・bytes 710・json_parse 321。y4b の branch (628・128・507・241・747・335) と同じ |

regress:run の sim の値 (used、B。y4e は y4e.md 3 章、develop は基準):

| 場面 | アプリ | develop (基準) | y4e の後 | 今回 | y4e との差 |
|---|---|---:|---:|---:|---:|
| idle (Modern) | system_desktop | 830,264 | 883,216 | 817,232 | -65,984 |
| idle (Modern) | Services | 532,448 | 540,272 | 516,264 | -24,008 |
| running (Modern) | Kamon | 507,944 | 508,432 | 483,312 | -25,120 |
| running (Modern) | MML | 501,776 | 502,104 | 477,224 | -24,880 |
| running (Modern) | StackChan Remote | 485,752 | 489,144 | 463,416 | -25,728 |
| running (Modern) | Spinel Hello | 431,504 | 480,672 | 454,128 | -26,544 |
| running_tools (Modern) | FlappyDemo | 536,752 | 527,104 | 502,584 | -24,520 |
| running_transfer (Modern) | Transfer | 754,160 | 814,352 | 789,488 | -24,864 |
| running (Retro) | Kamon | 509,712 | 510,248 | 484,864 | -25,384 |
| running_transfer (Retro) | Transfer | 754,184 | 814,312 | 789,552 | -24,760 |

- sim は 64 ビット (表の 1 件 16 B) なので、実機 (12 B) より減りが大きい。Modern の system_desktop (mruby) の -66 KB は、
  表の分 (約 25 KB) に回収の時機の差が重なったもの (大きい VM で、ダンプの時点のごみの量で動く)。Spinel のプログラム (カーネル・エディタ・Retro の
  デスクトップ) は mruby の表を持たないので変わらない。
- コンパイル直後 (Kamon 472,456 ほか) が基準より +28 KB なのは、sim の頁 1 枚 (1,024 個、約 41 KB) の段差 (y4a 1.2)。

## 7. 上流への候補

- mruby: gem の初期化の後にメソッドの表を縮める (`mrb_open` の終わり、または `mrb_init_mrbgems` の後)。マイコンでは VM ごとに
  20 KB 前後。動きと速さは変わらない (3.1)。
- mruby: `mod_attr_define` で attr_accessor の読みと書きの Env を共有する (5 章の 3)。
- 自前の gem の書き方として、クラスの本体では引数なしの `private` より `private def` を使う (3.2)。上流の gem
  (Sandbox・Signal・Net::HTTP・Net::WebSocket) にも同じ形の Env が 8 つある。

## 8. 後片付けと板の状態

- 板: feature/picoruby-sync の最後の版 (道具なし、この段の直しを含む) を app だけ焼いた (確認の後に alloc.c の realloc の呼び方を変えたので、もう一度作り直して焼いた)。storage は直す前の branch の版で全部
  焼いたもの (この段で storage は変わっていない)。試験のアプリ 4 つと /app/test を消し、`/etc/system_conf.toml` を書き換える前の
  内容に戻した (MD5 で確かめた)。/home の控えは ~/asterism_keys/devices/ の下に 2 つ (消していない)。capture を止め、lend して、
  ポートの電源を切った。ほかの板 (Tab5・P4-Nano)・WROVER には触れていない。
- 道具: fmrb_app.c の行・gem_init の生成の口は消した (fmruby-core の作業の木に残っていない)。develop の写し (tmp/ の下) は消した。

## 親の検収 (2026-12-08)

- コミット 2 つ (+report)。個人の値なし。実機は USB ホスト PC に返り、電源が切れている。
- メソッドの表を縮める直し: mruby f601369b9 の mrb_mt_tbl は `mrb_mt_entry` (値・シンボル・flags の組) の配列なので、
  件数 (size) に縮めても欠けるものはない。後でメソッドを足すと MT_ALLOC から倍々に伸びる作りもそのまま。ROM の表は飛ばしている。
- private def への書き換えは、全 302 モジュールで見える範囲が前と同じことをサブが確かめている。
- 親が `rake regress` を流し直した: host 44/44、描画の記録 290/290。
- 5 章の選択は全部「今のまま」が推奨で、Y5 で gem を足すときに一緒に決める。attr の Env の共有は上流の候補の台帳に足した。
