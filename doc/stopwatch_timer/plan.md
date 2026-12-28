# M5Stack StopWatch でプレゼンタイマー

> 状態: 進行中 (W0〜W3 済、W2 の追加 (設定のファイル・音・起動の画面) 済、検収待ち) | 更新: 2026-12-21 | 丸い AMOLED の M5Stack StopWatch (ESP32-S3) に Mini の Family mruby (デスクトップの無い単一アプリの構成、doc/headless_s3) を入れ、発表の残り時間を出すタイマーを 1 本のアプリとして作る

## 目的

- 発表の残り時間を、手元の丸い画面と振動で知らせる小さな道具を、Family mruby のアプリとして作る
- Mini の構成 (AtomS3R・StickS3) に 3 台目の市販機を足し、「Ruby で書いて WiFi で送って動かす」開発の仕方が
  丸い大きめの画面の機械でも使えることを示す

## 対象: M5Stack StopWatch (SKU C152、公式の資料 2026-12-21 時点)

| 項目 | 内容 |
|---|---|
| SoC | ESP32-S3R8 (LX7 2 コア 240 MHz)。flash 16 MB、PSRAM 8 MB (Octal) |
| 画面 | 1.75 型 丸い AMOLED 466x466、CO5300、QSPI (CS G39・SCK G40・TE G38・D0-D3 G41/G42/G46/G45) |
| タッチ | CST820B、システムの I2C (SDA G47・SCL G48)、INT G13 |
| ボタン | 2 個 (黄 G2・青 G1) と電源ボタン (1 回で起動・リセット、2 回で電源断) |
| 振動 | モーター。I/O 拡張 M5IOE1 (0x4F) の PYG9 の PWM |
| センサ | BMI270 (0x68)、RTC RX8130CE (0x32) |
| 音 | ES8311 (0x18)、I2S (MCLK G18・BCLK G17・LRCK G15・G16・G21)、アンプ AW8737A (M5IOE1 PYG10 で有効)、マイク |
| 電源 | M5PM1 (充電・電源の系統・割り込みで起こす)、電池 450 mAh、USB Type-C |
| I/O 拡張 M5IOE1 | 画面の電源 PYG8、画面のリセット PYG5、タッチのリセット PYG4、音の電源 PYG3、背面の USB/UART の切り替え PYG1 |
| その他 | Grove (G10・G11)、背面の 2.54 mm のピン、大きさ 52 x 52 x 15.5 mm |

- 実機で読んだ値 (2026-12-21、esptool): ESP32-S3 (QFN56、rev v0.2)、PSRAM 8 MB 内蔵、flash 16 MB、USB は
  チップ内蔵の USB-Serial-JTAG (`303a:1001`、Tab5・AtomS3R と同じ VID:PID なのでポートは明示する)
- 使っている M5GFX (0.2.36、managed_components) に StopWatch の画面 (`Panel_StopWatch`、CO5300) と自動判別が既にある。
  画面は奇数の座標から描くと乱れるため、M5GFX は PSRAM に絵の置き場 (framebuffer) を持って丸ごと送る形にしている
  (Octal の PSRAM が要る)

## 方針

### 機体の構成 (新しいボード STOPWATCH)

- Mini の単一アプリの構成 (`boot_mode = "app"`、startup_app) をそのまま使う。デスクトップ・Window・ランチャーは
  起こさない。画面は `display_mode = "spi_direct"` (この機体の上で描く)。StickS3 の形 (board_display_sticks3.cpp、
  M5PM1 の立ち上げ、システムの I2C を画面の側が持つ) に倣う
- 違う所: flash 16 MB の区画、Octal の PSRAM の sdkconfig、M5IOE1 (画面の電源とリセット、振動の PWM) の立ち上げ、
  M5GFX の `Panel_StopWatch` を使う画面の部品
- 画面は 466x466 で、四隅は見えない。アプリは中心からの円の中に描く
- **WiFi は使わない** (2026-12-21 ユーザ)。ふだんの起動は無線なし
- **起動時にボタンを押していると設定のモード** (AtomS3R・StickS3 の setup_mode、doc/ruby_asterism/report/cf3.md): BLE だけを
  起こし、Family mruby Console から設定のファイル (タイマーの時間の一覧・知らせる残り時間・振動・明るさなど) を読み書きして
  細かい設定を変えられる。書いたらボタンで起動し直す。開発でアプリを送るのもこの経路かシリアル (serial_fs)
- 音 (ES8311): 知らせと 0 の短い音だけ。StopWatch だけの小さい部品 (FmrbAudio#note_on で鳴る。report/w2.md)。既定は鳴らさない

### プレゼンタイマー (アプリ)

- 時間を選ぶ (既定 3・5・10・15・20・30・40・50・60・70・80・90 分。設定のファイルで変えられる) → 始める → 残り時間を大きな数字と、外周の輪 (減っていく弧) で出す
- 残りが決めた時間 (例: 2 分) を切ったら色を変えて短く振動、0 で赤にして長く振動、その後は超過時間を数える
- ボタン: 黄 = 始める・止める、青 = 時間を選ぶ・やり直す (長押し)。操作は 2 つのボタンだけで足りるようにし、タッチは後から
- 画面の書き換えは 1 秒に 1 回 (と、ボタンを押した時)。数字と弧の変わった所だけを描く
- AMOLED の焼き付きと電池のため、明るさは低めにし、同じ絵を高い明るさで長く出さない

## 段

- **W0 調べ**: 回路図と M5PM1・M5IOE1 の資料を読み、`fmrb_pin_assign.h` に起こす値を確かめる。工場出荷のファームは
  消してよい (2026-12-21 ユーザ、控えない)。M5GFX の StopWatch の立ち上げ (M5IOE1 の操作の順) を読む
- **W1 起動する**: ボード STOPWATCH (rake の対象、sdkconfig、区画、system_conf、board_display)。起動して画面に
  見本のアプリが出る、ボタン 2 個が読める、シリアルと WiFi の遠隔操作 (put・起動) が通る。回帰の道具 (`regress:boot`) に
  この機体を足す
- **W2 タイマー**: プレゼンタイマーのアプリ (startup_app)。sim (466x466 の丸い画面の大きさで) と実機で確かめる
- **W3 振動と電源**: M5IOE1 の PWM で振動、電池の残り (M5PM1) の表示、明るさ、使わない時に画面を消す
- **W4 あると良いもの (後でよい)**: タッチ (CST820B) で時間を選ぶ、StickS3 の音 (StopWatch の音は W2 で済)、
  PC や Tab5 から Asterism で始める・止める・残り時間を見る

## 受け入れ条件

- 電源を入れるとタイマーが出て、ボタンだけで時間を選び、始め、止め、やり直せる
- 決めた残り時間と 0 で、色と振動で分かる。超過時間が数えられる
- 時間のずれが 30 分で 1 秒以内 (RTC か esp_timer で数え、画面の書き換えの遅れに引きずられない)
- 既存のボード (AtomS3R・StickS3・Retro・Modern) のビルドと動きは変わらない

## 決まったこと (2026-12-21 ユーザ)

- StopWatch のバリエーション (ボード) として作る。選べる時間は 5・10・15・20・30 分
- WiFi は有効にしない。起動時のボタンで BLE のコンソール (設定のモード) に入り、設定のファイルで細かい設定を変える
- 工場出荷のファームは消してよい
- 設定のファイルは、無いときにアプリが説明つきの既定で書き、その後はユーザの物として上書きしない。知らせは複数、
  振動の回数と長さ・色・0 の後も数えるか・起動時の時間・音 (既定は鳴らさない) を設定で変えられる (2026-12-21 ユーザ、W2)
- Console の Map のタブは外す (2026-12-21 ユーザ、W2)

## 未確定事項

- ボタンの割り当て (案のまま進め、実機でユーザが触って直す)

## 参考

- 公式の資料: docs.m5stack.com/en/core/StopWatch、工場出荷のファーム M5StopWatch-UserDemo (ESP-IDF)、
  低電力の見本 M5StopWatch-PowerDemo
- Mini (旧称ヘッドレス S3) の計画と記録: doc/headless_s3/ (StickS3 は report/s1.md ほか)
