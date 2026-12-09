# C0 の指示: sim の 480x480 と、実機の起動・画面・タッチ

計画: doc/corep4x/plan.md。作業はfmruby-core (と要れば fmruby-graphics-audio) の `feature/corep4x` ブランチ (どちらも develop から切る)。

## (a) sim の 480x480

- Modern の sim を 480x480 で立てる (config/system_conf の display_width/height、sim_up の照合、graphics-audio の画面の大きさ)。
  426x240・640x360 と同じく、設定で選べる大きさの 1 つにする。
- デスクトップ・ランチャー・エディタ (全画面を含む)・設定・転送・標準のデモのいくつかを開き、正方形の画面で崩れる所
  (はみ出し・重なり・横長を前提にした配置) を直す。直し方は「画面の大きさから計算する」形にし、426x240・640x360 の見た目を変えない
  (`rake regress`・`regress:screens` が通ること)。
- fullscreen_hires (高解像度の全画面アプリ) を 480x480 でどうするかは、見たうえで案を report に書く (決めるのはユーザ)。

## (b) 実機の機種 COREP4X

- `FMRB_HW_TARGET=COREP4X` を足す: fmrb_hw_defines.cmake、fmrb_pin_assign.h、sdkconfig.defaults.corep4x、区画 (P4 の共通を使えるなら共通)、
  system_conf_corep4x.toml (480x480)、ビルドとインストーラの機種の一覧 (rake・device.rake・tools)。
- 画面: ST7102 の MIPI-DSI 2 レーン 480x480 (初期化の命令の列は M5GFX・M5CoreP4X-UserDemo から)。IO 拡張 (M5IOE1) と電源の IC (M5PM1、
  StickS3 で書いたものがある) で画面の電源・リセット・バックライトを入れる。
- タッチ: CST3530 (I2C)。Modern のタッチの経路 (Tab5 の GT911 と同じ入口) に載せる。
- 音・SD・USB ホスト・WiFi は C1・C2。ただし起動を止めないこと (無いものは無いとして先へ進む)。
- 回路図・M5Unified・M5GFX・M5CoreP4X-UserDemo のソースで、I2C のアドレスとピンを確かめる。

## 実機の扱い

- CoreP4X は家のサーバ (USB ホスト PC) の USB に挿してある。**同じ VID:PID (303a:1001) の Tab5 も挿してある**。焼く・シリアルを開く前に、
  対象が CoreP4X であることを busid で必ず確かめる (Tab5 を焼かない)。CoreP4X は 2026-12-09 18:33 に挿した方。
  local モード (`fmrb_remote_usb.rb local <busid>`) と BUSID= で選ぶ。busid・IP・機械の名前を文書やコミットに書かない。
- ユーザがこれから ESP32-C6 の拡張を付ける。その間は電源が切れたり挿し直されたりする。実機がいなくなったら少し待ち、戻らなければ止まって返す。
- 元の M5Stack のファームは控えずに焼いてよい (ユーザ決定)。
- 書き込みモードに入らないときは、電源ボタンの長押し (USB をつないだまま、緑の LED が点滅) が要る。それはユーザの作業なので止まって返す。

## 確認

- (a): `rake regress`・`rake regress:screens` (426x240・640x360 の見た目が変わらない)。480x480 の sim の画面を撮って report に載せる
  (scratchpad、または USB ホスト PC の共有。リポジトリに画像を入れない)。
- (b): 実機のブートログに `Guru|abort` が無い、M1| の内蔵 RAM の値、デスクトップが出る (画面はユーザに目視を頼む形で、
  report に「何が見えるはずか」を書く)、タッチの座標がログで取れる。
- `rake regress:size FIRMWARE_ONLY=1 ONLY=naryav3,tab5` で、既存の機種の内蔵 RAM が増えていない。

## 止まる条件

- ユーザの作業が要る (ボタン、目視、C6 の取り付け待ちが長い)。
- 正方形の画面のために、既存の機種の見た目や操作を変える必要が出た (仕様の変更)。
- 範囲の外の大きな変更が要る (描画の合成の作りを変える、など)。

## report/c0.md に書くこと

経過、確かめたピン・アドレス、撤回した仮説、計測値 (内蔵 RAM・flash・起動時間)、480x480 で直した所と残した所、fullscreen_hires の案、残件。
