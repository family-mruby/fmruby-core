# Flash の割り付け (機種ごと)

> 更新: 2026-12-10 | P4 の区画を factory +1 MB・storage −1 MB にした (2.1、doc/archive/launcher_curation L5b)。StickS3・AtomS3R の区画を変えた (2.3)。P4-Nano・Tab5・S3 の機種の Flash の区画と、ファーム・storage・フォントの使用量。Retro の像から外すアプリの案 (6 章)。
> 区画の表の正は `config/boards/<機種>/partitions.csv` と、P4 の 3 機種で共有する `config/boards/partitions_p4_common.csv`。経緯 (storage を減らしフォントを専用の区画へ) は doc/flash_layout/plan.md。

## 1. 前提 (2026-11-26 ユーザ決定)

- **漢字の辞書は SD カードに置く前提で考える**。storage (内蔵の Flash) の見積もりに辞書は数えない。
  辞書の既定の置き場は `/sd/dict` (`components/fmrb_kanji/fmrb_kanji.h` の `FMRB_KANJI_DEFAULT_DIR`)。
- 区画の大きさは焼き直しでしか変わらず、変えると storage (/home・/app/usr) が消える。変えるときは退避する
  (`rake flash:keep_home_serial` (READ_FLASH=1 も)・WiFi の keep_home・`ruby tools/fmrb_rd_fs.rb <IP> backup` のどれも /home と /app/usr を残す)。

## 2. 区画の表

| 機種 | Flash | 表のファイル | 区画 (開始・大きさ) |
|---|---|---|---|
| P4-Nano (NARYA v4)・Tab5・CoreP4X | 16 MB | `boards/partitions_p4_common.csv` | 下の 2.1 |
| NARYA v3 (S3) | 16 MB | `boards/naryav3/partitions.csv` | 下の 2.2 |
| StickS3・AtomS3R (S3) | 8 MB | `boards/atoms3r/partitions.csv` (StickS3 も同じ) | 下の 2.3 |

どの機種も先頭 0x0〜0x9000 はブートローダと区画の表 (ESP32-P4 のブートローダは 0x2000 から)。

### 2.1 P4-Nano・Tab5・CoreP4X (16 MB、すき間なし。2026-12-10 から)

| 区画 | 開始 | 大きさ | 中身 |
|---|---|---|---|
| nvs | 0x9000 | 24 KB | 設定 (WiFi の遠隔操作の ON/OFF・登録した PC のトークンほか) |
| phy_init | 0xF000 | 4 KB | 無線の較正 |
| factory (ファーム) | 0x10000 | 0x8F0000 (8.94 MB) | ファーム |
| storage (littlefs) | 0x900000 | 0x5B0000 (5.69 MB) | /app・/usr・/help・/etc・/home ほか |
| font_ja | 0xEB0000 | 0x150000 (1.31 MB) | 日本語のフォント (doc/flash_layout F4) |

2026-12-09 までは factory 0x7F0000 (7.94 MB)・storage 0x800000 から 0x6B0000 (6.69 MB)。Modern のデスクトップを Spinel に
したらファームが約 1 MB 増えて factory に入らなくなったので、ユーザ決定 (2026-12-10) で storage から factory へ 1 MB 移した
(合計は同じなので font_ja の位置は変わらない。doc/archive/launcher_curation/report/l5b.md)。storage は L1 の除外 (ストアへ移した
アプリ) で空いていた。**区画の表が変わるので、今ある P4 の端末は次の書き込みで一度 keep_home つきの全部の書き込みが要る**
(`rake flash:keep_home HOST=..`・MCP の flash の `keep_home: true`・シリアルなら `rake flash:keep_home_serial`。
app_sync は区画の表の食い違いで止まる)。

### 2.2 NARYA v3 (16 MB、すき間なし。2026-11-27 から)

| 区画 | 開始 | 大きさ | 中身 |
|---|---|---|---|
| nvs | 0x9000 | 24 KB | |
| phy_init | 0xF000 | 4 KB | |
| factory | 0x10000 | 8 MB | ファーム (日本語のフォントもファームの中) |
| storage | 0x810000 | 0x7F0000 (7.94 MB) | |

2026-11-26 までは factory 6 MB・storage 5 MB で、後ろの約 4.94 MB を使っていなかった。転送のアプリを本体に焼き込んで
ファームの空きが 1% (69 KB) になったので、ユーザ決定 (2026-11-27) で広げた。区画の表が変わるので、開発の端末は
keep_home つきの全部の書き込みが要る (app_sync は区画の表の食い違いで止まる)。

### 2.3 StickS3・AtomS3R (8 MB、すき間なし。2026-12-08 から)

| 区画 | 開始 | 大きさ | 中身 |
|---|---|---|---|
| nvs | 0x9000 | 24 KB | |
| phy_init | 0xF000 | 4 KB | |
| factory | 0x10000 | 0x630000 (6.19 MB) | ファーム |
| storage | 0x640000 | 0x1C0000 (1,792 KB) | |

2026-12-07 までは factory 0x580000 (5.5 MB)・storage 0x590000 から 2,496 KB。上流の picoruby・mruby への追従で
ファームが約 200 KB 増え、ファームの区画の空きが 3% (約 150 KB) になったので、ユーザ許可 (2026-12-08。この 2 機種は
デスクトップとして使わない) で storage から factory へ 704 KB 移した。ファームの区画の空きは約 13%、storage の像
(git の木だけ) は 398 ブロック (約 1.6 MB) で、/home に使えるのは約 200 KB (前は約 0.9 MB)。区画の表が変わるので、
この 2 機種は次の書き込みで全体の書き直しが要る (doc/picoruby_sync/report/y4d.md、doc/headless_s3/plan.md の移し方)。

## 3. 使っている量 (2026-11-26、develop。リモートシェルまで、UART の前)

### 3.1 ファーム (factory の区画)

`rake regress:size ALL=1` の記録 (`tmp/regress/size/<board>.json` の `app_bin` / `app_partition`)。

| 機種 | ファーム | 区画 | 空き |
|---|---|---|---|
| P4-Nano | 6,960,672 B | 8,323,072 B | 1,362,400 B (16%) |
| Tab5 | 6,988,880 B | 8,323,072 B | 1,334,192 B (16%) |
| NARYA v3 | 6,222,752 B | 8,388,608 B | 2,165,856 B (25%。転送のアプリを焼き込み、区画を広げた後) |
| StickS3 | 5,246,128 B | 5,767,168 B | 521,040 B (9%) |
| AtomS3R | 5,231,360 B | 5,767,168 B | 535,808 B (9%) |

### 3.2 storage (クリーンインストールの直後、辞書なし)

P4-Nano は、ビルドが作った像 (`build/storage.bin`) の使っているブロックを数えた実測。ほかは、storage に入るファイル
(`config/storage_exclude_*.txt` を除いた `flash/` と、生成した `/help`・`/cache`) から、littlefs のブロック (4 KB、
512 B 以下は目録の中) とフォルダの目録 (1 つ 2 ブロック) を数え、P4-Nano の実測で 1.10 倍に合わせた見積もり。

| 機種 | 区画 | 使う量 | 空き | ファイル数 |
|---|---|---|---|---|
| P4-Nano | 6,848 KB | 5,172 KB (実測) | 約 1.6 MB | 748 |
| Tab5 | 6,848 KB | 約 5,170 KB (見積もり) | 約 1.6 MB | 739 |
| NARYA v3 | 8,128 KB (2026-11-27 から) | 約 4,650 KB (見積もり、ヘルプのまとめの前) | 約 3.5 MB | 703 |
| StickS3・AtomS3R | 2,496 KB | 約 2,030 KB (見積もり) | 約 0.45 MB | 245 |

- 大きい物 (P4-Nano): F1 の長文ヘルプ `/help` (268 ファイル、中身 836 KB、ブロックで約 1.5 MB。2026-11-27 から言語ごとに
  1 つの本文と索引の 5 ファイル、中身 844 KB、見積もりで約 0.95 MB。doc/release_3_1/report/r2.md)、同梱のアプリ `/app`、
  本体の部品 `/usr/share` (転送のアプリ約 0.2 MB を含む)。小さいファイルが多いほど、4 KB のブロックとフォルダの目録の
  分だけ中身より大きくなる。StickS3・AtomS3R はヘルプ・ゲーム・デモを入れない (`boards/atoms3r/storage_exclude.txt`)。
- 実機は、ここに利用者のファイル (/home) と、古い像から残った本体のファイル・実行時のキャッシュが足される。
  app_sync は最後に、像に無い本体の領域のファイルを数と大きさで出し、`PRUNE=1` のときだけ消す (2026-11-26)。
  2026-11-26 の P4-Nano は、辞書 (/home に 1 MB) を含めて空き 8 KB だった。

### 3.3 日本語のフォント (P4 の font_ja の区画)

像 (`build/font_ja.bin`) は 1,083,882 B、区画は 1,376,256 B (空き約 0.28 MB)。

## 4. 決まっている直し (doc/release_3_1)

- F1 のヘルプを 1 つのファイルにまとめる: storage が約 0.7 MB 空く (P4・NARYA v3。小さい端末はヘルプを入れていない)。
- 転送のアプリを本体に焼き込む: storage が約 0.2 MB 空き、ファームが増える。NARYA v3 のファームの空き (4%) で足りるかを測る。
- app_sync が、像に無い本体のファイルを一覧に出し、`PRUNE=1` のときだけ消す。

## 5. 知っておくこと

- NARYA v3 の Flash の後ろの空き (約 4.94 MB) は、2026-11-27 にファームと storage に割り当てた。どの機種も、もう
  割り当てていない場所は無い。
- storage の見積もりは、像を作らずに数えた物。区画を変える判断の前には、その機種の像を作って実測する
  (`build/storage.bin` の、全部が 0xFF でないブロックを数える)。

## 6. Retro (NARYA v3) の storage から外すアプリ (2026-12-02 決定)

決定 (ユーザ、2026-12-02): `app/modern`・`app/debug`・Body Sound と IMU Graph・計測用 (pybench・gpio_viewer) を
外した (`config/boards/naryav3/storage_exclude.txt`)。SDK の tour は 4 言語とも残す。i2c_kbd と led_matrix は
NARYA v3 につなぐ口があるので残す。pub/sub の見本と hello は残す。下の表は決める前の案のまま残す。

背景: 全部を焼いた直後の NARYA v3 で、デスクトップがランチャーの一覧を作るところ (/app の走査) で
NoMemoryError になり、起動しなくなった (VM プール 800 KB)。一覧の作り方は直した (launcher.rb の
`settle_scanned_apps` と、索引の読み書きを少しずつにしたこと)。これとは別に、Retro で動かない・意味の無い
アプリを Retro の像から外すと、走査も一覧も軽くなる。下は**案**で、決めるのはユーザ。外す先は
`config/boards/naryav3/storage_exclude.txt` (ファイルは git と sim に残り、要るときは WiFi で送れる)。

| アプリ (flash/ からのパス) | 理由 | 案 |
|---|---|---|
| `app/modern/` (imu・mic_spectrum・video_play) | マイク・6 軸センサ・P4 の動画の経路が要る。NARYA v3 は launcher_exclude で一覧から隠しているだけで、像には入っている | 外す |
| `app/debug/` | 開発用。一覧から隠している (launcher_exclude)。試験のアプリ (`app/test`、common で外し済み) と同じく、要るときに WiFi で送る形にできる | 外す |
| `app/c/`・`app/rust/`・`app/tinygo/`・`app/zig/` (tour と hello) | 同じ SDK のツアーが 4 言語。WAMR は S3 にも入っていて動くので、意味が無いわけではない。1 言語 (C など) だけ残す案と、全部残す案 | 3 言語を外す (要判断) |
| `app/demo/body_sound`・`app/demo/imu_graph` | 歩数センサの端末 2 台 (Asterism) が要る演示。画面の大きさは選ばない (`fullscreen_any_size`) | 外す (要判断: Asterism があれば動く) |
| `app/demo/i2c_kbd` | I2C のキーボード (0x5F) を基板の I2C につなぐ前提 | NARYA v3 に I2C の口が無ければ外す (要確認) |
| `app/demo/led_matrix` | WS2812B (RMT) を基板につなぐ前提。つながっていなければ画面の見本だけ | NARYA v3 の空きピン次第 (要確認) |
| `app/python/pybench`・`app/demo/pub_demo`・`app/demo/sub_demo`・`app/tool/gpio_viewer`・各言語の hello | 一覧に出ない (`launcher_visible = false`)。計測・試験・別のアプリから起こす物 | 計測・試験用 (pybench・gpio_viewer) は外す案。pub/sub と hello は他から使うなら残す |

外し済み (変えない): mahjong・walk_scroller・大きい壁紙・ai_helper・chat・display のヘルプ (naryav3)、
`app/test`・試験の音 (common)。

決定 (ユーザ、2026-12-08): StickS3・AtomS3R は区画を factory 0x630000・storage 1,792 KB に見直した
(doc/picoruby_sync/report/y4d.md) のに合わせ、Window を開くアプリとそれだけが使う物を像から外した
(`boards/atoms3r/storage_exclude.txt`・`boards/sticks3/`): `app/tool` の画面のツール (gpio_viewer・image_viewer・nsf_player・
picorabbit・receiving・serial_terminal・smf_player・sprite_editor)、`app/rust`・`zig`・`c`・`basic`・`python`・`lua`・
`mruby` (2026-12-13 に足した tour)・`modern`、`usr/share/basic`・`imu`・`sprites`・`picorabbit`。この 2 機種はデスクトップが無く startup_app だけを動かす
ので、Window を開くアプリはもともと開けない。起動アプリの `app/tool/welcome.app.rb` は残す。/home の空きは約 200 KB から
約 680 KB に戻った (git の木と生成物で 448 ブロック中 277、y4d と同じ数え方)。

決定 (ユーザ、2026-12-21、doc/headless_s3/report/ms1.md): Mini (StickS3・AtomS3R・StopWatch) は除外の一覧をやめ、
**許可の一覧**にした (`config/storage_include_common.txt` と `config/boards/<機種>/storage_include.txt`)。載るのは
ファームが開くシステムのファイル (受け取りの設定、Asterism のアイコンと ROS 2 の型、転送とシェルの部品)、生成した /etc、
startup_app だけ。flash/ に後から足したファイルや、git の外のファイル (sim の /home・/app/usr、flash_local/) は載らない。
StopWatch のタイマーは flash/ から `config/boards/stopwatch/storage/` (その端末の像にだけ入るファイル) へ移した。
StickS3・AtomS3R の空きは 448 ブロック中 266 (約 1,064 KB)。以下の 2 段落はそれより前の記録。

決定 (ユーザ、2026-12-22、doc/headless_s3/report/ms3.md): どの端末の像も、flash/ からは git が追う物と rake setup の生成物
(`help`・`usr/share/asterism/msgs`・`transfer`) だけを取る (`build/fmrb_storage_files.txt`、`cmake/storage_copy_list.cmake`)。
checkout の git の外の物 (sim の /home・/app/usr・cache・data) は載らない。clean な checkout の像の中身は変わらない。

StickS3・AtomS3R (画面なし、1 つのアプリだけ) は game・demo・debug・tinygo を外し済み
(`boards/atoms3r/storage_exclude.txt`・`boards/sticks3/`)。残っている物で意味の無いもの (案): `app/modern/` の残り
(imu・mic_spectrum・video_play。StickS3 の IMU は画面のアプリでなく本体の機能で使う)、`app/basic/`・
`app/lua/`・`app/python/`・`app/c/`・`app/rust/`・`app/zig/` の Window を開く見本、`app/tool/` の画面のツール
(image_viewer・sprite_editor・picorabbit・nsf_player・smf_player・serial_terminal・welcome)。
画面なしの端末で何を残すかは、その端末で起こすアプリの決め方 (doc/headless_s3) と合わせて決める。
