# シリアルでファイルを読み書きする (/home を flash の前後で保つ)

> 状態: 完了 | 更新: 2026-12-03 | 動いているファームとシリアルの線でファイルを読み書きする。`rake flash:keep_home_serial` は /home だけをこれで退避・書き戻す。シリアルは持ち主の線なので鍵・WiFi のパスワードも含めて全部読める (WiFi・BLE の決まりは変えない)。S0〜S2 と S5 (USB ホスト PC・MCP の flash) 済、次は S3 (S3 実機の確認)。3.2.0 に入れる

## 1. 目的

- 全部を焼く flash は storage の区画を消す。storage は LittleFS 1 つで、/home (利用者の物) とシステムのファイルが
  同じ区画にある (S3 は 8 MB)。/home を別の区画に分けると /home の大きさに上限ができるので採らない (ユーザ 2026-12-02)。
- 今の `rake flash:keep_home_serial` は esptool の read_flash で 8 MB の区画を丸ごと読み、/home を抜き出して新しい像に
  混ぜて書く。USB の線を LAN 越し (usbip) に借りると stub の読み出しが壊れ、ROM の読み出しは 8 MB に約 25 分かかる。
  WiFi の退避 (`tools/fmrb_rd_fs.rb backup`) は WiFi が要り、リリースのビルドは鍵を渡さない。
- **決定 (ユーザ 2026-12-02)**: 動いているファームに、シリアルでファイルを読み書きする口を足す。keep_home_serial は
  /home のファイルだけをこれで退避し、flash の後に書き戻す。**シリアルでは鍵 (wifi.toml・Asterism の鍵) も含めて
  全部読み書きできる。物理的につないでいる者が持ち主**。HTTP・BLE の遠隔の決まり (doc/remote_guard) は変えない。
- 速さ (ユーザ 2026-12-02): 数百 KB の /home の退避が数分かかるのは不可。1 分を十分に切る。

## 2. 調べたこと (S0)

- **シリアルの受信を読んでいるものは無かった**。コンソール (S3・P4 とも UART0、S3 は USB-Serial-JTAG にも副で出す) は
  ログの出力だけで、stdin を読むタスク・esp_console・REPL は無い。debugd は BLE (sim は TCP)。よって新しく足す。
- ログは `fmrb_log_port_idf.c` が stdout の FILE ロックの中で 1 行ずつ書く。こちらの行も同じロックの中で 1 行ずつ
  書けば、行の途中に混ざらない。ROM の printf (早い時期・パニック) だけはロックを通らないので、行ごとの検査で落とす。
- app_main のタスクは起動を終えると 100 秒ごとに起きるだけで遊んでいる (S3 は 3.5 KB のスタック)。ここで受信の
  FIFO を覗けば、待ち受けにタスクも内蔵 RAM も要らない。ファイルの読み書き (LittleFS) は BLE のファイル転送で 5.3 KB の
  スタックを使った実績があり、3.5 KB では足りないので、やりとりの間だけタスクを作る。
- WiFi の退避の置き場: `~/asterism_keys/devices/<機種>-<MAC 下 3 バイト>/home_backup_<時刻>/` に `home/` と
  `manifest.json` (complete・board・host・entries)、ディレクトリ 700・ファイル 600。シリアルの道具も同じ形で書き、
  どちらの道具でもどちらの退避を書き戻せる。

## 3. 方針

### 線の上の形 (版 1)

- 1 行 1 つ。こちらの行は必ず `@f` / `@F` で始まり、それ以外の行 (ログ) は読み飛ばす。

```
PC  → 端末   @fs <seq> <cmd> [引数] #<crc32>      命令。末尾の CRC は " #" より前の全部の CRC-32 (zlib と同じ)
PC  → 端末   @fd <base64>                         write の中身 (1 行 576 バイト)
端末 → PC    @FD <seq> <base64>                   答えの中身 (list・read。1 行 512 バイト)
端末 → PC    @FS <seq> OK|ERR [欄] #<crc32>       答え。中身のある答えは長さと中身全体の CRC-32 を持つ
端末 → PC    @FS 0 ERR line #<crc32>              壊れた命令が届いた (PC はすぐ送り直す)
```

- パスは %XX で書く (空白・制御文字・`%`・非 ASCII)。絶対パスだけ、`..` の段は拒む。
- 命令: `hello` (版・機種・名前・ファームの版) / `ping` / `baud <速さ>` / `list <path>` / `read <path> <off> <len>`
  (最大 64 KB) / `md5 <path>` / `mkdir <path>` / `del <path>` / `df <path>` / `wopen <path>` /
  `write <off> <len> <crc>` + 中身 (最大 8 KB) / `wclose <size> <crc>` / `reboot` / `bye`。
- 書き込みは `<path>.part` に書き、`wclose` で**flash に載った中身を読み直して** 大きさと CRC が合ったときだけ
  元の名前に置き換える。漢字の辞書のように開きっぱなしのファイルは devctl と同じく先に手放させる。
- **どの命令も繰り返してよい** (read は位置指定、write は位置指定で穴を作らない、del は 2 回目の noent を成功と見る)。
  答えが壊れた・来ないときは PC が同じ命令を送り直す (8 回まで)。read の大きさは失敗すると半分 (4 KB まで) に
  縮め、成功すると戻す。

### 速さ

- 既定は 115200。PC は `baud 921600` を頼み、端末は答えを今の速さで出し切ってから切り替える。新しい速さで良い命令が
  2.5 秒来なければ端末は元に戻り、PC も戻って次の速さ (460800、230400) を試す。どれも通らなければ 115200 のまま。
  やりとりが終わると (bye・1 分無言) 端末は必ず元の速さに戻る。
- 速さに頼らず、確かさは行ごとの CRC と送り直しで持つ (usbip ではどの速さでも化けた)。
- 速い速さで命令が 5 秒来なければ、端末はやりとりの途中でも 115200 に戻る (ログ
  `serial_fs: no command for 5 s at the faster speed: back to 115200 baud`)。PC も速い速さで 3 回答えが無ければ
  115200 に戻って続ける。やりとりは命令が 15 秒来なければ終わる (`serial_fs: session end (<理由>) at <速さ>; back to 115200`)。
- **線の不調はまず USB の電源の入れ直し** (ユーザ 2026-12-02)。NARYA v3 (CH340) では、全部焼いた後の RTS のリセットの
  後、PC が送った行が 2〜3 行遅れて届き、電源を入れ直すまで直らなかった (S3 は EN で戻るが、変換チップは戻らない)。
  USB ホスト PC の keep_home_serial は、焼いた後に電源を入れ直し、起動が落ち着く (ログが 2 秒止む、最長 40 秒) のを
  待って書き戻す。シリアルの段が失敗したら、電源を入れ直して 115200 でもう 1 度だけ試す。

### 端末の側 (main/drivers/serial_fs/)

- `serial_fs_proto.c`: 線の形と命令。ポートを持たない素の C で、host の試験がそのまま動かす。
- `serial_fs_esp32.c`: コンソールの UART (CONFIG_ESP_CONSOLE_UART)。app_main のタスクが 100 ms ごとに受信の FIFO を
  ドライバなしで覗き、正しい hello が来たらやりとりのタスクを作る。やりとりの間だけ UART のドライバを入れ、
  stdout をドライバへ向ける (行を書く間はセマフォで眠り、FIFO を回って待たない)。終わればドライバを外し、
  元の速さ・元の stdout に戻す。
- ESP32 の全ビルドに入る (リリースも)。sim・ネイティブ版・ブラウザ版には無い (コンソールの線が無い)。

| 何 | どこ | 大きさ | いつ |
|---|---|---|---|
| 待ち受けの行 (線ごと) | 内蔵 .bss | 約 130 B (UART と USB の 2 本と hello の写し) | いつも |
| やりとりのタスクのスタック | 内蔵 | 6 KB | やりとりの間だけ |
| UART ドライバの受信リング / USB-Serial-JTAG の受信 2 KB・送信 1 KB | 内蔵 | 4 KB / 3 KB | やりとりの間だけ |
| やりとりの状態 (行・中身・パス) | システムのプール (PSRAM) | 約 11.5 KB | やりとりの間だけ |

- 優先度 4 (BLE のファイル転送と同じ)。アプリ (2〜3) が回り続けても受信リングがあふれない。
- やりとりの終わりに `serial_fs: session end: stack free N of 6144 bytes` をログに出す。実機で測って 6 KB を確かめる。

### PC の側

- `tools/fmrb_serial_fs.rb` (fmruby-core。CI の host 試験が読むので、ルートのリポジトリから移した): 1 ファイル、Ruby の標準ライブラリと stty だけ。info・ls・get・put・
  del・mkdir・md5・df・pull・push・backup・restore・reboot。ポートは DTR/RTS を同時に下げて開く (S3 の自動リセットの
  回路は動かない)。Tab5 のように開くとリセットされる端末でも、起きて hello に答えるまで待つ (`--wait`)。
- `rake flash:keep_home_serial`: 退避 → 全部を焼く → 起動を待って書き戻す → 再起動。`BACKUP=dir` は退避を飛ばして
  その退避を書き戻す。`STORAGE_ONLY=1` は storage だけを焼く。`READ_FLASH=1` は旧い方法 (3.2.0 より前のファーム用。
  新しい口が無いので答えない)。USB ホスト PC に置いた端末 (local) は、道具をホスト PC で動かす (6 章)。
- MCP の flash の `keep_home`: `keep_home_via` が auto (既定) なら、USB ホスト PC の端末・WiFi で答える端末が無い・
  新しい像の /etc/wifi.toml で WiFi が上がらない、のどれかでシリアルの方法 (`rake flash:keep_home_serial`) を使う。
  `wifi` / `serial` で固定もできる。
- 秘密の中身は画面に出さない (backup・restore はパスと大きさだけ)。

## 4. スコープ

- 対象: コンソールが UART の端末 (NARYA v3 の S3 は CH340、P4-Nano は CH343) と、チップの USB (USB-Serial-JTAG) が
  コンソールか副のコンソールの端末 (Tab5・AtomS3R・StickS3。3.2.0 に入れる、ユーザ 2026-12-02)。両方ある端末
  (Tab5・P4-Nano) は両方で待ち受け、hello が来た線でやりとりする。
- USB-Serial-JTAG: 待ち受けは受信の FIFO をドライバなしで覗く。やりとりの間だけ usb_serial_jtag のドライバ
  (受信 2 KB・送信 1 KB の内蔵) を入れて stdout をそちらへ向ける。速さは無い (USB の速さ) ので hello は `baud=0`・
  `line=usb` を返し、PC は速さを頼まない (頼んでも断る)。端末が再起動すると USB から一度消えるので、PC の道具は
  ポートを開き直す。
- S3 で USB ホスト (キーボード) を持つ NARYA v3 は USB-Serial-JTAG で待ち受けない (S3 の USB の PHY は 1 つで、
  キーボードのポートが使う)。
- 入れないもの: シェル・REPL・アプリの起動 (WiFi の devctl の役目)。

## 5. 受け入れ条件

- host の試験 `rake serial_fs:test` (`rake test` に入る): 端末側の C を pty 越しに PC の道具で動かし、両方向の
  ファイル (バイナリ・空・妙な名前・秘密のファイル)、木、/home の退避と書き戻し (WiFi の退避と同じ形・モード)、
  途中で止まった退避の続き、拒否 (`..`・相対パス・親の無い put)、**バイトを化かしログを挟む線**、**通らない速さからの
  戻り** が通る。
- S3 実機 (S3 の段): app-only で新しいファームを焼き、/home を退避 → 全部を焼く → 書き戻し → 再起動で WiFi の設定と
  鍵が戻る。速さの記録 (400 KB の /home の目安: 921600 で約 10 秒、115200 で約 55 秒)。
  やりとりのスタックの最悪値。

## 6. USB ホスト PC での実行

端末は LAN の USB ホスト PC につながっている (tools/remote_usb)。usbip 越しは化けて遅いので、道具はホスト PC の上で
ローカルのポートに対して動かす。必要なもの:

- ホスト PC に **ruby** (標準ライブラリだけ。json・zlib・digest・fileutils) と **stty** (coreutils)。gem は要らない。
- `tools/fmrb_serial_fs.rb` 1 ファイルを送って `ruby fmrb_serial_fs.rb -p /dev/ttyUSB0 <命令>` を ssh で流す。
  ポートを持つ capture は先に止め、終わったら戻す (排他)。
- 退避は置き場を引数で渡す (`backup <dir>`。既定の `~/asterism_keys/` はホスト PC には無い)。終わったら dir ごと
  この PC の `~/asterism_keys/devices/<機種>-<MAC>/` へ持ち帰り、ホスト PC の写しは消す (鍵が入っている)。書き戻しは
  逆に dir を送って `restore <dir>` (書き終えると端末を再起動する。動いているデスクトップが古い /home の設定で上書きしないため。`--no-reboot` で止める)。
- 出力の取り決め: backup の最後の行は `backup=<dir>`。終了コードは 0 成功・1 端末が断った/転送の失敗・3 端末が
  答えない (旧いファーム・ポートの取り違え・ほかのプログラムがポートを持っている)。`info` は `board=`・`host=`
  (`fmruby-<MAC 下 3 バイト>`)・`fw=`・`baud=` を 1 行ずつ出す。
- keep_home の順: `backup <dir>` → (ホスト PC で) 全部を焼く → `restore <dir> --wait 90` (起動を待ち、書き戻して再起動する)。
- `rake flash:keep_home_serial` はこれを `tools/fmrb_remote_usb.rb` の run・pull・work-rm で行う (USB_HOST があり、
  build の chip の端末が local のとき。BUSID= で選ぶ)。退避は host の作業場所に作って
  `~/asterism_keys/devices/<機種>-<MAC>/home_backup_serial_<時刻>/` へ持ち帰り、host の写しは失敗しても消す。
  書き戻しでも送った写しを最後に消す。

## 7. 段

| 段 | 中身 | 状態 |
|---|---|---|
| S0 | 調べる・計画 | 済 (2026-12-02) |
| S1 | 端末の側 (線の形・UART の口) | 済 (2026-12-02)。S3 の構成で xtensa の構文の確認まで、実機は S3 |
| S2 | PC の道具・rake・host の試験 | 済 (2026-12-02) |
| S3 | S3 実機: 初回は app-only で焼いて退避 → 全部焼く → 書き戻し。速さとスタックを測る | 済 (2026-12-02)。退避 347 KB・18 ファイルが 921600 で 5.8 秒、スタックの空き最小 3,992 B / 6 KB。USB ホスト PC で keep_home_serial を通しで (退避 7 s・焼き 121 s・電源の入れ直しと書き戻しと再起動 6 s)。全部焼いた後は CH340 の詰まりで答えないことがあり、焼いた後に電源を入れ直す段を入れた (report/s3_s4.md) |
| S4 | USB-Serial-JTAG の端末 (Tab5・AtomS3R・StickS3) | 済 (2026-12-02)。Tab5 の実機で info と退避 (353 KB を 1.3 s、名前は WiFi の MAC から)。Tab5 の書き戻しと AtomS3R・StickS3 の実機は未確認 (doc/device_check_backlog へ) |
| S5 | USB ホスト PC での実行 (rake)・MCP の flash の keep_home をシリアルに倒す | 済 (2026-12-02)。host の道具は別の係 (b1494cb5) |

## 8. 未確定

(埋まった) USB-Serial-JTAG の線では、答えを UART に回さずドライバへ直接書く (Tab5 で 42.5 s → 1.3 s、33fc2ce4)。
完了 (2026-12-03): 3.2.0 で公開。実機で未確認の残りは doc/device_check_backlog に移した。
