# Mini: デスクトップなしの単一アプリ構成 (ESP32-S3、AtomS3R・StickS3・StopWatch)

> 呼び方 (2026-12-21 ユーザと決めた): この群は **Mini** と呼ぶ (コードの `FMRB_HW_FAMILY_MINI` と同じ)。Retro・Modern と並ぶ
> 3 つ目の群で、画面はあってよい。デスクトップ・Window・ランチャーを起こさず、`boot_mode = "app"` の 1 本のアプリだけを動かす。
> 「ヘッドレス」は画面がまったく無い機械に取っておく。以下の本文の「ヘッドレス」は、書いた当時の呼び方で Mini のこと。
> ディレクトリ名 (doc/headless_s3) は参照が多いので変えない。

> 状態: 進行中 (H3・M3s・S1 まで完了) | 更新: 2026-11-25 | 画面と操作卓を持たない市販の小型機 (最初は M5Stack AtomS3R) を、単一のアプリだけを動かす Family mruby として Asterism の網に参加させる。開発は WiFi 越し (遠隔のファイル転送・起動) と Asterism の system オブジェクト

## 目的

- 画面の無い・小さい市販品を、Asterism の網 (doc/ruby_asterism/) の機体として使えるようにする。Asterism は機体の数が
  増えるほど価値が出るので、安くて小さい機体が入れることに意味がある。
- Family mruby の「アプリを Ruby で書いて、再 flash なしで送って動かす」開発の仕方を、画面の無い機体でも使えるようにする。

## 位置づけ

- doc/ruby_asterism/node_variants.md 3 章の「ヘッドレス Family mruby」は P4 (M5Stamp-P4 + C6、doc/stamp_p4/) を想定した
  「頭脳つき子機」(多重 VM・サービスホスト・遠隔画面のエディタ)。本件はそれより一段軽い **S3 の単一アプリ機**。
  3 層 (親機 / 頭脳つき子機 / 末端子機) の中では、頭脳つき子機と末端子機の間に入る。
- Family mruby の作り (描画をリンクの先に出す、IDF の継ぎ目 (archive/idf_seam)、wasm の stub) を使い、新しい移植ではなく
  「描画の相手のいない S3 の構成」として作る。
- Asterism の Z4 (S3 で zenoh) は、Retro より先にこの機体で行う (2026-10-07 ユーザ決定。Retro は優先度を下げる)。

## 対象: M5Stack AtomS3R (公式の仕様、2026-10-07 時点)

| 項目 | 内容 |
|---|---|
| SoC | ESP32-S3-PICO-1-N8R8 (Xtensa LX7 2 コア 240 MHz) |
| flash / PSRAM | 8 MB / 8 MB (Octal) |
| 画面 | 0.85 型 IPS 128x128 (ST7735)。**画面はある** (小さい) |
| 入力 | ボタン 1 個 |
| センサ | BMI270 (6 軸) + BMM150 (地磁気、BMI270 の補助 I/F の先)。システムの I2C |
| その他 | RGB LED (LP5562)、赤外線の送信、HY2.0-4P (Grove)、底面に GPIO 6 本 |
| USB | Type-C、チップ内蔵の USB-Serial-JTAG |
| 大きさ | 24.0 x 24.0 x 12.9 mm、6.8 g |

- 実機で読んだ値 (2026-10-11、esptool): ESP32-S3-PICO-1 (rev v0.2)、内蔵 flash 8 MB (GD、quad、3.3 V)、内蔵 PSRAM 8 MB (AP、3.3 V)、
  USB-Serial/JTAG。USB の VID:PID は Tab5 と同じ `303a:1001` なので、ポートは明示して取り違えない。
- ピンの割り当ては公式の資料で確かめてから `fmrb_pin_assign.h` に起こす (読んだ表に重複があったため、実物と回路図で照合する)。
- 小さい画面があるので「完全な画面なし」ではない。画面は**アプリが描画する**か、**system_desktop のミニ版**
  (ID・接続・動いているアプリ・エラーを出す小さいデスクトップ) を作るか、のどちらか (2026-10-07 ユーザ。どちらにするかは
  計画のときに決める)。画面の無い製品 (AtomS3 Lite 系など) にも同じ構成が使える形にする。

## 方針 (案)

### 単一アプリで動かす

- カーネルの上で、デスクトップ・Window の管理・ランチャーを起動しない。設定ファイル (system_conf) で起動するアプリを 1 本指定し、
  それだけを動かす。アプリが落ちたら決めた回数まで起動し直す (サービスホストの自動再 spawn の考え方)。
- 描画は 128x128 の小さい画面へ (上の 2 案)。音 (APU) は無し。audio_backend を空にする形は wasm で確認済み。
- 浮いた内蔵 RAM と PSRAM を、zenoh と 1 本のアプリの VM に回す。

### 開発の入口

- **S3 では WiFi と BLE を同時に使わない** (今の S3 の構成は RAM の都合で排他)。
  Asterism には WiFi が要るので、開発の入口は WiFi 越しを主にする。
  1. **WiFi 越しの遠隔のファイル転送とアプリの起動** (dev_remote_ctl の `/fs/*`・`/app/*`。Retro でも使えている)。
     put → 起動し直し の、再 flash なしの開発ループ。MCP の tab5_fs / tab5_app 相当で操作できる。
  2. **Asterism の system オブジェクト**: 機体が `asterism/<ID>/system/...` に、ファイルを置く・アプリを起動し直す・
     ログを流す・状態を返すオブジェクトを公開する。PC や Tab5 のエディタから、どこからでも (外のルータ越しでも) 管理できる。
  3. **USB のシリアル**: ログと、最初の WiFi の設定。
- BLE は使わないか、最初の WiFi の設定を入れる 1 回にだけ使う (BLE のコンソールで開発する案は、WiFi との排他のため主に
  しない)。

### 画面の代わり

- doc/ruby_asterism/remote_window.md の「Window 1 枚の転送」で、アプリの画面を Tab5 や PC の Window に出す。後の段階。

## 確かめること・気をつけること

- **flash 8 MB**: Retro (N16R8) のファームは factory 6M の区画で約 3 分の 2 を使っている (約 4 MB)。zenoh と Asterism で
  さらに増える。8 MB に「アプリの区画 + storage」を収めるには、ヘッドレスで要らないもの (描画の資源、ランチャーの絵、
  BASIC・Lua・MicroPython などの言語、サンプル) をビルドから外す構成が要る。区画の表は新しく作る (n8r8 の表は factory 3M・
  storage 4900K で足りない見込み)。
- **内蔵 RAM**: S3 はいちばん苦しい機種。zenoh-pico の確保は PSRAM だけにする作り (Z2) をそのまま使う。WiFi を常時使う
  構成で、内蔵 RAM の残りを最初に測る。
- **ATOM_DISPLAY との関係**: AtomS3 (n8r8) 向けの構成は 2026-08 からサポートを中断していてビルドが通らない。これを直すの
  ではなく、新しい構成 (例: `FMRB_HW_TARGET=ATOMS3R`) として作る。ATOM を除外している WiFi まわりの条件は壊さない。
- **周辺**: BMI270 は既存の gem (picoruby-bmi270) が使える見込み。LED・ボタン・赤外線・Grove は Asterism のオブジェクトとして
  公開する候補 (例: `asterism/<ID>/atom/led`)。
- **電源と起動**: USB 給電のみ。起動の速さは譲れない要件 (長い黒画面で隠さない) を、画面が小さくても守る。

## 決定事項 (2026-10-07 ユーザ)

- **ヘッドレス専用のコードはなるべく書かない**。新しく要る仕組みは、どの機体でも使える一般の機能か設定として作り、
  AtomS3R はその組み合わせ (ボード分岐・sdkconfig・区画の表・system_conf) で成り立たせる。例:
  - 単一アプリでの起動は、全機種で使える system_conf の設定 (起動するアプリ 1 本、デスクトップを出さない) にする。
  - 小さい画面は、画面の大きさの設定 (128x128) として既存の描画・Window の仕組みに載せる。ミニ版のデスクトップを作るなら、
    system_desktop の設定 (小さい画面向けの配置) として作り、別のデスクトップを書かない。
  - 開発の入口 (遠隔のファイル転送・Asterism の system オブジェクト) は既存の機能と、全機種で使える gem のまま使う。
  - 外すもの (言語・資源) は、既存のビルドの選択肢で外す。外すための専用の分岐を増やさない。
  - ボード固有として書くのは、ピンの割り当てと周辺 (画面のドライバ・LED・ボタン・センサ) の初期化だけ。

- 小さい画面: アプリが描画する / system_desktop のミニ版を作る、のどちらか (状態の表示だけ・使わない、は採らない)。
- S3 での zenoh (Asterism Z4) は AtomS3R から行う。Retro は優先度を下げる。
- アプリの言語: mruby を基本に、flash と RAM に余裕があれば MicroPython も入れる。

## 決定事項 (2026-10-11 ユーザ、おすすめを採用)

1. **単一アプリ**: system_conf に起動するアプリを 1 本書き、デスクトップ・ランチャーを出さない。落ちたら 3 回まで起動し直し、
   それでも落ちたら止めて、画面とシリアルに理由を出す。キーの名前は既存の system_conf の流儀に合わせて H1 で決め、全機種で
   使える設定として作る。
2. **小さい画面**: まずは**アプリが描く**。system_desktop のミニ版は後に回す (H5)。
3. **開発の入口の順番**: **遠隔のファイル転送とアプリの起動**から始め (H2)、次に Asterism の system オブジェクト (H4)。
4. 実機は届いた (2026-10-11)。MicroPython の余地は H3 の後に flash と RAM を測ってから決める。

## 決定事項 (2026-10-12 ユーザ、H0 の後。report/h0.md 8 章のおすすめを全部採用)

1. 区画は A 案: factory 5M + storage 3008K (2026-11-07 に B 案の factory 5.5M + storage 2496K へ変えた。下の 2026-11-07 の項)。
2. 保存領域 (storage) に入れないファイルの一覧を、端末ごとに持てる一般の仕組みを足す。何を外すかは H1a で大きさを測ってから。
3. BLE は外す。外すためのビルドの条件は全端末で使える一般の形にする (今は ble_task が常にコンパイルされる)。
4. Lua・BASIC・MicroPython などを外す一般のビルドの選択肢 (`FMRB_LANG_*` など) は、H1a の大きさを見てから決める。
5. system_conf のキー: `boot_mode = "desktop" | "app"`、`startup_app_retries = 3` (既存の `startup_app` と組み合わせる)。全端末で使える。
6. フラグ: 「端末の中で描く」`FMRB_HAS_LOCAL_DISPLAY`、「P4 の描画回路がある」`FMRB_HAS_PPA` を、`FMRB_HW_MODERN` から切り分ける。`FMRB_HW_FAMILY` の新しい値は `mini`。
7. 画面のピンは新しく `FMRB_PIN_LCD_SPI_*`。
8. H4 の「LED」は、画面の背光の明るさと、画面そのものをオブジェクトにする (RGB LED は無かった)。
9. 人の目の確かめ (ボタンの押下、背光の反応、緑の LED のちらつき) は H1b でユーザが行う。
- sdkconfig の defaults は report/h0.md 5 章の案 (n16r8 との差分) で作ってよい (承認済み)。

- 5 MB に収める (2026-10-12 ユーザ、A + B): (A) `FMRB_APP_ENGINE_EDITOR=mruby` と `FMRB_FFT_SPINEL=0` を ATOMS3R の既定にする。(B) 日本語のフォントを外す一般のビルドの選択肢 `FMRB_FONT_JA` を足し、ATOMS3R は 0 (外すと `set_font(:ja, …)` は美咲 8 ドット)。言語を外す選択肢 (C) は足りなくなったら。

- 2026-10-12 ユーザ (H2 の後): 遠隔で起動したアプリが落ちたら、止まったときの画面に理由を出し、次の起動で消す (起動し直しはしない)。S3 の遠隔操作に画面の取り込み口を、無理せず可能なら足す。AtomS3R の画面の表示はユーザが目で確かめた。

- 2026-10-12 ユーザ (H3 の後): H2b でカーネルの共通の部分に入れた「落ちたアプリの画面」で Retro・Tab5 のファームが約 3 KB 増えたことを承認 (内蔵 RAM は増えていない)。幅 320 未満の画面では、止まったときの画面にエラーの最初の 1 行だけを出す (バックトレースで案内の行が見切れるため)。

- 2026-11-07 ユーザ (doc/checkpoint/report/s3_next.md の 2 章の B 案): StickS3・AtomS3R の区画表 (`config/partitions_atoms3r.csv`、2 つで共用) を factory 5.5M (0x10000〜0x590000)・storage 2496K (0x590000〜0x800000) に変えた。mruby-checkpoint の基準の表で app の空きが 4% になったため。app の空きは約 13%、storage は配る木で約 790 KB が /home に残る。既存の端末は次の節の手順で移す。

- 2026-11-25 ユーザ (doc/api_fixes/plan.md の決定 23): StickS3・AtomS3R のファームからエディタと型まわり (エディタのアプリ・picoruby-fmrb-editor-core・picoruby-ti と型の db・picoruby-fmrb-debug) を外した (ビルドの選択 `FMRB_EDITOR=0`、`MINI_BUILD_DEFAULTS`)。区画は変えない。app の空きは約 5〜20 KB から約 520 KB に戻った。エディタを開こうとすると `FMRB_ERR_NOT_SUPPORTED` で断る。結果は doc/api_fixes/report/f8.md。

- 2026-12-22 ユーザ (report/ms3.md): Mini の 3 台のファームからデスクトップ (system_desktop) とアプリのストアを外した
  (`FMRB_DESKTOP=0`・`FMRB_APPSTORE=0`、`MINI_BUILD_DEFAULTS`)。Mini で `boot_mode = "desktop"` は使えず、警告を出して startup_app
  だけで起動する。端末の上のストアも無い (PC から送る・焼くのはそのまま)。misaki_8・checkpoint の表・transfer・shell は残す。
  storage の像は全端末で flash/ の git の物と rake setup の生成物だけから作る (git の外の物は載らない)。

## 区画表を変えた端末の移し方 (StickS3・AtomS3R、2026-11-07)

2026-11-07 より前に焼いた StickS3・AtomS3R は古い区画表 (factory 5M・storage 0x510000 から 3008K) のままで、新しいファームは古い factory に収まらない。区画表はフル flash でしか変わらず、そのとき `/home` が消える。nvs は同じ場所なので残る。

1. **`/home` を退避する**。普段のモード (WiFi) で上げ、devctl の `/fs/get` (`ruby tools/fmrb_rd_fs.rb <IP>` の `pull`、MCP の `tab5_fs` に ip を渡す) で利用者のファイルと `/home/asterism/config.toml` を PC へ写す。秘密のファイル (`/home/wifi.toml`、`/home/secrets.toml`、`/home/asterism/` の中で `config.toml` 以外: 証明書の tar と `receive.toml`) は端末から読み出せない (`main/kernel/fmrb_secret_path.h`)。手元の元 (WiFi の SSID とパスワード、Asterism のコンソールで出した tar、`receive.toml` の `from = [...]`) を用意する。tar を無くしたときはコンソールで出し直す。
2. **フル flash する**: `FMRB_HW_TARGET=STICKS3` (か `ATOMS3R`) で `rake build:esp32` の後に `rake flash` (MCP の `flash`)。bootloader・区画表・app・storage を書く。**古い表の端末に `rake flash:app` を使わない** (新しいイメージが古い storage の頭に重なる)。`rake regress:boot` も app だけを焼くので、移す前の端末では `FLASH=0` で使うか、先に移す。
3. **設定のモードで WiFi を書く**。`/home/wifi.toml` が無いので、端末は BLE だけの設定のモードで起動する (CF3)。Family mruby Console (`tools/web/`、README の「接続の設定」) の Settings で WiFi を書き、同じ時間の間に Asterism の繋ぎ先・証明書の tar も書ける。`receive.toml` も秘密の扱いなので、この間に Files から PUT する。書いたら Reboot で普段のモードへ。ビルドのときに `config/wifi.toml` を置いていれば `/etc/wifi.toml` に入り、設定のモードを通らずに WiFi で上がる。そのときに tar などを書くには、ボタンを押しながら起動して設定のモードに入る。
4. **残りを戻す**。普段のモードで上がったら、1 で退避した普通のファイルを devctl の `/fs/put` (`push`) で戻す。`config.toml` は受け付ける時間の外では書けないので、3 の Settings で書く (退避した中身を欄に写す)。

## 段階

| 段階 | 内容 | 確かめること |
|---|---|---|
| H0 (完了 2026-10-12、report/h0.md) | 実機の確認 (画面は GC9107 だった・RGB LED は無く LP5562 は背光だけ・出荷時の flash は端末の外に保存済み): 回路図と実物でピンの割り当て (画面 ST7735、LED、ボタン、I2C、赤外線、Grove、底面の GPIO) を照合し、`fmrb_pin_assign.h` の案を作る。出荷時のファームでの起動の様子を記録する | ピンの表の食い違いが解消している |
| H1 (完了 2026-10-12、report/h1.md。画面の目視はユーザが合格) | 新しい構成 `FMRB_HW_TARGET=ATOMS3R` でビルドして起動する。区画の表 (8 MB、新規)、sdkconfig の defaults (新規。**中身はユーザの承認を得てから**)、単一アプリの設定 (全機種で使える system_conf の設定)、ヘッドレスで要らないものを既存のビルドの選択肢で外す。描画は S3 の上で行う (Retro は描画を子マイコンに出すが AtomS3R には無い。wasm 版の描画の経路 `display_backend.cpp` のように、機体の中で描く経路を使えるかを最初に調べる)。128x128 の画面へ出す | 起動の速さ、M1 行の内蔵 RAM、flash の残り、試しのアプリが画面に描ける |
| H2 (完了 2026-10-12、report/h2.md。H1e を含む) | WiFi と開発の入口: WiFi につなぎ、dev_remote_ctl の `/fs/*`・`/app/*` で put → 起動し直しの開発ループを回す (MCP の tab5_fs / tab5_app に ip を渡して使う)。ログは USB のシリアル | 再 flash なしでアプリを差し替えられる |
| H3 (完了 2026-10-12、report/h3.md。H2b を含む) | Asterism (Z4): picoruby-asterism-zenoh と asterism を S3 のビルドに入れる。zenoh-pico の確保は PSRAM だけ (Z2 の作り)。`asterism_demo` を動かし、asterism-console の図に ▣ のノードとして出す | 内蔵 RAM の残り (WiFi 常時 + zenoh)、flash の残り、呼び出しの往復時間 |
| H4 | 周辺と system オブジェクト: LED・ボタン・6 軸センサ (BMI270)・赤外線を Asterism のオブジェクトとして公開する。system オブジェクト (ファームの状態、アプリの起動し直し、ログ) を、全機種で使える gem の機能として作る | console から LED を点け、ボタンの押下とセンサの値が届く |
| H5 (後で) | system_desktop のミニ版 (小さい画面向けの配置の設定として)。MicroPython を入れる余地があれば入れる | |

- どの段も「ヘッドレス専用のコードはなるべく書かない」(上の決定事項) を守る。ボード固有として書くのはピンと周辺の初期化だけ。
- 既存の機種 (Retro・Modern) の内蔵 RAM を増やさない。共通の部分を変えたら、Retro と Tab5 のビルドが通ることを確かめる。
- 進め方は Asterism と同じ (段ごとに指示書 → サブエージェントが実装と report → 親が検収)。仕様 (system_conf のキー、
  system オブジェクトの名前と形) はユーザが決める。

## M: M5Stack の小型機をまとめて扱う (計画 2026-10-12 ユーザ決定)

AtomS3R の作り (H1-H3) には、描画の部品の中に AtomS3R 専用の分岐が残り、描画の部品の名前も `display_p4` のまま (S3 でも使う今は実態と合わない)。M5Stack の小型機は AtomS3R のほかにも多い (StickS3、CoreS3、Cardputer など) ので、「設定と小さな部品 1 つ」で機種を足せる形に直す。

| 段階 | 内容 |
|---|---|
| M1 (完了 2026-10-12、report/m1_m2.md) | 名前を実態に合わせる: `display_p4` (フォルダ・タスク・関数) を「端末の中で描く描画」の名前 (例: `display_local`) に機械的に変える。振る舞いは変えない (Tab5・NARYAv4・AtomS3R・ブラウザ版・Linux のファームの大きさと内蔵 RAM が同じ) |
| M2 (完了 2026-10-12、report/m1_m2.md、口は `board/board_display.h`。NARYAv4 (P4-Nano) は実機で確かめ、HDMI の映りもユーザが目視で合格 (2026-10-12)。Tab5 の実機の確かめはユーザ待ち) | 描画の部品から端末名の分岐を追い出す: 描画の部品は「端末の画面の口」(初期化・矩形の送り出し・背光・I2C の持ち主) だけを呼ぶ。端末ごとの違いは口の実装 1 つにまとめる。`#if defined(FMRB_HW_ATOMS3R)` を描画の部品から 0 にする。小さい画面の振る舞いは今と同じく画面の幅で決める |
| M3 | M5 の機種をまとめる: M5 の機種用の口の実装を 1 つ作り、中で M5GFX の自動判別を使う (まず画面だけ。電源・ボタンが要る機種が来たら M5Unified を検討)。**2 台目は M5StickS3** (2026-10-12 ユーザ) で確かめる。起動の時間、ピンのぶつかり (I2C の持ち主)、flash の増えを測る |
| M3s (完了 2026-10-24、report/m3s.md) | M5StickS3 を `FMRB_HW_TARGET=STICKS3` として足す (ATOMS3R と同じ書き方。M3 の「M5 の口のまとめ」は後回し)。画面 240x135、ボタン 2 つ、電源の石 M5PM1、BMI270。WiFi・devctl・Asterism (VPS のルータへ mTLS も) が動く。sdkconfig は ATOMS3R のものを共用 |
| S1 (完了 2026-10-24、report/s1.md) | StickS3 の BMI270 で一歩ごとに検知して Asterism に出す `step_sensor` (FIFO を全部読む、立ち上がりで数える、tune/save、生の加速度 20 Hz と dyn_peak)。振ったあと基準が戻らない不具合は 371ee7ce で直した。受け側の見本は `flash/app/demo/walk_scroller` |
| MS1 (完了 2026-12-21、report/ms1.md、検収待ち) | Mini (StickS3・AtomS3R・StopWatch) の storage を許可の一覧 (`config/storage_include_common.txt` + `boards/<機種>/storage_include.txt`) にした。StickS3・AtomS3R の像の空きは約 1,064 KB。StopWatch のタイマーは `config/boards/stopwatch/storage/` (その端末の像だけ) へ |
| MS2 (完了 2026-12-22、report/ms2.md、検収待ち) | Mini のファームから Lua・BASIC・MicroPython・WASM を外した (`FMRB_OTHER_LANGS=0`)。アプリ領域は約 529 KB 減、DIRAM −504 B。大きいフォントは元から無く外していない。StopWatch の実機確認は未 |
| MS3 (完了 2026-12-22、report/ms3.md、検収待ち) | Mini のファームからデスクトップとストアを外した (`FMRB_DESKTOP=0`・`FMRB_APPSTORE=0`)。Mini は boot_mode が desktop でも startup_app だけで起動する。あわせて全端末の storage の像を git の追う物 (と rake setup の生成物) から作るようにし、git の外の物が載る不具合を直した。AtomS3R・StickS3 は使われないプール (デスクトップ・overlay・エディタの文書) を 32 KB にして PSRAM が約 2.2 MB 空いた |
| M4 (完了 2026-10-12、ATOMS3R のジョブ) | CI に `build-esp32 (ATOMS3R)` を足す (M3 の後は StickS3 も) |

- 順はこのとおり (2026-10-12 ユーザ「その順でおすすめで」)。
- 初代の ESP32 の M5 機種 (M5StickC Plus2、Core2 など) は対象外。チップが違い (今の Family mruby のどの構成にも無い)、内蔵 RAM がさらに少なく、USB-Serial/JTAG も無いので、別の大きな段として扱う。
- M3 の入力 (StickS3 のボタン、Cardputer のキーボード、CoreS3 のタッチ) は画面と別の口。機種を足すときに足す。

### 対象の機種を広げる (2026-10-13 ユーザ)

AtomS3R のほかに、次の 4 機種をサポートの範囲に入れていく。仕様は公開されている情報からの要約 (2026-10-13 時点)。買って手元で確かめたら H0 と同じく実物で照合する。

| 機種 | チップ・メモリ | 画面・入力 | 音・センサ・その他 | Family mruby での扱い |
|---|---|---|---|---|
| M5StickS3 | ESP32-S3 (ESP32-S3-PICO-1-N8R8)、flash 8 MB・PSRAM 8 MB | 1.14 型 135x240 (ST7789P3)、ボタン | ES8311 の音・マイク・スピーカ、BMI270、赤外線の送受、250 mAh の電池、Hat2・Grove | M3 の 2 台目 (決定済み)。flash が 8 MB なので区画は AtomS3R と同じ形 |
| StopWatch (C152) | ESP32-S3R8、flash 16 MB・PSRAM 8 MB | **1.75 型の丸い 466x466 AMOLED、タッチ**、ボタン 2 つ、振動 | ES8311 の音・マイク・1 W スピーカ、BMI270、RTC (RX8130CE)、450 mAh の電池と電源の管理 (M5PM1)、Grove・背面の拡張 | 画面が大きく丸い (466x466) ので、小さい画面の配置ではなく、丸い画面の扱い (四隅が見えない) を考える。描画の大きさに対する内蔵 RAM と PSRAM の割り当てを測る。電源の管理の部品が独自 |
| スタックチャン (StackChan、K151) | 本体は CoreS3 (ESP32-S3、flash 16 MB・PSRAM 8 MB) | 2.0 型 320x240 タッチ、カメラ (GC0308) | 2 つのサーボ (首の左右・上下)、RGB の LED 12 個、タッチの帯、NFC、550 mAh の電池、マイク 2 つ・スピーカ | CoreS3 の画面は M3 の口で。サーボ・LED・タッチの帯を Asterism のオブジェクトとして公開すると、網から首を振らせる・表情を変える端末になる (H4 の周辺の作りの延長)。カメラは S3 の時の JPEG の経路が使えるか調べる |
| CardputerZero | **Raspberry Pi CM0 (BCM2837 系、Cortex-A53 x4、Linux)**、RAM 512 MB | 1.9 型 170x320 (ST7789)、46 キーのキーボード | WiFi・Ethernet・HDMI 出力、版によりカメラと 6 軸センサ | **ESP32 ではない**。Family mruby としては Linux の構成 (今の Linux の sim と同じ作り) を、小さな画面とキーボードに出す形になる。Asterism の端末としては、CRuby の gem をそのまま使う道もある。どちらにするかは手元に来てから決める。仕様はまだ確定していない (メーカの文書に「開発中」とある) |

- 進め方: M3 (StickS3) で「機種を足す形」を固めてから、StopWatch・スタックチャンを同じ形で足す。CardputerZero は ESP32 の系統と別に、Linux の構成の延長として扱う。
- 入力 (タッチ・キーボード・ボタン) と電源の管理は、画面と別の口として、機種を足すときに足す (上の方針どおり)。

### CZ: CardputerZero で Family mruby をネイティブに動かし、アプリの配信で配る (計画 2026-10-13 ユーザ)

決まっていること (2026-10-13 ユーザ):
- 今の Linux の構成 (docker の中で core・graphics-audio・画面の 3 つのプロセスを動かす sim) を、**docker なしでネイティブに**動かす形にする。性能を出すため (CardputerZero は Cortex-A53 x4・RAM 512 MB)。
- CardputerZero の**アプリの配信で配れる形**にまとめる。

公開されている情報 (2026-10-13 時点、手元で確かめる前の要約): M5Stack が CardputerZero 用の Debian のパッケージの置き場 (arm64、`stable main`、GitHub Pages で配り、パッケージの追加は pull request と自動の検査) を持っている。アプリの雛形 (模擬の実行と、ほかの機械での arm64 のビルドつき) と、雛形から作って公開までを行う道具 `czdev` がある。雛形のアイコンは共通の場所に入るので、名前を変えないとほかのパッケージとぶつかる、という注意がある。仕様と文書はまだ開発中。

| 段階 | 内容 |
|---|---|
| CZ0 | 調べる: アプリの雛形と `czdev`、ランチャーへの登録のしかた、.deb の決まり (名前・置き場所・アイコン・起動のしかた・権限)、画面 (170x320 の ST7789 が Linux からどう見えるか: framebuffer か DRM か) とキーボード (evdev か) と音 (ALSA か)、SDL2 が使えるか。手元に実機が来たら実物で照合する |
| CZ1 | ネイティブに動かす: core・graphics-audio・画面の 3 つを docker なしで起動する形 (まず x86-64 の Linux の上で)。プロセスの間の通り道 (共有メモリ・Unix ソケット) は今のまま。起動・停止をまとめる小さな起動の台本 (Ruby ではなく、端末に Ruby が無い前提でシェルか C)。docker の構成は開発用に残す |
| CZ2 | arm64 で作る: CardputerZero 用に arm64 で作る道 (雛形の流儀か、docker の中のほかの機械向けのビルド)。画面は 170x320 (縦長) に出し、キーボードを Family mruby の入力に繋ぎ、音を ALSA に出す |
| CZ3 | 実機で動かす: 起動の時間、メモリ、描画と入力の遅れを、docker の sim (PC) と比べて測る。電池での動作時間の目安 |
| CZ4 | 配る: .deb にまとめ (アイコンの名前をぶつけない、/home に当たる保存先は利用者の場所)、置き場への pull request を出せる形にする。**出すのはユーザ** |

- 位置づけ: ESP32 の系統 (M3・StopWatch・スタックチャン) とは別の、Linux の構成の延長。Asterism の端末としても、Family mruby のまま網に入れる (CRuby の gem を使う道もある)。
- 画面とキーボードがあるので、ヘッドレスではなく「小さな Family mruby の機械」。CardputerZero の HDMI に大きく出す使い方も、あとで考える。

## 関連

- doc/ruby_asterism/node_variants.md (ノードの種類、3 層)、design.md (gem・キー空間)、plan.md (Z4)
- doc/stamp_p4/ (P4 のヘッドレス機)、doc/dev_remote_ctl/ (遠隔のファイル転送・起動)
- doc/archive/idf_seam/ (継ぎ目)、doc/wasm/ (描画・音の stub)
