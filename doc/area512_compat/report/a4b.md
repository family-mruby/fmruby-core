# A4b 報告: 重い所を C に (Widget・WidgetList・WidgetTextView・Dot を本体の mrbgem へ)

> 状態: 完了 (Retro のプールの判断を残す。6 章) | 更新: 2026-12-06 | 本体に C の mrbgem `picoruby-fmrb-area512` を足し、Widget の 61 個・WidgetList・WidgetTextView・Dot (読み書き・push・overlap?・編集器) とスプライトの描く命令を C にした。互換層の Ruby 版は消し、キーを待つ所 (モーダル 6 つ・read_key・Dot.edit) だけ Ruby に残した。見た目は A2・A3 の写しと画素で一致 (違いは入力と乱数の差だけ)。互換層全体の VM プールは 32 ビットで 314 KB → 109 KB。内蔵 RAM +0、ファーム +41〜45 KB。速さは sim では差が出ない。指示書は instruction_a4b.md

## 1. コミット

push・マージはしていない。

| リポジトリ (ブランチ) | コミット | 中身 |
|---|---|---|
| fmruby-core (`feature/area512-a4a`) | `cb4033da` feat(area512): AREA512's Widget, WidgetList, WidgetTextView and Dot in a C gem | gem 本体、ビルドへの組み込み、`fmrb_gfx_drawer_of`、THIRD_PARTY_LICENSES |
| family-mruby-apps (`area512-compat`) | `9d4b507` feat(area512): Widget, WidgetList, WidgetTextView and Dot from the firmware | 互換層の組み替え、LICENSE・README、runner 0.4.0、registry |
| fmruby-graphics-audio | なし | A4b では触っていない |

この report と doc/area512_compat/ は追跡していない置き場なのでコミットしていない (指示どおり)。前からある関係ない変更 (doc/README.md・submodule の印・graphics-audio の display_conf_linux.txt・flash/home/) にも触れていない。

## 2. 作った物

### 2.1 本体の gem (`lib/gems/picoruby-fmrb-area512/`)

| ファイル | 中身 |
|---|---|
| `src/picoruby_fmrb_area512.c` | gem の入口 (ports の init/final を呼ぶだけ。他の fmrb の gem と同じ分け方) |
| `ports/esp32/a512.h` | 内部の宣言と、gem 全体の説明 |
| `ports/esp32/a512_core.c` | 持ち主 (1 本だけ)、窓の drawer、スプライトを描く先として読む所、字の幅・切り取り・`>` の印、テーマの読み込み、`Area512` の `_attach`・`color`・`font_key`・`font`、`Area512::Draw` (width・height・_font_size・fill・pixel・line・rect・fill_rect・circle・fill_circle・text)、`FmrbApp._area512_native` |
| `ports/esp32/a512_widget.c` | Widget の 61 個のうち 54 個 (色・寸法・text_width・clip・描く部品の全部) と、モーダルの状態 (`_modal_open`・`_modal_key`・`_modal_result`) |
| `ports/esp32/a512_list.c` | WidgetList・WidgetTextView (C のデータ。行は足すたびに VM に取る) |
| `ports/esp32/a512_dot.c` | Dot (load・overlap?・width・height・painted_*・push・delete) と編集器の状態 (`_edit_open`・`_edit_key`) |
| `LICENSE` | AREA512 の出どころと MIT の表示 |
| `mrbgem.rake` | picoruby-fmrb-app に頼る |

- **何も定義しないで入っている**: どの VM にも足すのは `FmrbApp._area512_native` 1 つだけ。互換層の核がこれを呼ぶと、その VM に Area512・Area512::Draw・BandedSprite・Widget・WidgetList・WidgetTextView・Dot を定義し、gem を取る。ほかのアプリの VM プールは変わらない (5.3)。
- **1 本だけ**: C の側の状態 (持ち主・窓の drawer・テーマ・字の表・開いているモーダル・編集器) は 1 組、`FMRB_EXT_RAM_BSS_ATTR` で PSRAM に置いた。持ち主が生きている間に 2 本目が呼ぶと `RuntimeError: AREA512 apps run one at a time: close <アプリ名> first`。持ち主が mrb_close で閉じれば gem の final で放す。強制終了 (mrb_close なし) で残った持ち主は、アプリの番号と世代 (gen) と VM の番地で生死を見て、死んでいれば取り直す。
- **描く先**: アプリ境界 (`fmrb_gen/fmrb_boundary.h`) の関数を窓の drawer で呼ぶ。drawer は picoruby-fmrb-app に足した `fmrb_gfx_drawer_of(mrb, gfx)` (gfx.c、宣言は `picoruby_fmrb_app.h`) で FmrbGfx から取る。互換層のスプライト (Ruby の物) は変数から読む: `@img` (描画側の絵。BandedSprite には無い)、`@dx`/`@dy`、`@width`、`@height`、`@_font_size`、`@pal` (QuaternarySprite の色の組)。絵に描くときは 1 回の呼び出しで 1 度だけ `set_sprite_image_target` で向けて最後に戻す (A3 は命令ごとに向けて戻していた)。例外を上げる前には必ず戻す。
- **窓の字の大きさ**: 窓には `FmrbGfx#set_font` を mrb_funcall で呼ぶ (窓の枠を描いたあと戻す仕組みがその変数を読むため、A3 と同じ)。前と同じ大きさなら送らない。絵には `set_font_raw` を直接。
- **テーマ**: `/home/area512/etc/theme` を `fmrb_hal_file` で読む。規則は Ruby 版と同じ (`key=0xRRGGBB`、6 つのキー、無ければ AREA512 の既定)。
- **メモリ**: リスト・本文・ドットの中身は `mrb_malloc` (アプリの VM プール、つまりアプリの fmrb_mem の溜まり)。素の malloc は使っていない。WidgetList は AREA512 の固定の 6.6 KB の表でなく、足すたびに 8・16・…・128 行と広げる。
- **ビルドへの組み込み**: `family_mruby.gembox`、`rakelib/setup.rake` (lib/gems から写す)、`components/picoruby-esp32/CMakeLists.txt` (linux と ESP32 の両方)、`hosted/hosted.cmake` (ネイティブ版・ブラウザ版)、`tools/ckpt_table/ckpt_table.cmake` (チェックポイントの表を作る道具)。
- **ライセンス**: `THIRD_PARTY_LICENSES.md` に 20 番目の節 AREA512 (目次・どこで使うか・MIT の全文)。gem の LICENSE と、C のファイルの先頭の注釈 (英語) に出どころ。
- **sig**: 書いていない (7 章に案)。

### 2.2 キーを待つ所は Ruby に残した

AREA512 の C のモーダルは stdin を待つ。ここでは鍵が互換層の窓のループ (Area512App#on_event) に届き、ゲームのタスクは `sleep_ms` で待つ。**C の関数の中ではタスクが切り替わらない** (mruby-task は C の呼び出しをまたいで止まれない。`sleep` の実装も "can't sleep across C function boundary" を出す。A2 の const_missing と同じ理由)。そこで:

- C がモーダル (と編集器) を 1 つ開いて持ち、描く。Ruby が 1 キーずつ渡す。
- Ruby に残したのは `a512_keys.rb` の Widget.read_key・input・input_number・confirm・dialog・menu・alert・`_modal` と Dot.edit (合わせて 68 行)。初めて呼ばれたときに読む (核の `Widget.method_missing`・`Dot.method_missing` から)。
- 見た目と動きは C の modal.c・dot_editor.c と同じ (4 章で画素まで一致)。

### 2.3 互換層 (family-mruby-apps `apps/area512_runner/`)

| ファイル | A3 | A4b |
|---|---|---|
| `area512.rb` (核) | 21,176 B | 14,976 B: Display・BandedSprite (draw などだけ)・キー・ファイルを読む口・スタブ・Area512App。描く命令・色・字・テーマ・Widget の群の表を消した |
| `a512_keys.rb` | - | 新規 (2.2) |
| `a512_sprite.rb` | 4,401 B | 2,232 B (下の 2.4) |
| `a512_quaternary.rb` | 1,548 B | 1,679 B (透かす番号の検査を push に移した) |
| `a512_sdfat.rb` | そのまま | そのまま |
| 消した物 | - | `a512_widget`・`a512_w_base`・`a512_w_bar/panel/text/table/indicator/chart/control/modal`・`a512_widget_list`・`a512_widget_text_view`・`a512_dot`・`a512_dot_edit` (14 ファイル、約 47 KB) |
| `LICENSE`・`README.md` | - | 新規。AREA512 の表示と、層が AREA512 の Ruby の API と C を読んで書いた物だという出どころ |

- **gem の無い古いファーム**: 核が `FmrbApp.respond_to?(:_area512_native)` を見て、無ければ窓に「AREA512 app stopped: This AREA512 app needs Family mruby 3.3.0 or later (its firmware has no AREA512 gem).」を出し、キーで閉じる (`retro_old_firmware.png`、メソッドの名前を変えて sim で確かめた)。2 本目も同じ窓に「AREA512 apps run one at a time: close Bomb (AREA512) first」(`retro_second_app_refused.png`)。
- `require 'area512-widget'` などの受け流しはそのまま。`'area512-dot'` も何も読まない (false) に変えた。
- runner 0.4.0。ゲームの各エントリは変えていない (6 章で large_memory を残したため)。

### 2.4 Sprite を A4a の直しに合わせた (A4a の残件)

`push(x, y)` は絵の透かしを切って (`set_sprite_image_transparent(id, 0, false)`) 押す、`push(x, y, t)` は t を透かす色にして押す。前と同じなら送らない。A3 の「最後に全体を塗った色だけ正しく透ける」制約と、描いた色を覚える 32 バイトの表と、絵を作り直す手は無くなった。tour の SPRITE BOX と QUATERNARY は A3 の写しと画素で一致 (4 章)。向け先は A4a で canvas ごとになったので、1 呼び出しの間向けたままでもほかのアプリの命令が入らない。

## 3. 見立てと違った点

- **sim では速さが変わらない** (5.2)。1 画面の時間はほぼ全部が描く命令を送る側 (境界・host の列・線) で、VM の命令を実行する分は小さかった。C にして減るのは VM プールと、実機での VM の時間。
- **モーダルと Dot.edit の入口は C にできない** (2.2)。指示書の「Widget の 61 個全部を C で」は 54 個 + モーダルの中身。止まる条件 (見た目・動きが合わない) には当たらないと見た。
- **Retro の通常のプールにはまだ入りにくい** (6 章)。互換層は 205 KB 減ったが、素のアプリが 32 ビットで 315 KB あり、ゲームの元のファイルが 34〜106 KB ある。
- **regress:run が基準から落ちる**が、A4a のコミットの時点で既に同じだけ落ちている (5.3)。A4b の差は 0。
- AREA512 の WidgetList は 1 本 6.6 KB の固定の表だった (Ruby 版は配列)。ここでは行を足すたびに広げる形にした。
- A3 の写しの `retro_tour_19_dot.png` の右下の絵は、A3 の Modern での描き足しの前のもの。edit.a5d の中身の差で、描き方の差ではない。

## 4. 見た目の比較

sim の画面を `tools/fmrb_pngdiff.rb` で A3 (無い物は A2) の写しと比べた。範囲はメニューバー (時計) を除いた y 12 以下の全部。

### Retro

| 画面 | 結果 |
|---|---|
| Gallery PARTS・TABLE・CHART・LIST (m j j m j のあと)・TEXT・TEXT を 2 回送った所 (日本語の折り返し)・MODAL | 一致 (0 画素)。ただし TABLE は A2 の写しにマウスの矢印 (53 画素)、TEXT の 1 行目は marquee の位置 (描いた回数で動く) が違うので、その行を除いて 0 |
| Gallery のモーダル: 一覧 (MODALS)・input (! を足した所)・confirm・dialog (右へ)・menu (初期位置 1)・alert | 一致 (0 画素) |
| Gallery: input で BS と Enter のあと / number で "x7" → 57 → 10 / confirm で y | 足の行の文 (結果) だけ違う (写しは別の操作の後)。number の画面は写しが無いので目で見た |
| tour 22 場面 | 19 場面が 0 画素。違ったのは RNG + MACHINE (乱数・時刻)、SD (書いた時刻)、DOT (edit.a5d の中身、3 章) だけ |
| Dot.edit: 開く・色 2 で線・ペン・色 a・当たり x・保存・閉じる・開き直す | 描き方は A3 と同じ。保存したファイル (680 B) に塗りと当たり (6,7) が入り、開き直すと同じ絵 |
| Solitair の終わりの画面 | 0 画素 |
| Bomb・Solitair (遊んでいる間)・Paint (描く) | 乱数・操作が違うので画素は比べず、目で見た。崩れ無し |
| AREA512 ランチャーの一覧から Enter で Bomb | 起動した |

### Modern

| 画面 | 結果 |
|---|---|
| tour 22 場面 | Retro と同じ: 19 場面が 0 画素、違いは RNG・SD・DOT の 3 つ (同じ理由) |
| Gallery CHART | 0 画素 |
| tour の MODALS (menu → number)、Dot.edit で描いて保存 | 動いた (`modern_tour_17_modals_*.png`、`modern_dot_edit.png`、`modern_tour_19_dot_saved.png`) |
| Bomb・Solitair・Paint | 起動と画面 (乱数・操作の差のみ) |

**違いは見つからなかった** (入力・乱数・時刻・データの差を除く)。

## 5. 計測

### 5.1 VM プール

sim (64 ビット) はデバッグサーバの `gc` のあとの `ps` の `mem_used`。A3 の欄は**同じファーム** (A4b の gem 入り) で A3 の互換層を置いて測った物、括弧の数字は A3 の report の値。

| 状態 | A3 | A4b | 差 |
|---|---|---|---|
| AREA512 ランチャーの画面 | 477,304 | 477,304 | 0 |
| Bomb (起動した所) | 627,664 (630,200) | 596,040 | -31,624 |
| Solitair (起動した所) | 705,984 | 672,312 | -33,672 |
| Gallery (PARTS を開いた所) | 704,968 (704,616) | 591,368 | -113,600 |
| Gallery (モーダルを全部使った後) | (741,408) | 592,496 | -148,912 |
| tour (題の場面) | 758,104 | 660,792 | -97,312 |
| tour (全場面と Dot.edit の後) | (835,656) | 665,168 | -170,488 |
| Paint (起動した所) | 626,848 (628,912) | 594,784 | -32,064 |

ブラウザ版 (32 ビット、2026-12-06 に作り直した bundle) で、段ごとに読んで測った (アプリの中で GC.start のあと `FmrbApp.ps`。A3 と同じ測り方):

| 段 | A3 (report) | A4b |
|---|---|---|
| 素のアプリ | 307,792 | 315,240 |
| 核 | +96,696 | +69,464 (gem のクラスの定義を含む) |
| sdfat | +14,584 | +10,208 |
| Widget の全部 (widget・w_base・群 8・list・text_view) | +148,472 | (gem) |
| キーを待つ所 (a512_keys) | - | +12,672 |
| sprite | +18,320 | +11,056 |
| dot (編集器を含む) | +27,560 | (gem) |
| quaternary | +8,528 | +5,560 |
| **互換層の全部** | **314,160** | **108,960 (-205,200)** |

ゲームの元のファイル (main の起動の行を除いて読んだ分、A4b のブラウザ版): Bomb +42,416、Solitair +106,496、Gallery +33,912、tour +88,568、Paint +43,128。

ブラウザ版で実際に動かして、起動の後 (キーを待ち始めた所) に GC して測った値 (互換層に測るための数行を足した写しを使った。commit していない):

| アプリ | 32 ビット | Retro の 500 KB に対して |
|---|---|---|
| Bomb | 429,560 | 84% |
| Gallery (PARTS) | 424,296 (モーダルを使うと +13 KB ほどの見込み) | 83% (86%) |
| Paint | 428,664 | 84% |
| tour (題の場面) | 489,008 (全場面で 520〜530 KB の見込み) | 96% (超える) |
| Solitair | 520,128 | 超える |

### 5.2 速さ

同じファームで、A3 の互換層と A4b の互換層を入れ替えて測った (scratch のアプリ `a512bench`、Gallery の render と tour の draw を元のファイルからそのまま読み、`Machine.uptime_us` で 1 画面の時間)。sim は描く命令を描画側が 1 秒に約 650 しか捌けず (A3 7 章)、送る側は列が詰まると待つので、**時間は列の詰まり具合で動く**。そこで fmruby-core のプロセスの CPU 時間 (`/proc/<pid>/stat` の utime+stime、10 ms 単位) も、同じ量を描く間で測った。

| 描く物 (20 回) | A3 時間 / CPU | A4b 時間 / CPU |
|---|---|---|
| Gallery 6 タブ (120 画面) | 299・273 ms / 0.17・0.18 s | 284・271 ms / 0.18・0.13 s |
| tour 11 場面 (220 画面) | 314・291 ms / 0.18・0.15 s | 269・265 ms / 0.18・0.18 s |
| Dot.edit を開いて 8 キー (20 回) | 486・489 ms / 0.34・0.33 s | 454・441 ms / 0.31・0.33 s |

1 画面ごと (N=10 の平均、µs): Gallery のタブ A3 1,595〜2,597 / A4b 2,413〜4,185、tour の場面 A3 332〜40,234 / A4b 293〜32,159 (SPRITE BOX 40,234 → 32,159、SPRITE 25,773 → 17,920)、Dot.edit を開く A3 8,118 / A4b 8,641、16 キー A3 31,592 / A4b 29,052。Gallery が遅く見えるのは、C が命令を早く出して列が先に詰まるためと見ている (CPU 時間は増えていない)。

- **結論: sim では差が出ない** (CPU 時間は誤差の内、絵に描く場面と編集器は少し速い)。VM の命令数は測っていない (valgrind を sim のプロセスに当てる手間に見合わないと判断)。実機の S3 は VM が遅い分、差が出る見込みだが測っていない。

### 5.3 ファームの大きさと内蔵 RAM

`rake regress:size` (基準 4452d6c5、基準は更新していない)。A4a の report の数字と並べた:

| 端末 | A4a | A4b | 差 |
|---|---|---|---|
| NARYAv3 (S3) のファーム | 6,948,704 | 6,989,280 | **+40,576** |
| NARYAv3 の区画の残り | - | 1,399,328 (17%) | |
| TAB5 (P4) のファーム | 7,076,528 | 7,121,088 | **+44,560** |
| TAB5 の区画の残り | - | 1,201,984 (14%) | |
| 内蔵 RAM | NARYAv3 DIRAM +0・IRAM +0、TAB5 DIRAM -8 | 同じ | **0** |
| PSRAM の静的領域 (size-components) | - | TAB5 +468 B、NARYAv3 +0 | 1 組の状態 |

`rake regress:run` (sim のアプリごとの VM プール) は基準から落ちる (system_desktop +816 B など 15〜19 件)。A4a のコミット (4f98a67a、gem なし) に戻して流しても同じ件が同じだけ落ちたので、A4b の差ではない。A4a と A4b の比較では、全アプリの used の差は fmrb_kernel (いつも揺れる) を除いて 88 B 以内。基準の更新は親に任せる。

### 5.4 回帰の道具

| 道具 | 結果 |
|---|---|
| `rake regress` | ホスト 43 件・描画の記録 308 件、全部通った |
| `rake regress:size` | 2 台とも ok (5.3) |
| `rake regress:run` | 落ちる。A4a の時点から (5.3) |
| family-mruby-apps の `rake` | selftest・validate (11 本)・registry・check_registry とも通った |
| ESP32 のビルド | NARYAv3・TAB5 (regress:size の中) が通った。焼いていない |
| ブラウザ版 | `rake wasm:web` で作り直し、gem 入りで Bomb・Solitair・Gallery・tour・Paint が起動した |

## 6. 決めてほしいこと: large_memory (指示書の 5)

**どのアプリも large_memory を外していない。** 外す条件「Retro の通常の 500 KB に入るなら」に対し、入りそうな Bomb・Gallery・Paint でも 32 ビットで 83〜86% を使う。このコードベースでは、プールが 7 割を超えると回収器が空回りして止まり、使い切ると例外なしで黙って死ぬ (system_desktop とサービスホストの前例)。しかも起動の時はファイルを Sandbox でコンパイルする山があり、山の高さはブラウザ版では測れなかった。外して実機で黙って死ぬより、数字を出して決めてもらう方がよいと判断した。

- (a) **Retro の実機で Bomb を動かし、10 秒ごとのダンプの used と peak を見てから決める** (推奨)。S3 の素のアプリがブラウザ版 (Modern 構成) の 315 KB より小さければ余裕が出る。
- (b) 見積もりどおり Bomb・Gallery・Paint の large_memory を外す (84〜86%)。
- (c) このまま全部 large_memory (Retro では AREA512 のアプリは大きいプールを 1 つ使う。gem が同時に 1 本なので、AREA512 どうしで取り合うことはもう無い)。

Solitair と tour は 500 KB を超えるので、(a)(b) でも残す。tour は互換層の全部を使う唯一のアプリ、Solitair は元のファイルが 106 KB ある。

## 7. 残件と案

- **sig の案**: AREA512 のクラス (Widget・WidgetList・WidgetTextView・Dot・Sprite・BandedSprite・QuaternarySprite・Display・SD など) を `sig/` に書くと、Family mruby のエディタで AREA512 のアプリを書くときに補完と型の検査が効く。ただし全アプリの型 db に入る (エディタの補完の一覧に AREA512 のクラスが出る)。案: (1) 書かない (今)、(2) AREA512 の `sig/picoruby/*.rbs` を写して `sig/area512/` に置き、AREA512 のアプリ (main.manifest のある場所) を開いたときだけ読む、(3) 全部に入れる。(2) はエディタ側の仕組みが要る。
- **画面に出す版の文**: 「Family mruby 3.3.0 or later」は次の版が 3.3.0 だと仮定した (GA は A4a で 3.3.0)。リリースで番号が変われば `Area512::FIRMWARE` を直す。A5 の「古いファームでの見え方」でも使える。
- **2 本目を起動の前に断る**: 今は 2 本目のアプリが起動してから窓で断る。`.app.toml` の `exclusive_group = "area512"` を AREA512 のアプリに付けると、カーネルが起動の前に断る (既にある仕組み)。利用者から見た動きが変わるので決めてほしい。
- Gallery のタブの描き時間 (5.2) の揺れの中身 (列の詰まり) は sim の作りの話で、追っていない。
- 字の対応 (10 → 美咲 8、24 → 16) は A3 のまま。efont 10 を使う・24 を 12 の 2 倍にするのは A4c (`a512_core.c` の resolve_faces の 1 か所)。
- 実機での確認 (焼いていない)。
- 層の C のエラーで `Area512::Quit` が無い VM (層を読まずに gem だけ使う) では RuntimeError になる。層の外から使う予定は無い。
- 後片付けの残り: ブラウザ版の IndexedDB の `/home/probe/` (測るための写しと結果、`fmrb_web.rb rm` で消せる) は残っている。sim の `flash/app/usr/area512_*` と `flash/home/area512/tour/` (edit.a5d に今回の線と当たりが入った) は gitignore の中に残してある。scratch のアプリ `a512bench` は消した (写しは scratchpad)。

## 8. 撤回した仮説

- 「C にすれば 1 画面の描き時間が縮む」: sim では縮まなかった (5.2)。sim の時間は命令の数で決まり、命令の数は Ruby 版と同じにしてあるため。
- 「regress:run の落ちは gem の 1 メソッドのせい」: A4a に戻しても同じだけ落ちた (5.3)。

## 9. 後片付け

- sim_down した。build-linux/ は既定 (Retro) でコミットの後に作り直した。graphics-audio は最後の sim_up で 320x240 に起こし直してある。
- web_down した。
- ESP32 の build/ は regress:size が退避して戻した (A4a の後の TAB5 のまま)。

## 10. 画面の写し

置き場は `<scratchpad>/a4b_shots/` (87 枚)、NAS の 手元の共有の置き場 にも写した。

- Retro の Gallery: `retro_gallery_parts`・`table`・`chart`・`list`・`text`・`text_scrolled`・`modal`・`modal_menu`・`input`・`input_result`・`number`・`number_result`・`confirm`・`confirm_result`・`dialog`・`menu`・`alert`・`after_alert`
- Retro の tour: `retro_tour_00_title` 〜 `retro_tour_21_end`、Dot.edit: `retro_dot_edit_open`・`hitbox`・`closed`・`reopened`
- Retro のそのほか: `retro_solitair_end`・`retro_paint_start`・`retro_paint_drawn`・`retro_runner_started_bomb`・`retro_second_app_refused` (2 本目)・`retro_old_firmware` (gem の無いファームの見え方)
- Modern: `modern_tour_00_title` 〜 `modern_tour_21_end`、`modern_tour_17_modals_menu`・`_result`、`modern_dot_edit`・`modern_tour_19_dot_saved`、`modern_gallery_chart`・`modern_bomb`・`modern_solitair`・`modern_paint`
- ブラウザ版: `web_memprobe_a4b` (段ごとの表)、`web_area512_*` (測った時の画面)
