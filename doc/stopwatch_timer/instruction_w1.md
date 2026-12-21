# W0〜W3 の指示書: StopWatch のボードとプレゼンタイマー

## 前提

- 計画は plan.md (決まったことの節を必ず読む)。ヘッドレス S3 の記録は doc/headless_s3/ (StickS3 の形が一番近い:
  config/boards/sticks3、main/drivers/display_local/board/sticks3、Rakefile の STICKS3、rakelib/build.rake)。
  設定のモードは doc/ruby_asterism/report/cf3.md (と CF2 の BLE のファイルの決まり)
- 実機は M5Stack StopWatch (ESP32-S3、flash 16 MB、Octal PSRAM 8 MB、USB-Serial-JTAG)。家の USB ホスト PC に local で
  挿してある (busid は親が渡す)。工場出荷のファームは消してよい

## やること

1. **W0**: 回路図 (公式の資料のリンク) と M5GFX 0.2.36 の StopWatch の扱い (managed_components の M5GFX.cpp:
   Panel_StopWatch、自動判別、M5IOE1 の操作) を読み、ピン・I2C・電源の立ち上げの順を確かめる
2. **W1 ボード STOPWATCH**: `FMRB_HW_TARGET=STOPWATCH` で ESP32 のビルドが通る (sdkconfig: 16 MB・Octal PSRAM、区画、
   system_conf (`boot_mode = "app"`・`display_mode = "spi_direct"`・466x466・**wifi_auto_start = false**・
   `setup_mode = true`)、fmrb_pin_assign、board_display_stopwatch (M5PM1・M5IOE1 の立ち上げ、Panel_StopWatch、
   PSRAM の絵の置き場)、ボタン 2 個 (黄 G2・青 G1) をアプリのボタンとして読める形)。
   起動時にボタン (どちらか決めて report に) を押していると設定のモード (BLE だけ、設定のモードの画面)。
   **設定のモードで Family mruby Console から設定のファイルを読み書きできる**こと (今の BLE のファイルの決まりが
   wifi.toml などに限っているなら、この機体の設定のファイルを足す。ほかの機体の動きは変えない)。
   `regress:boot` にこの機体を足す (基準の取り方は usage.md 8 章)
3. **W2 タイマー**: プレゼンタイマーのアプリ (startup_app)。plan.md の「プレゼンタイマー」の節のとおり。設定のファイル
   (場所と形は決めて report に。例 /home/stopwatch.toml) で、時間の一覧 (既定 5・10・15・20・30 分)・色を変える残り
   (既定 2 分)・振動の有無と強さ・明るさを変えられる。ファイルが無い・壊れているときは既定で動く。
   時間は esp_timer か RTC 相当の時計で数え、30 分で 1 秒以内のずれ。画面は変わった所だけを描く。
   sim で 466x466 の丸い画面の大きさで確かめられるなら確かめる (無理なら report に)
4. **W3**: 振動 (M5IOE1 PYG9 の PWM)、電池の残りの表示 (M5PM1 で取れるなら)、明るさ、使わない時に画面を暗くする

## 確かめ

- 実機: 起動してタイマーが出る (シリアルのログと、画面は M5GFX から読める範囲で。人の目が要る所は report に「ユーザが確かめる」
  と書く)、ボタンが読める、設定のモードに入れて BLE の名前が出る、設定のファイルを書いて起動し直すと反映される
  (Console の代わりに PC の BLE の道具で書けるならそれで。無理ならシリアルのファイル転送で書いて反映を確かめ、BLE は
  report に残す)
- `rake regress` (ホスト)。既存のボード (NARYAv3・AtomS3R・StickS3・TAB5) のビルドが通り、静的な D/IRAM が変わらない

## 止まる条件

- 既存の機体の動き・設定のモードの決まり (BLE で読み書きできるファイルの範囲) を、この機体以外で変える必要が出たとき
- 回路図と資料が食い違い、実物で確かめられないとき
- Console (別リポジトリ) を直さないと設定のファイルが書けないと分かったとき (何が要るかを report に書いて返す)

## 作業の決まり

- **作業場所は worktree**: 本体の checkout は別の作業 (line_batch_3d P0) が P4-Nano の ESP32 のビルドで使っている。
  `git -C fmruby-core worktree add ../../wt/stopwatch-core -b wt/stopwatch` で作り、その中でビルドと焼きを行う
  (本体の build/ と sdkconfig を触らない)。sim の確かめは本体の build-linux を使うので、要るなら親に返す
- 焼くのは rake の CLI (`FMRB_HW_TARGET=STOPWATCH BUSID=... rake flash` 相当)。ほかの板 (busid が違う 2 台) には触らない
- コメントは ASCII、PC 固有の値をコミットと文書に書かない。コミットはファイル名を指定し、規約どおり。push しない
- 終わったら report/w1.md (経過・計測・撤回した仮説・残件)。worktree の build/ は消す (`rake clean_all` を worktree の中で)
