# M5Stack CoreP4X を Modern の仲間に足す

> 状態: 進行中 | 更新: 2026-12-10 | C0〜C3 済。develop に取り込み (リリースはまだ)。次のリリースで Web Installer から焼ける (installer とサイトは作業ブランチ feature/corep4x を、リリースのときに main へ)。残り: SD の抜き差しの検出の向き、マイク、Asterism

## 目的

M5Stack CoreP4X を Family mruby の Modern の機種に加える。画面は 480x480 の正方形をそのまま (1 倍で) 使う。

## 機器の要点 (M5Stack の資料、2026-12-09)

- ESP32-P4NRW32X (Stamp-P4X)、400 MHz、flash 16 MB、PSRAM 32 MB。
- 画面 2.64 インチ 480x480、ST7102、MIPI-DSI 2 レーン。リセット・電源・バックライトは IO 拡張 (M5IOE1) の先。
- タッチ CST3530 (5 点)。I2C は LPG9 (SCL) / LPG11 (SDA)。タッチ・コーデック・6 軸センサ・RTC・電源の IC・IO 拡張が同じ線に乗る見込み。
- 音: ES8311 (再生) + AW8737A (1 W)、ES7210 (マイク 2 つ)。I2S は LPG2/3/4/5/6。アンプと音の電源は IO 拡張の先。
- USB: USB-C (書き込み・シリアル。USB_PHY_SEL の eFuse で GPIO26/27)、USB-C ホスト (GPIO24/25)、USB-A ホスト。ホストの 5V は IO 拡張の先。
- microSD は SPI (CS G50、MOSI LPG7、MISO LPG8、SCK LPG10)、電源と挿抜は IO 拡張の先。
- 網: 有線 LAN (IP101GRI)。WiFi は別売りの ESP32-C6 の拡張 (SDIO)。
- そのほか: 6 軸センサ LSM6DS3TR-C、RTC RX8130CE、電源の IC M5PM1 (StickS3 と同じ)、赤外線、電源ボタンだけ (ボタンは無い)。
- 回路図: CoreP4X と Stamp-P4X の回路図 (M5Stack の資料のページから)。M5Unified・M5GFX・M5CoreP4X-UserDemo のソースも当たる。

## 方針 (2026-12-09 ユーザ決定)

- **Modern の仲間**として足す (`FMRB_HW_TARGET=COREP4X`、`FMRB_HW_MODERN`)。P4 の部分 (描画の合成・PPA・USB ホスト・音・WiFi) は Tab5・NARYAv4 のものを使う。
- **画面は 480x480 をそのまま使う**。Modern の画面の大きさの 1 つとして 480x480 を足す (426x240・640x360 と並ぶ)。
  デスクトップとアプリが正方形の画面で崩れないようにする。
- **網は ESP32-C6 の拡張の WiFi** (Tab5 と同じしくみ)。Bluetooth (BLE) も C6 越しに使えるか C2 で確かめる (2026-12-09 ユーザ。C6 の拡張は取り付け済み)。有線 LAN は範囲外 (後で考える)。
- 元の M5Stack のファームは控えずに焼く (M5Stack が公開している)。

## 段

| 段 | 内容 | 受け入れ |
|---|---|---|
| C0 | (a) sim (Modern) を 480x480 で立て、デスクトップと標準のアプリの崩れを直す。(b) 実機の機種 COREP4X を足し、起動・画面・タッチまで | sim の 480x480 でデスクトップ・ランチャー・エディタ・設定が崩れない。実機でデスクトップが出てタッチで操作でき、ブートログに crash が無い |
| C1 | 音 (ES8311 + アンプ)、microSD、USB ホスト (キーボード・マウス)、電源の IC (電池の状態)、RTC | 音が鳴る (ユーザが耳で)、SD に読み書き、USB キーボードで入力 |
| C2 | C6 の WiFi と Bluetooth (BLE)、遠隔操作 (tab5_* の道具が使えるか)、Asterism | WiFi につながり、遠隔操作で画面を撮りアプリを起動できる。Tab5 と同じく C6 越しの BLE (NimBLE、esp_hosted) が動き、BLE の経路 (debugd など) が使える |
| C3 | 回帰の道具 (regress:boot の基準、480x480 の描画の場面)、インストーラ・リリース・サイト | 道具が通り、インストーラから焼ける |

## C0 の後に決めたこと (2026-12-09 ユーザ)

- **C6 の esp-hosted**: CoreP4X のときだけ esp-hosted を 2.x に上げ (C6 の拡張は 2.12.1 で届く)、既存の機種 (Tab5・NARYAv4 の 1.4.0) の構成はそのままにする。
  C6 は焼かない。
  - C2 で入れた作り: main/idf_component.yml の `matches` を環境変数 `FMRB_ESP_HOSTED_LINE` で分け (1: esp_hosted 1.4.0 + esp_wifi_remote 0.8.5、
    2: 2.12.1 + 1.4.0)、最上位の CMakeLists.txt が `FMRB_HW_TARGET` から線を決めて、線 2 はロックを dependencies.hosted2.lock に分ける
    (理由は report/c2.md 2 章)。
- **fullscreen_hires**: CoreP4X では切り替えず、どのアプリにも 480x480 を渡す (今の動き)。
- **CPU の周波数**: v3 系のチップは IDF v5.5.4 で 360 MHz を選べず 400 MHz で動く。NARYAv4 の設定の 360 の表記を実際に合わせて 400 に直した (起動ログで 400 MHz を確認)。

## C2 の後に決めたこと (2026-12-09 ユーザ)

- sdkconfig.defaults.corep4x (この企画で作った CoreP4X 用) と、sdkconfig.defaults.naryav4 の周波数の表記の直しは、受け入れる
  (プロジェクトの決まりでは sdkconfig.defaults は提案する扱い。この 2 つはユーザが確認した)。
- Asterism には今はつながない (後で)。
- 遠隔操作の道具 (tab5_*) が、同じ網に Modern の端末が何台もあるときに既定の fmruby.local で別の端末に当たる件は、道具を直す
  (機種・端末の名前で選べるようにする)。
- タッチの遅れの見分け (なでて止める試し) は、C2 のファームのまま、ユーザが試してから進める。

## C1 で分かったこと (2026-12-09)

- タッチ: M5GFX (LovyanGFX) ももともと読むたびに D00002AB を返していた。違いは読む時機だけなので、INT の立ち下がりで読み、
  INT が Low のままなら続けて読む形にした (CoreP4X だけ)。前後の比較はユーザのなでる試しで (report/c1.md 2 章)。
- USB-C のホスト口 (P4 の全速の USB) は IDF v5.5 では USB-A (高速) と同時に使えない (USB ホストの root port が 1 つ)。
  USB-A だけを使う。
- microSD のスロットの電源は表示が入れるので、カードは表示が上がった後に載せる (`FMRB_SD_MOUNT_LATE`)。

## C3 と親の確認 (2026-12-10)

- 回帰の道具・リリースの CI・Web Installer・サイトに CoreP4X を足した (report/c3.md)。installer とサイトは
  それぞれの作業ブランチ `feature/corep4x` にあり、**次のリリースのときに main へ入れる** (installer はタグより先、
  doc/release.md)。リリースの CI の退避のスクリプトが font_ja.bin を写していなかったのも直した。
- regress:boot の基準: 5 回の calibrate から (targets.rb の serial の値は実機で通った)。
- microSD: カードを入れると起動をくり返した。起動直後の漢字辞書の確認が、スタックの小さい main タスクの上で SD に
  stat し、IDF の FAT の stat が中で snprintf (約 1.3 KB) を使うため (辞書が無くても)。どの機種でも同じ経路なので、
  main タスクのファイルの呼び出しを hw_proxy (6 KB の常駐タスク) に回す直しにした (fix(hal)、report/c3.md の追記)。
  直した後、200 KB の書き込み・読み戻し (MD5 一致)・削除が通った。
- 電池: このユーザの CoreP4X には電池が無い。メニューバーに電池の表示は出ない (おかしな値も出ない)。

## 範囲外

- 有線 LAN、カメラ (MIPI-CSI)、赤外線、6 軸センサのアプリ向けの API (必要になったら)。

## 未確定事項

- 480x480 で「高解像度の全画面アプリ」(fullscreen_hires) をどう扱うか (案は report/c0.md 6 章。推奨は切り替えずに 480x480 を渡す今の動き)。
- タッチの「遅れて滑らかについてくる」の元: P4 の側 (読み出し 0.6 ms・間隔 34 ms・経路) ではないと測れた。CST3530 のならしか報告の溜めかを、指でなでた記録で見分ける (report/c2.md 8 章)。C1 で INT で読む形にした。読み方で縮むか (溜め) 縮まないか (ならし) を、同じ試しで見る (report/c1.md 2 章)。
- Asterism: CoreP4X の端末の証明書を出すか (ユーザ)。
- NARYA v4 の sdkconfig.defaults も 360 MHz と書くが、v3.x のチップでは 400 MHz で動いているはず (report/c0.md 3 章)。
- 実機の P4 のチップのリビジョンと、今の IDF の設定がそのまま使えるか (C0 で確かめる)。
  - M5Stack の見本 (M5CoreP4X-UserDemo) は **ESP-IDF 6.1.0** で作り、`CONFIG_ESP32P4_REV_MIN_300=y` (v3.0 以上)。
    よってチップは v3.x の見込みで、NARYAv4 (P4-Nano、v3.1、IDF v5.5.4 で動いている) と同じ側。Tab5 (v1.0) とは焼いたものを共用できない。
  - Family mruby は IDF v5.5.4 のまま進める (IDF6 への移行は別の計画で未着手)。CoreP4X に要るもの (ST7102・CST3530 の駆動、400 MHz) が
    IDF6 にしか無い場合は、C0 の report に書いて判断を仰ぐ。CPU の周波数は今の 360 MHz (見本は 400 MHz)。
