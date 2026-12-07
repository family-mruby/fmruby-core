# AREA512 のアプリを Family mruby で動かす

> 状態: 進行中 | 更新: 2026-12-07 | A1〜A5 済、A6 は P4-Nano と Retro の実機で確認済 (残りは 3.3.0 のリリース)。 AREA512 (Cardputer の PicoRuby の OS) の Ruby の API を全部移し、そのアプリを書き換えずに動かす。 AREA512 互換層は App Store の AREA512 ランチャー 1 本が持つ。店にはランチャーと tour、ゲームは AREA512 から写したフォルダをランチャーが出す

## 目的

[AREA512](https://github.com/engneer-hamachan/area512) (MIT) は M5Stack Cardputer
(ESP32-S3、内蔵 RAM 512 KB) の上で動く PicoRuby の OS で、端末の上で書いて動かす
ゲームと道具を持つ。その Ruby の API を Family mruby に全部移し、AREA512 のアプリを
ソースを書き換えずに Family mruby の Window で動かす。同じ PicoRuby の系統どうしで、
アプリが行き来できることを示す。

## 方針

- 対象は mruby (PicoRuby) のエンジンだけ。Spinel は対象にしない (後から読むファイルを
  前もって C にできない)。MicroPython の API とアプリ (Space Lander) は対象外。
- **AREA512 の Ruby の API は全部移す** (2026-12-06 ユーザ決定)。ゲームで使う物だけに絞らない。
  ただし HW 系 (GPIO・I2C・SPI) は移さない (同日ユーザ決定)。
- **App Store (family-mruby-apps) に置くのは AREA512 ランチャーと tour の 2 本** (2026-12-07 ユーザ決定)。AREA512 のゲームと道具は、
  AREA512 のリポジトリからフォルダを写して使う (`/home/area512/` か SD の `/sd/area512/`。ランチャーが一覧に出す)。
  店のエントリの形 (ゲーム・道具 9 本) は手元のブランチに残してある。fmruby-core の本体には
  ゲームを入れない。AREA512 互換層は Ruby で App Store に置くが、重い所 (Widget・Dot) は本体の C の
  mrbgem にする (2026-12-06 ユーザ決定で方針を変えた。当初は本体に AREA512 専用の物を入れない方針)。
- AREA512 互換層は ** AREA512 ランチャー 1 本** (`area512_runner`) が持つ。ゲームはそれぞれ
  数行の `.app.rb` (AREA512 互換層を require し、元のソースを読むだけ) を付けて、ほかのアプリと
  同じくランチャーに出す (2026-12-06 ユーザ決定)。ゲームは AREA512 ランチャーに頼るので、store に
  依存の仕組みを足す。
- **AREA512 固有の API を一通り試せるデモ** (`area512_tour`、App Store、 AREA512 ランチャーに頼る) を作る
  (2026-12-06 ユーザ提案)。AREA512 の API だけで書き、Family mruby の API は使わない。
  そうすれば Cardputer の本物の AREA512 でも同じものが動き、両方の画面を見比べる
  互換の確認になる。段ごとに、その段で移した API の場面を足していく。
- AREA512 の SD の根は `/home/area512/` に読み替え、全アプリで共用する (2026-12-06 ユーザ決定)。
- AREA512 ランチャーはランチャーに出し、説明と、入っている AREA512 のアプリの一覧を見せ、一覧から起動もできる
  (2026-12-06 ユーザ決定)。
- 矢印キーは AREA512 と同じく ANSI の並び (`"\e[A"` など) で渡す (AREA512 の Writer がそれを読む)。
- Retro では AREA512 のアプリは大きい VM プール (`large_memory = 1`、1 MB) で動かす。素のアプリが既に
  約 300 KB (32 ビット) で、 AREA512 互換層を足すと 500 KB に収まらないため。大きいプールは 2 つなので、Retro で
  同時に動く AREA512 のアプリはほぼ 1 本。併せて AREA512 互換層を削る (2026-12-06 ユーザ決定)。
- 文字 (2026-12-06 ユーザ決定): AREA512 も Family mruby も LovyanGFX の efontJA。12・16 は同じ字形。
  10 は efontJA_10 の全字形 (220 KB) を本体 (graphics-audio のファーム・P4 のフォントの区画 font_ja・sim 系) に足し、
  一般のアプリからも `set_font(:ja, 10)` で使える (今 10 を頼むと 8 の美咲が選ばれているアプリは 10 に変わる)。
  区画の表は変えない (font_ja の残りは約 65 KB、WROVER のファームの区画の残りは約 193 KB。picorabbit P6 の
  「残り 200 KB」の線を少し下回るが、フォントはこれ以上増やさない見込みなので許す、2026-12-06 ユーザ決定)。14 は 12 で代用。24 は 12 を `set_text_size(2)` で 2 倍にして描く (日本語も出る)。
  全字形の 14 (375 KB)・24 (726 KB) は足さない (区画の作り直しが要るため)。
- AREA512 のアプリは同時に 1 本。各エントリの `.app.toml` に `exclusive_group = "area512"` を付け、カーネルが
  窓を開く前に 2 本目を断る (2026-12-06 ユーザ決定)。AREA512 のクラスはエディタの型の補完 (sig) に入れない (同日)。
- ゲームのソース (`.rb`) は元のまま置き、元の著作権の表示 (LICENSE) を添える。
  コンパイル済みの `.mrb` は版が合わないので置かない。

## 分かっていること (A0、2026-12-06)

- **別のファイルを読む口は既にある**: picoruby-require (`require`・`load`・`require_relative`、
  中は Sandbox) と picoruby-eval がビルドに入っていて、Chat アプリが
  `require "/app/modern/chat/talk"` でファイルを分けている。本体に足す物は無い
  (当初の A1 は取り下げ)。
- **AREA512 のアプリの形** (Bomb・Solitair を読んだ結果):
  - `main.manifest` に並んだファイルを順に読む。最後のファイルの末尾が `Bomb.new.run`。
  - アプリが自分でループを持つ: 描く → `STDIN.getch` でキーが来るまで止まる → を繰り返す。
  - 色は RGB888 (Family mruby は RGB332、`FmrbGfx.rgb_to_332`)。ゲームは色を `Widget.theme_*` から取る。
  - 文字は efont の 10・12・14・16・24 (Family mruby の `:ja` は 8・12・16、Retro は 12 まで)。
  - 定数は `unless const_defined?` で守ってある (同じ VM で何度も走らせる前提)。
  - Solitair は記録を `SD.write("/data/solitair.txt", ...)` に書く。
- **移す API** (AREA512 の `components/area512/sig/picoruby/*.rbs`、数は def の数):

  | 種類 | クラス | 受け方 |
  |---|---|---|
  | 描画 | Display 8、Sprite 13、BandedSprite 15、QuaternarySprite 13、Dot 11 (`.a5d`) | `@gfx` と Family mruby のスプライトへ。BandedSprite は帯に分けず 1 回で描く |
  | 部品 | Widget 61、WidgetList 16、WidgetTextView 8 | AREA512 の見た目のまま Ruby で書き直す (元は C) |
  | 入力 | IO (io/console) 12: `STDIN.getch`・`raw`・`read_nonblock` ほか | キーの溜まりから取る。止まる getch は、ループを別のタスクで回す (Shell の getch と同じ作り、main/ruby/default_app/shell.app.rb) |
  | ファイル | SD 5、File・Dir | SD の根を端末の置き場 (例 /home/area512/) に読み替える |
  | 実行 | Area512 1 (`run_next`)、Sandbox 37 | `run_next` は今のアプリが終わったら次を起動。Sandbox は picoruby の物 (既にある) との差を埋める |
  | 機械 | Machine 17、RNG 6 | 既にある物との差だけ足す |
  | HW | GPIO 35、I2C 8、SPI 20 | 移さない (ユーザ決定)。Family mruby の GPIO・I2C はそのまま使える |
  | 言語の核 | String・Array・Hash ほか | picoruby の物。差があれば記録する |

## 段

- **A1 AREA512 ランチャーの骨格と、ゲームが動く最小の互換** (完了 2026-12-06、report/a1.md): `area512_runner` (AREA512 互換層) と、
  Bomb・Solitair の `.app.rb`。互換は Display・Sprite・BandedSprite・IO (getch)・RNG・
  Machine の差・SD・`require` の受け流し・`Widget.theme_*`。sim で 2 本を最後まで遊ぶ。
- **A2 部品とデモの骨格** (完了 2026-12-06、report/a2.md): Widget・WidgetList・WidgetTextView の全部。AREA512 の Gallery (部品の見本) を
  動かして見比べる。デモ `area512_tour` を作り、A1 と A2 の API の場面を入れる。
- **A3 絵** (完了 2026-12-06、report/a3.md): Dot (`.a5d` の読み書きと描画)・QuaternarySprite。Paint・Dot を使うアプリを動かす。デモに絵の場面を足す。
- **A4a 本体の直し (fmruby-core と graphics-audio)** (完了 2026-12-06、report/a4a.md): efontJA_10 を `:ja` の 10 として全端末に足す
  (graphics-audio の WROVER のファーム・P4 のフォントの区画・sim 系、`FmrbGfx::FONT_AVAILABLE`・sig)。
  描画側の「スプライトの絵に描く」向け先が全アプリで 1 つしかない不具合を、canvas ごとに持つよう直し、
  絵の透ける色を替える命令を足す (A3 で発見、2026-12-06 ユーザ決定)。
- **A4b 重い所を C に (fmruby-core の mrbgem)** (完了 2026-12-06、report/a4b.md。キーを待つモーダル・read_key・Dot.edit の入口は Ruby に残る): Widget・WidgetList・WidgetTextView の全部と Dot (読み書き・
  画素・重なりの判定・編集器の描画) を、本体の C の mrbgem (`picoruby-fmrb-area512`) に移す (2026-12-06 ユーザ決定)。
  Ruby 版は消す (本体の決まり: 古いコードを残さない)。AREA512 のアプリは同時に 1 本だけ動けばよいので、
  C の側の状態は 1 組でよい。VM プールを約 190 KB (32 ビット) 減らし、全 AREA512 アプリを Retro の通常の
  500 KB のプールに入れることを狙う。速さ (1 画面の描き時間) を Ruby 版と比べる。
- **A4c 残りの互換と、コピーするだけで動く置き場** (完了 2026-12-07、report/a4c.md): AREA512 のアプリのフォルダ (main.manifest のある物) を、
  GitHub からそのまま写して `/home/area512/` の下か SD の `/sd/area512/` の下 (3 段目まで) に置けば、
  AREA512 ランチャーの一覧に出て起動できる。App Store から入れた物 (`/app/usr/`) も同じ一覧に出る
  (2026-12-06 ユーザ決定)。起動は AREA512 ランチャーの中の、ランチャーに出ない受け手のアプリ
  (例 `area512_host.app.rb`) にフォルダを渡す形 (カーネルの spawn の open_path と file_selected、
  doc/user_extension/assoc)。File Manager で main.manifest を開いても起動する (関連付け)。
  データの置き場は今どおり `/home/area512/`。
 14 は 12、24 は 12 の 2 倍。Sprite を A4a の直しに合わせる。Area512.run_next・Display の残り
  (brightness・console・full_screen)・IO のクラスメソッド・Sandbox の差・`Machine.get_hwclock` の sim での扱い。
  AREA512 ランチャーは `large_memory` を外す (画面だけで通常のプールに入るため)。表示名を "AREA512 Launcher"・"AREA512 ランチャー" にする (2026-12-06 ユーザ決定、id の area512_runner は変えない)。AREA512 の道具のアプリ
  (Writer・Calc・Scheduler・Slide・Theme) を元のソースのまま動かす。デモに残りの場面を足す。
  テーマの CRT 風の見た目は移さない (ユーザ決定)。
- **A5 store の依存 (fmruby-core の appstore.app.rb と family-mruby-apps の道具)** (完了 2026-12-07、report/a5.md。registry の版は上げず、`requires`・`min_os` を末尾に足した。File Manager は関連付けを開くたびに読み直す):
  registry にエントリの依存 (例 `app_requires = ["area512_runner"]`) を足し、入れるとき
  先に AREA512 ランチャーを入れる。古い端末の store が依存を知らないときの見え方も決める。
  A4b で C の mrbgem を本体に入れるので、それを持たない古いファームでの見え方 (要るファームの版) も決める。
  決定 (2026-12-06 ユーザ): 依存は黙って一緒に入れ、ゲームを消してもランチャーは残す (消すのは利用者、頼る物が
  あれば確認)。古いファームでは一覧に出すが「要 <版> 以降」の印を付けて入れる操作を断る。
- **A6 store へ**: AREA512 ランチャーと、動いたアプリを元のソースのまま、LICENSE と出どころ
  (`app_source`) をつけて出す。

## 受け入れ条件

- AREA512 の Ruby のアプリ (ゲーム 2 本と道具 7 本) を、ソースを書き換えずに sim と Tab5 で
  動かせる。ゲームは勝ち負けの画面まで遊べる。
- AREA512 の sig の Ruby の API が全部ある (HW 系の GPIO・I2C・SPI は除く。ほかに無い物は理由を report に書く)。
- store からゲームを入れると AREA512 ランチャーも入り、ゲームがランチャーに出て起動できる。
- VM プールと内蔵 RAM の消費を、 AREA512 ランチャーなし・ありで測って report に書く。内蔵 RAM は増やさない。
- デモ `area512_tour` が、移した API を全部 1 回以上使い、sim と Tab5 で最後まで通る。
- `rake regress` が通る。

## 未確定事項

- Retro (320x240) とブラウザ版での env の範囲。
- 上流のアプリが更新されたときの追い方 (手で写すか、道具で写すか)。
- デモを本物の AREA512 (Cardputer) で動かして見比べるか (機器の用意しだい)。
