# LAN の USB ホスト PC に挿したボードを使う

ボードを開発の PC (WSL) ではなく、LAN の Linux 機 (以下 USB ホスト PC) の USB ハブに挿しておき、
開発の PC から書き込み・シリアルのログ・ポートの電源の切り替えを行う。

## 1. 2 つの使い方

ボードごとに、次のどちらかを選ぶ (busid で区別する)。

| 使い方 | ボードの居場所 | 書き込み・シリアル | 向いているとき |
|---|---|---|---|
| **ローカル (local)** (普段はこちら) | USB ホスト PC の `/dev/ttyUSB*`・`ttyACM*` | USB ホスト PC の上で esptool・capture を動かし、開発の PC から ssh で操作する | 書き込み・ログ・`/home` の控え。速く、化けない |
| 貸し出し (lent) | usbip で WSL に貸す | WSL の `/dev/tty*` として、従来の道具をそのまま使う | WSL の上でしか動かない道具を、口に直接つなぎたいとき |

usbip 越しの CH340 は遅く、長い転送が化ける (esptool の読み出しは 460800 でも 115200 でも失敗し、
書き込みは 115200 でだけ通る)。ローカルなら 921600 で書け、読み出しも化けない (7 章の実測)。

## 2. 準備 (最初に 1 回)

### 2.1 USB ホスト PC

1. パッケージを入れる。
   ```
   sudo apt-get install -y linux-tools-generic hwdata uhubctl rsync ruby python3-venv
   ```
2. 開発の PC から設定の台本を送り、USB ホスト PC で sudo で流す。
   ```
   # 開発の PC (fmruby-core の中) で
   scp tools/remote_usb/setup_host.sh <host>:setup_host.sh
   # USB ホスト PC で
   sudo sh ~/setup_host.sh <lan>/24 <ユーザ>
   ```
   台本がすること:
   - usbipd を systemd のサービスにし、usbip-host を起動時に読む。
   - udev で CH343 (1a86:55d3)・CH340 (1a86:7523)・ESP32 の USB Serial/JTAG (303a:1001) を、
     挿すたびに貸し出しの対象にする。ただし、ローカルに決めたボードは貸し出さない。
   - `usbip bind`・`unbind` だけを、パスワードなしの sudo で許す (ローカルと貸し出しの切り替え用)。
   - 利用者を dialout (ローカルのボードの口) と plugdev (ハブの電源) に入れる。
     uhubctl を root なしで使えるようにする (Realtek のハブ 0bda 用の udev 規則。別のハブは
     `HUB_VID=xxxx`)。
   - TCP 3240 を LAN からだけ通す (firewalld か ufw のうち動いている方)。
3. 一度ログインし直す (グループを効かせるため。ssh なら入り直すだけ)。

### 2.2 開発の PC (WSL)

1. USB ホスト PC へ鍵で ssh できるようにする (ssh の alias でよい。rsync も使う)。
2. `fmruby-core/.env` (この PC だけの設定。git に入らない) に書く。git に入る
   `config/build.env` には書かない。
   ```
   USB_HOST=<ssh の alias かアドレス>
   ```
3. 道具を USB ホスト PC に送り、esptool の venv を作る (sudo 不要)。
   ```
   ruby tools/fmrb_remote_usb.rb setup
   ```
4. 貸し出し (lent) も使うなら、WSL で `sudo sh tools/remote_usb/setup_wsl.sh [ユーザ]`。
   `/usr/local/sbin/usbip-client` と、その `attach`・`detach`・`port` と
   `modprobe vhci-hcd` だけを、パスワードなしの sudo で許す。

### 2.3 ハブ

- ハブに AC アダプタをつなぐ (ボードの電源を USB から取るため)。
- **ポートごとの物理のボタンは、押し込んだ (入りの) 状態にしておく**。押されていないと、
  ソフトウェアから電源を切り替えられない。
- uhubctl が電源を切り替えられるハブ (per-port power switching) を使う。ROSONWAY RSH-A10 で
  VBUS が落ちることを確かめてある。

## 3. ボードを決める

```
ruby tools/fmrb_remote_usb.rb list               # ボードの一覧 (ローカル・貸し出し中・この WSL に attach 済み)
ruby tools/fmrb_remote_usb.rb local <busid>      # ローカルにする (チップを調べて記録する)
ruby tools/fmrb_remote_usb.rb lend <busid>       # 貸し出しに戻す
```

- busid `a-b.c.d` はハブ `a-b.c` のポート `d`。
- **NARYA v3 の S3 と WROVER は、どちらも同じ CH340 (`1a86:7523`) に見える**。ローカルにするときに
  チップ (esp32s3 / esp32) を記録し、像と違うチップのボードには書かない。どの busid がどちらかは、
  片方の電源を `power off` して、`list` から消えた方で分かる。
- AtomS3R と Tab5 も、どちらも `303a:1001` に見える。busid で区別する。

## 4. 普段の使い方 (ローカル)

`.env` に `USB_HOST` があり、ボードがローカルなら、いつもの道具がそのまま USB ホスト PC の上で動く。

| やること | コマンド |
|---|---|
| 書き込み | `rake flash`・`rake flash:app` (`flash:app_sync` も)。MCP の `flash` も同じ |
| シリアルのログ | MCP の `serial_start`・`serial_log`・`serial_stop`、または `ruby tools/fmrb_remote_usb.rb log [busid] [--tail N]` |
| 電源 | `ruby tools/fmrb_remote_usb.rb power off\|on\|cycle [busid]`、MCP の `board_power` |
| `/home` と `/app/usr` を残して全部焼く | `rake flash:keep_home_serial` (5 章) |
| 実機の回帰の道具 | `rake regress:boot BOARD=`・`regress:boot:calibrate`・`regress:checkpoint BOARD=` (doc/regression/usage.md 8 章・12 章)。`BUSID=` で選べる |

- 書き込みは、要る物 (flasher_args.json と、全部なら bootloader・パーティション表・app・storage、
  app だけなら app) を USB ホスト PC に rsync し、921600 → 460800 → 115200 の順に試す。始めの速さは
  `REMOTE_FLASH_BAUD=` で下げられる。ローカルのボードが複数あれば `BUSID=` で選ぶ。`PORT=` を付けたら
  必ず WSL の口を使う。graphics-audio の `rake flash` (WROVER) も同じ経路を通る。
- シリアルのログは、USB ホスト PC で開きっぱなしにする (`--reset` で RTS のリセットから、無しは
  `--no-reset`)。書き込みの間は止め、終わったら `--no-reset` で開き直す。
- 実機の回帰の道具は、この PC に VID:PID の合う口が無いとき、ローカルのボードから VID:PID とチップの合うものを
  使う。`regress:boot` は USB ホスト PC の上でリセット付きの capture を別に動かし (立っている capture は
  その間だけ止まり、終わるとリセットなしで続く)、`regress:checkpoint` の板の場面は立っている capture の
  ログを追いかける (止まっていればリセットなしで起こし、終わったら止める)。
- **シリアルが答えない・化けるなど、不可解なときは、まず `power cycle` を試す**。esptool のリセット
  (RTS) は ESP32 だけを戻し、USB とシリアルの変換チップは戻らない。
- 電源を切っている間も、USB ホスト PC のカーネルはデバイスを一覧に残すことがある。lsusb や sysfs を、
  電源が切れた証拠にしない (VBUS は実際に落ちている)。

## 5. `/home` と `/app/usr` を残して全部焼く (`keep_home_serial`)

```
rake flash:keep_home_serial [BUSID=<busid>]
```

1. シリアルで `/home` (鍵や `wifi.toml` も含む) と、ストアなどで入れたアプリの `/app/usr` を控える
   (`/app/usr` の `.` で始まる名前 = 途中で止まった入れ方の残りは控えない)。控えは開発の PC の
   `~/asterism_keys/devices/<機種>-<MAC 下 3 桁>/home_backup_serial_<時刻>/` に持ち帰り、
   USB ホスト PC の写しは消す。
2. 全部焼く。
3. ポートの電源を入れ直し、端末の起動が落ち着くのを待つ。
4. `/home` と `/app/usr` を書き戻し、端末を再起動する (デスクトップが書き戻した設定を読み直すため)。
   新しい像にも同じ名前のアプリがあるときは、端末の物の `app_version` が新しいときだけ端末の物にする
   (同じか古ければ像の物のまま)。アプリを書き戻したときは、ランチャーの一覧の控え
   (`/var/cache/launcher_index`) を消し、再起動で /app を読み直させる。

- シリアルのファイル転送は、端末の 3.2.0 からのファーム (doc/archive/serial_fs) で使える。それより古い
  ファームの端末は、区画まるごと読む方法 (`READ_FLASH=1`) を使う。この方法も `/home` と `/app/usr` を残す
  (読んだ像の `/app/usr` を控えの `app_usr/` に入れ、新しい像へ同じ決まりで入れる)。
- WiFi の keep_home (`rake flash:keep_home`・MCP の flash の WiFi の経路) と `tools/fmrb_rd_fs.rb` の
  backup/restore も同じ控えの形で `/home` と `/app/usr` を残す。
- `BACKUP=<dir>` で、控えを取らずにその控えを書き戻す。
- 手で使うときは、`tools/fmrb_serial_fs.rb` を USB ホスト PC で動かす:
  ```
  ruby tools/fmrb_remote_usb.rb run <busid> --push tools/fmrb_serial_fs.rb -- ruby fmrb_serial_fs.rb -p {port} info
  ruby tools/fmrb_remote_usb.rb run <busid> --push tools/fmrb_serial_fs.rb -- ruby fmrb_serial_fs.rb -p {port} backup bk
  ruby tools/fmrb_remote_usb.rb pull bk <手元のディレクトリ>
  ruby tools/fmrb_remote_usb.rb work-rm bk      # 鍵の入った写しを USB ホスト PC に残さない
  ```
  `restore` は書き終えると端末を再起動する (`--no-reboot` で止められる)。

## 6. 貸し出しの使い方 (lent)

```
ruby tools/fmrb_remote_usb.rb attach [busid|vid:pid]
ruby tools/fmrb_remote_usb.rb detach [busid|vid:pid]
ruby tools/fmrb_remote_usb.rb power off|on|cycle [busid] [--wait 秒]
```

- 選び方: 指定があればそれ、無ければ貸し出しが 1 台ならそれ、複数なら `VIDPID` (`.env`、無ければ
  `config/build.env`) に合うものを全部 attach する。S3 と WROVER を両方つないでいると両方を借り、
  `/dev/ttyUSB0`・`/dev/ttyUSB1` のどちらがどちらかは決まらない。片方だけなら busid で指定する。
- `power cycle`: attach 済みなら detach → off → 待つ (既定 3 秒) → on → 貸し出しに戻るのを待つ
  (最大 15 秒) → attach → シリアルのデバイスが出るのを待つ。
- シリアルのログ (MCP の serial_start ほか) が口を開いたまま cycle すると、その口は消える。先に止め、
  後で開き直す。MCP の `board_power` は止めてから切り替える (開き直しはしない)。
- `USB_HOST` があれば `rake attach`・`rake detach` もこちらを通る (無ければ Windows の usbipd)。

## 7. rake のタスク

| タスク | すること |
|---|---|
| `rake remote:list` | ボードの一覧 |
| `rake remote:local BUSID=`・`remote:lend BUSID=` | ローカル・貸し出しの切り替え |
| `rake remote:log [BUSID=] [TAIL=]` | ローカルのボードのログ |
| `rake remote:attach`・`remote:detach` | 貸し出しの attach・detach |
| `rake remote:power_cycle [BUSID=] [WAIT=]` | ポートの電源の入れ直し |

## 8. うまくいかないとき

| 出るもの | 見ること |
|---|---|
| シリアルが答えない・化ける | まず `power cycle`。次に、口を掴んでいるプロセスが無いか (USB ホスト PC で `fuser -v /dev/ttyUSB0`) |
| `no board answered ... firmware older than 3.2.0` | 端末のファームが古い (シリアルのファイル転送が無い)。`READ_FLASH=1` か、ファームだけ先に焼く |
| `no answer ... on TCP 3240` | USB ホスト PC が落ちているか、ファイアウォールが 3240 を捨てている |
| `refused TCP 3240` | usbipd が動いていない (`systemctl status usbipd`) |
| `sudo -n ... is not allowed` | WSL 側の setup_wsl.sh がまだ |
| `lends no board` | 挿さっていない、電源が切れている (`power on`)、ほかの PC が借りている、ローカルにしてある |

## 9. 仕組みと実測

- USB ホスト PC で動く側は `tools/remote_usb/fmrb_usbhost.rb` (Ruby の標準ライブラリだけ)。呼ぶたびに
  rsync で `~/.cache/fmrb-usbhost/bin/` へ送り (変わっていなければ送らない)、ssh で動かす。
  capture は開発の PC と同じ `tools/fmrb_serial_capture.py` (ルートのリポジトリ) を、そこで動かす。
- esptool は USB ホスト PC の venv (`~/.cache/fmrb-usbhost/venv`、`esptool>=4.8,<5`)。ビルドの像
  (ESP-IDF v5.5.4) と同じ 4 系で、flasher_args.json の引数がそのまま通る。docker の像 (数 GB) を
  USB ホスト PC に置かずに済み、起動も 1 秒かからない。
- ローカルのボードの一覧は、USB ホスト PC の `~/.config/fmrb-usbhost/local` (busid とチップ)。udev の
  規則はここにあるボードを貸し出さない。規則が古いままでも、`power on`・`cycle` の後に道具が
  unbind し直す。
- ログは USB ホスト PC の `~/.cache/fmrb-usbhost/boards/<busid>/` の `current.log` (今の区切り) と
  `capture.log` (前までの区切り)。MCP の serial_log は rsync で写して読む。
- 回帰の道具 (fmruby-core の `tools/regress/board_link.rb`) は、USB ホスト PC で動く側の 3 つを使う:
  `stream` (capture を別に動かし、バイト列を標準出力へ。立っている capture は止めて、後でリセットなしで
  起こし直す。口を開いているほかのプロセスがいれば断る)、`follow` (立っている capture の `current.log` を
  今の終わりから標準出力へ。capture が起こし直されたら新しい `current.log` を頭から)、`last-line`
  (`capture.log`・`current.log` で型に合う最後の行。実機の IP を探す)。`stream` と `follow` は、開発の PC が
  ssh の標準入力を閉じると終わる。
- `run` は、USB ホスト PC の上で、そのボードの口を使う道具を動かす。`{port}`・`{python}` (venv の
  python、pyserial 入り)・`{esptool}` を置き換え、環境変数 `FMRB_PORT`・`FMRB_PYTHON` も渡す。
  `--push` のファイルは `~/.cache/fmrb-usbhost/work/` へ送ってそこで動かし、結果は `pull` で取ってくる。
- 実測 (2026-12-02、NARYA v3 の S3、CH340)

  | 操作 | ローカル (921600) | usbip 越し (115200) |
  |---|---|---|
  | app だけの書き込み (6.9 MB) | 約 70 秒 | 5〜6 分 |
  | 全部の書き込み | 約 2 分 | — |
  | 1 MB の読み出し | 13.7 秒 | 460800・115200 とも化けて失敗 |
  | `/home` の控え (347 KB) | 5.8 秒 | — |
  | `keep_home_serial` の通し | 2 分 15 秒 | — |
