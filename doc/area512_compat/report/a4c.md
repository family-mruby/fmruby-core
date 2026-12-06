# A4c 報告: 残りの互換と、コピーするだけで動く置き場

> 状態: 完了 | 更新: 2026-12-07 | AREA512 のフォルダを `/home/area512/` か `/sd/area512/` (3 段目まで) に写せば、AREA512 ランチャーの一覧に出て、ランチャーに出ない受け手のアプリ (`area512_host.app.rb`) で動く。File Manager で main.manifest を開いても動く。字は 10 → `:ja` 10、14 → 12、24 → 12 の 2 倍。Area512.run_next・File/Dir の読み替え・IO のクラスメソッド・Sandbox の差・get_hwclock を足し、道具のアプリ 5 本 (Writer・Calc・Scheduler・Slide・Theme) を元のソースのまま App Store のエントリにした。AREA512 のアプリは `exclusive_group = "area512"` で 2 本目を起動の前に断る。指示書は instruction_a4c.md

## 1. コミット

push・マージはしていない。

| リポジトリ (ブランチ) | コミット | 中身 |
|---|---|---|
| fmruby-core (`feature/area512-a4a`) | `88daa6e5` feat(area512): efont 10 in :ja 10, 14 in 12, 24 in 12 at text size 2 | gem の字の対応 (a512_core.c だけ) |
| family-mruby-apps (`area512-compat`) | `e25e2f2` feat(area512): launcher runs copied AREA512 folders, and the rest of the API | ランチャー・受け手のアプリ・関連付け・exclusive_group・残りの API |
| 同 | `3e1454c` feat(area512): add Writer, Calc, Scheduler, Slide and Theme, run unchanged | 道具 5 本 |
| 同 | `7c2d0b5` feat(area512): tour scenes for File, Dir, IO, Sandbox and run_next | tour の 4 場面と registry |
| 同 | `c3c6296` docs(area512): the launcher's store picture with its new name and list | ランチャーの store の絵 |
| fmruby-graphics-audio | なし | |

この report と doc/area512_compat/ は追跡していない置き場なのでコミットしていない。前からある関係ない変更 (doc/README.md・doc/mobile_dev/・submodule の印、graphics-audio の display_conf_linux.txt・flash/home/) には触れていない。

## 2. コピーするだけで動く置き場

### 2.1 一覧と起動

| 置き場 | 一覧の名前 | 起動のしかた |
|---|---|---|
| `/app/usr/<id>/` (store から入れた物。main.manifest と `<id>.app.rb` がある) | `.app.toml` の app_screen_name (例 "Bomb (AREA512)") | 今どおりその `.app.rb` を request_run (エントリは変えていない) |
| `/home/area512/` の下 3 段目まで | フォルダ名 + "(home)" (例 "bomb (home)") | 受け手のアプリを spawn し、open_path でフォルダを渡す |
| `/sd/area512/` の下 3 段目まで | フォルダ名 + "(SD)" | 同上 |

- main.manifest のあるフォルダはその中を見ない。"." で始まる名前は飛ばす。
- SD が無い・抜かれた: `Dir.exist?`・`Dir.children`・`File.directory?` の例外を拾って「空」とする。sim には `/sd` が無く、その状態で一覧が出ることを確かめた (SD に置いた物を出すのは実機でしか見られない)。
- 一覧の読み直し: 2 秒ごとに 3 か所の 1 段目の名前を比べ、変われば全部読み直す。深い所の変化は `r` で読み直す。一覧はスクロールする (窓を 230x200 にした)。
- **受け手のアプリ** `apps/area512_runner/area512_host.app.rb` (+ `.app.toml`、`launcher_visible = false`、`large_memory = 1`、`exclusive_group = "area512"`)。`on_control` の `file_selected` でパスを受け、3 秒来なければ「No AREA512 app was given. Start one from AREA512 Launcher.」を窓に出す (`retro_host_no_folder.png`)。渡されるのはフォルダ・main.manifest・.rb (.mrb) のどれでもよい。
- `.mrb` が並んでいても動く: main.manifest の `.mrb` を `.rb` と読み替える (A1 から)。`tmp/area512/storage/home/game/bomb`・`solitair`・`tool/gallery` を sim の `/home/area512/home/game/`・`home/tool/` に、bomb をもう 1 つ `/home/area512/bomb2/` に、そのまま写して、Retro と Modern で起動した (`retro_host_bomb_home.png`・`modern_host_solitair_home.png`)。

### 2.2 File Manager から (関連付け)

比べた案:

| 案 | 中身 | 利用者から見た動き |
|---|---|---|
| (a) ユーザが自分で `/home/associations.toml` に書く | README に書くだけ | 書くまで main.manifest はエディタで開く。手間 |
| **(b) AREA512 ランチャーが初回に足す (採った)** | ランチャーの on_create で、ユーザの表に `manifest` の行が無ければ `manifest = "/app/usr/area512_runner/area512_host.app.rb"` を末尾に足す | ランチャーを 1 回開けば、以後は main.manifest をダブルクリックで起動。ユーザが自分で `manifest` を書いていれば触らない。ほかの拡張子は変わらない |
| (c) 本体の `/etc/associations.toml` に足す、または store が入れるときに足す | 本体 (config/associations.toml か appstore.app.rb) の変更 | 範囲外 (本体を変えない) |

(b) を採った。利用者の決めた行を上書きしないので、ほかの開き方は変わらない。ただし **File Manager (デスクトップ) は表をデスクトップの VM で 1 回だけ読む** (FmrbAssoc)。ランチャーが行を足す前に File Manager が一度でもファイルを開いていれば、その行が効くのは再起動の後になる。sim では、行を足した後に初めて File Manager を開いたので、その場で `/home/area512/bomb2/main.manifest` のダブルクリックが受け手のアプリで Bomb を起動した (`retro_filemanager_manifest_bomb.png`、ログ `Spawn open_path ... main.manifest`)。

- 気づいた別件 (本体、既存): File Manager で `main.mrb` (バイナリ) を開くと、エディタが `undefined method '<' for nil` で落ちて閉じる。A4c の変更とは関係ない。

### 2.3 2 本目を断る (2026-12-06 ユーザ決定で範囲に追加)

`exclusive_group = "area512"` を、ゲーム 2 本・道具 7 本・tour・受け手のアプリの `.app.toml` に足した (ランチャーには付けない)。AREA512 のアプリが動いている間に別のを開くと、カーネルが INIT のまま断り (窓は開かない)、デスクトップが赤い窓で「Error: Calc (AREA512) / AREA512 is already running. Only one "area512" app can run at a time.」を出す (`retro_exclusive_refused.png`・`modern_exclusive_refused.png`、Enter かクリックで閉じる)。走っている側の名前は受け手のアプリでは "AREA512" と出る。gem の窓の中で断る仕組み (`.app.toml` の無い経路の受け) は残してある。

## 3. 字

| efont | A4b まで | A4c |
|---|---|---|
| 10 | 美咲 8 | `:ja` 10 (efontJA_10) |
| 12 | 12 | 12 |
| 14 | 12 | 12 |
| 16 | 16 | 16 |
| 24 | 16 | 12 を `set_text_size(2)` |

- C の gem (`a512_core.c`) の `resolve_faces` に大きさごとの倍率を持たせ、24 は draw_text の前後で text size を 2 → 1 にする。窓は `FmrbGfx#set_text_size` を呼ぶ (枠を描くときに保存・復元されるので)、スプライトの絵には drawer に直接。幅の表は 24 で半角 12・全角 24。
- Ruby の層は字を決めていない (gem の `Area512.font_key` を使う) ので、注釈だけ直した。
- 画面: Paint (BandedSprite 10) の字が美咲 8 から efont 10 になった (`retro_paint_font10.png`、A4b は `a4b_shots/retro_paint_start.png`)。24 は tour の題 "AREA512 TOUR" と run_next の "RUN NEXT" (`retro_run_next_ran.png`) で 2 倍の字になっている。

## 4. 残りの API の扱い

| API | 扱い | 置き場 |
|---|---|---|
| `Area512.run_next(path)` | 今のアプリが返ったら、同じ窓・同じ VM でそのフォルダか .rb を読む (AREA512 も同じ VM)。`""` で取り消し。パスは AREA512 の物として読み替える | area512.rb |
| `Display.brightness=` | 受けて捨てる (明るさは本体の設定) | area512.rb |
| `Display.console` | 何もしない (nil)。文字の console が無い | area512.rb |
| `Display.full_screen` | 何もしない (nil)。アプリはいつも窓の中 (AREA512 でも「窓が無ければ何もしない」) | area512.rb |
| `IO.open(fd, mode)` | 本体の物 (そのまま動く) | - |
| `IO.get_cursor_position` | `[0, 0]` (端末が無い。picoruby の io-console が dumb の端末で返す値) | a512_io.rb |
| `IO.wait_terminal(timeout:)` | すぐ `"dumb"` | a512_io.rb |
| `IO.clear_screen` | 240x135 をテーマの背景色で塗る | a512_io.rb |
| File (`new`・`open`・`exist?`・`file?`・`directory?`・`unlink`・`delete`・`rename`・`size`) | 絶対パスを `/home/area512` の下へ (`/data/x` → `/home/area512/data/x`)。既に `/home/area512` の下・`/app/`・`/sd/` の下・相対はそのまま。読み書きの中身は本体の物 | a512_fs.rb |
| Dir (`new`・`open`・`exist?`・`mkdir`・`rmdir`・`delete`・`children`、`#read`・`#close`) | 同上。`Dir#read` は本体の物で "." と ".." も返す (AREA512 の道具は拡張子で絞るので困らない) | a512_fs.rb |
| `/data` | a512_fs.rb を読んだとき `/home/area512/data` が無ければ作る。AREA512 の道具は `Dir.mkdir("/data/writer")` と 1 段だけ作るので、無いと Writer が "Storage setup failed" になった | a512_fs.rb |
| Sandbox: `error=`・`load_manifest`・`cleanup`・`area512_prepare_task_for_run`・`area512_release_kept_code`・`area512_release_mrc_irep`・`area512_exception_message` | Ruby で足した。コンパイル済みのコードを残さないので release は何もしない。`load_manifest` は `.mrb` を `.rb` と読む。`error=` は覚えて `area512_exception_message` が使う (本体の `error` は task の物のまま) | a512_sandbox.rb |
| Sandbox: `compile_from_memory`・`exec_mrb`・`exec_mrb_from_memory` | 本体の物があるがアドレス・mrb の版に頼るので tour では使っていない。AREA512 の `.mrb` (RITE0400) が本体の版と違えば `load_file`・`exec_mrb` は読めない | - |
| `Sandbox#free_parser` | 本体の sim (POSIX) では NotImplementedError。層の中 (cleanup・release_mrc_irep) では拾う | a512_sandbox.rb |
| `Machine.get_hwclock` | `Machine.posix?` のときだけ包み、NotImplementedError なら `[Time.now.to_i, 0]` | area512.rb |

- a512_fs・a512_io・a512_sandbox は使うアプリのときだけ読む (A4b と同じ形)。a512_fs はアプリのファイルに `File.` か `Dir.` があれば読む。a512_io と a512_sandbox は IO・Sandbox の `method_missing` で初回に読む。層自身のファイル読み (`Area512.read`・`exist?`・`directory?`) は読み替える前の本体の物 (`_fm_*`) を使う。
- **見立てと違った点 (直した)**: AREA512 のアプリの多くは `def read_key` を最上位に書く。これは Object のメソッドなので Widget にもあり、`Widget.read_key` が A4b の stub (`method_missing`) に届かず、アプリの read_key (生の getch) が走った。Writer の開く一覧で Enter が "\r" のまま返り、Esc で 3 バイト待って止まった。アプリのファイルに `def read_key`・`def input`・`def confirm`・`def dialog`・`def menu`・`def alert`・`def edit` のどれかがあれば、その時点で a512_keys.rb を読むようにした (Slide・Gallery・Paint・Writer・Theme が当たる)。

## 5. 道具のアプリ 5 本

元の `.rb` (cmp で AREA512 の木と同じ)・main.manifest・README・LICENSE と数行の `.app.rb` で、A1〜A3 のエントリと同じ形にした。`large_memory = 1`・`exclusive_group = "area512"`。store の絵は sim の窓を切り抜いた。

| アプリ | sim で見た操作 | 写し |
|---|---|---|
| Writer | 2 行書いて Ctrl+S、名前 memo → `/home/area512/data/writer/memo.txt` に保存。閉じて開き直し Ctrl+O → 一覧 → Enter で同じ文 | `retro_writer_saved.png`・`retro_writer_reopened.png` |
| Calc | A2 に 30、A3 に `=A1*A2+1` → 36901 (A1 は数で始まる文字列 1230…) | `retro_calc.png` |
| Scheduler | 日を開き a で 10:30 "AREA512 demo" を足し s → `/home/area512/data/scheduler.txt` | `retro_scheduler_added.png` |
| Slide | `/home/area512/data/slide/talk/1.md`・`2.md` を置き、一覧 → Enter → l で 2 枚目 (見出し・箇条・コード) | `retro_slide_1.png`・`retro_slide_2.png` |
| Theme | background 0x001838・text 0x60C0FF にして s → `/home/area512/etc/theme`。後から開いた Gallery・Solitair・Bomb が青い色になった (AREA512 と同じく、開いているアプリには効かず次に開く物から) | `retro_theme_saved.png`・`retro_gallery_new_theme.png`・`retro_solitair.png` |

- Scheduler の `main.rb` は 0 バイト (元から。actions.rb の末尾で起動する)。そのまま動く。
- Theme の背景の絵 (`/share/backgrounds/*.rgb565`) と CRT は移していない (CRT は移さない決定、背景の絵はランチャー・デスクトップの物で、置き場が無ければ一覧が空になるだけ)。
- Modern でも 5 本と Bomb・Gallery・Paint を起動して画面を見た (`modern_apps_sheet.png`、各 `modern_<名前>.png`)。

## 6. デモ (tour)

END の前に 4 場面を足した (26 場面、新しいファイル `scenes_more.rb`)。

| 場面 | 使う API |
|---|---|
| FILE + DIR | File.new・open (ブロック)・exist?・file?・directory?・unlink・rename・#read・#close、Dir.new・open (ブロック)・#read・exist?・mkdir・rmdir (`/tour/files/`) |
| IO + DISPLAY | IO.get_cursor_position・wait_terminal・open・clear_screen (c)、Machine.get_hwclock、Display.brightness=・console・full_screen (s) |
| SANDBOX | Sandbox.new・compile・execute・wait・result・error=・area512_exception_message・load_manifest・load_file・area512_prepare_task_for_run・area512_release_kept_code・area512_release_mrc_irep・cleanup・suspend・resume・stop・state・free_parser・terminate |
| RUN NEXT | Area512.run_next (r で `/tour/next.rb` を書いて頼む、c で取り消し)。q で tour を閉じると、同じ窓で "RUN NEXT" の画面が出て、キーで閉じる |

- 上の API を `grep -F` で数え、どれも 1 回以上あることを確かめた。
- Retro と Modern で全 26 場面を撮った (`retro_tour_00`〜`25`・`retro_tour_sheet.png`、`modern_tour_00`〜`25`・`modern_tour_sheet.png`)。A4b からの 22 場面に崩れは無い (24 の題が 2 倍の 12 になったのは 3 章のとおり)。
- 途中で 1 つ直した: sim では `free_parser` が NotImplementedError (StandardError でない) で、場面の rescue を抜けて tour が止まった。層の側で拾い、tour 側も `rescue NotImplementedError` にした。

## 7. VM プール

sim は A4b と同じ (デバッグサーバの `gc` のあと `ps` の mem_used、起動して約 5 秒、キーを待っている所)。ブラウザ版 (32 ビット) は A4b と同じく測るための数行を足した写し (コミットしていない) を入れ、キーを待ち始めて約 2 秒の所で GC.start のあと `FmrbApp.ps`。

| アプリ | sim Retro (64) A4b | sim Retro (64) A4c | sim Modern (64) A4c | ブラウザ (32) A4b | ブラウザ (32) A4c | Retro の 500 KB に対して (32) |
|---|---|---|---|---|---|---|
| AREA512 ランチャー | 477,304 | 491,760 | 491,792 | - | 326,448 | 65% |
| Bomb | 596,040 | 608,072 | 608,072 | 429,560 | 441,936 | 88% |
| Solitair | 672,312 | 684,592 | - | 520,128 | 532,688 | 超える |
| Gallery (PARTS) | 591,368 | 603,952 | 604,320 | 424,296 | 437,264 | 87% |
| Paint | 594,784 | 620,920 | 621,280 | 428,664 | 453,720 | 91% |
| tour (題の場面) | 660,792 | 708,120 | 708,632 | 489,008 | 554,944 | 超える |
| tour (全場面の後) | 665,168 | - | 741,784 | - | - | - |
| Writer | - | 676,232 | 676,592 | - | 524,304 | 超える |
| Calc | - | 681,392 | 681,792 | - | 528,912 | 超える |
| Scheduler | - | 643,128 | 643,488 | - | 493,792 | 99% |
| Slide | - | 644,056 | 644,056 | - | 494,888 | 99% |
| Theme | - | 656,640 | 656,640 | - | 506,440 | 超える |

- 全アプリで約 +12 KB (64 ビット・32 ビットとも) は、層の核に足した物 (パスの読み替え・run_next・起動の組み直し・IO と Sandbox の stub・get_hwclock)。Paint の +26 KB はこれに加えて a512_keys.rb を最初に読むため (`def read_key` を持つ、4 章)。tour は新しい場面のファイルと a512_fs.rb の分。
- ランチャーは 32 ビットで 326 KB なので、`large_memory` を外して通常のプールに入る (指示どおり外した)。
- 道具の 5 本は Retro の 500 KB に入らないか、99% で余裕が無い。ゲームと同じく `large_memory = 1` で出した (ゲームの large_memory を外すかは未決定のまま、変えていない)。受け手のアプリ (コピーした物を動かす) も `large_memory = 1`。

## 8. 確かめたこと

| 道具・確認 | 結果 |
|---|---|
| `rake regress` (fmruby-core) | ホスト 43 件・描画の記録 308 件、全部通った |
| `rake regress:size` | 2 台とも ok (9 章)。ESP32 (NARYAv3・TAB5) のビルドも通った。焼いていない |
| family-mruby-apps の `rake` | selftest 32・validate 16 本・registry・check_registry とも通った |
| sim Retro | 3 か所の一覧、`/home/area512` から起動 (Bomb・Solitair)、File Manager から起動、2 本目を断る、受け手のアプリに何も渡さない、道具 5 本、tour 全場面と run_next、Bomb・Solitair・Gallery・Paint |
| sim Modern | ランチャー、`/home/area512` の Solitair、道具 5 本と Bomb・Gallery・Paint、tour 全場面、2 本目を断る |
| ブラウザ版 | 32 ビットの VM プール (7 章)。全アプリが起動した |

確かめていないこと: SD (`/sd/area512`) に置いた物 (sim に `/sd` が無い。無いときに止まらないことは見た)、SD を抜いたとき、実機 (焼いていない)。

## 9. ファームの大きさ

`rake regress:size` (基準 4452d6c5、基準は更新していない) を gem の変更のコミットの後に流した。

| 端末 | A4b | A4c | 差 |
|---|---|---|---|
| NARYAv3 (S3) のファーム | 6,989,280 | 6,989,472 | +192 |
| TAB5 (P4) のファーム | 7,121,088 | 7,121,344 | +256 |
| 内蔵 RAM | NARYAv3 DIRAM +0・IRAM +0、TAB5 DIRAM -8 | 同じ | 0 |
| PSRAM の静的領域 | TAB5 +468 | TAB5 +472 | +4 (大きさごとの倍率 5 B) |

## 10. 決めてほしいこと・残件

- **関連付けが効くまで**: File Manager は表をデスクトップの起動時か最初の解決のときに 1 回読むので、ランチャーが行を足す前に File Manager で何か開いていると、main.manifest の起動は再起動の後になる。直すなら本体の FmrbAssoc に「表の変更を読み直す」口が要る (本体の変更、A5 で store の依存と一緒に考える案)。
- **道具・受け手のアプリの large_memory**: ゲームと同じ扱いにした。ゲームの large_memory の判断 (A4b 6 章、未決定) と一緒に決める。
- **受け手のアプリで動くときの窓の題**: "AREA512" 固定 (アプリから窓の題を変える API が無い)。2 本目を断る窓でも "AREA512 is already running" と出る。
- 層の核が全アプリで約 12 KB 増えた (7 章)。読み替えの関数などを別ファイルに移せば減らせるが、run_next と起動の組み直しは核に要る。
- AREA512 の `.mrb` を直接読むこと (RITE の版が合えば `exec_mrb` で動く見込み) はしていない。`.rb` が無いフォルダは動かない。
- 本体の既存の不具合: File Manager でバイナリ (`.mrb`) を開くとエディタが落ちる (2.2)。
- 後片付けの残り: sim の `fmruby-core/flash/home/area512/` に写した AREA512 のフォルダ (home/game/bomb・solitair、home/tool/gallery、bomb2) と、道具が書いたデータ (data/writer/memo.txt・data/calc・data/scheduler.txt・data/slide/talk・tour の files・sb・next.rb) は gitignore の中に残した (試すのに使える)。Theme で替えた `/home/area512/etc/theme` と、ランチャーが書いた `flash/home/associations.toml` は消した。ブラウザ版の IndexedDB では測るための結果と、ランチャーが書いた associations.toml を消した (`/home/area512/` の下の物は A4b からのものと一緒に残っている)。

## 11. 後片付け

- sim_down した。build-linux は既定 (Retro) で作り直し、sim_up で 320x240 に戻ることを見てから sim_down した。web_down した。
- 試しのアプリ `flash/app/usr/a4c_probe.app.rb` は消した。sim の `flash/app/usr/area512_*` (11 本) は残してある (gitignore の中)。
- 画面の写し: `<scratchpad>/a4c_shots/`、NAS の 手元の共有の置き場 にも写した。
