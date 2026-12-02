# LAN の USB ホスト PC に挿したボードを WSL から使う

ボードを開発の PC ではなく LAN の Linux 機 (以下 USB ホスト PC) の USB ハブに挿しておき、
WSL から usbip で借りて `/dev/ttyACM*`・`/dev/ttyUSB*` として使う。ハブのポートごとの
電源を USB ホスト PC の uhubctl で切り替えられるので、実機の電源を入れ直す
(rst:0x1 POWERON) ところまで手を触れずにできる。

道具は `tools/fmrb_remote_usb.rb`、rake は `rake remote:*` (rakelib/remote_usb.rake)。

## 最初に 1 回

1. USB ホスト PC (Linux、systemd): `sudo sh setup_host.sh <lan>/24 [ユーザ]`
   - 要るパッケージ: linux-tools・uhubctl・rsync・ruby・python3-venv。
   - `usbip bind`・`unbind` だけをパスワードなしの sudo で許し (ローカルと貸し出しの切り替え)、
     dialout に入れる (ローカルのボードの口)。udev はローカルのボードを貸し出さない。
   - usbip-host を起動時に読み、usbipd を systemd のサービスにする。
   - udev で CH343 (1a86:55d3)・CH340 (1a86:7523)・ESP32 の USB Serial/JTAG
     (303a:1001) を挿すたびに貸し出す (bind)。電源を入れ直した後も自動で戻る。
   - uhubctl を root なしで使えるようにする (Realtek のハブ 0bda 用の udev 規則と
     plugdev。別のハブは `HUB_VID=xxxx`)。一度ログインし直す。
   - TCP 3240 を LAN からだけ通す (firewalld か ufw のうち動いている方)。
2. WSL: `sudo sh setup_wsl.sh [ユーザ]`
   - `/usr/local/sbin/usbip-client` と、その `attach`・`detach`・`port` と
     `modprobe vhci-hcd` だけをパスワードなしの sudo で許す。
3. WSL から USB ホスト PC へ鍵で ssh できるようにし (rsync も使う) (ssh の alias でよい)、
   `fmruby-core/.env` (この PC の設定。git に入らない) に書く:
   ```
   USB_HOST=<ssh の alias かアドレス>
   ```
   usbip はその alias を `ssh -G` で引いたアドレスにつなぐ。git に入っている既定の
   `config/build.env` には書かない。
4. ボードをローカルで使うなら、WSL で `ruby tools/fmrb_remote_usb.rb setup` (sudo 不要)。

## 使い方

```
ruby tools/fmrb_remote_usb.rb list      # 貸し出し中 (空き) と、この WSL に attach 済み
ruby tools/fmrb_remote_usb.rb status    # 上に加えて、ポートの電源の状態 (uhubctl)
ruby tools/fmrb_remote_usb.rb attach [busid|vid:pid]
ruby tools/fmrb_remote_usb.rb detach [busid|vid:pid]
ruby tools/fmrb_remote_usb.rb power off|on|cycle [busid] [--wait 秒]
```

- 選び方: 指定があればそれ、無ければ貸し出しが 1 台ならそれ、複数なら `VIDPID`
  (`.env`、無ければ `config/build.env`) に合うもの (合うものは全部 attach する)。
- **NARYA v3 の S3 と WROVER は、どちらも同じ CH340 (`1a86:7523`) に見える**。両方を
  USB でつないでいると両方を attach し、`/dev/ttyUSB0`・`/dev/ttyUSB1` のどちらが
  どちらかは決まらない。片方だけ使うときは busid で指定する (`attach <busid>`、
  `rake attach BUSID=...`)。焼く前に口の先のチップを確かめる (esptool の
  "Chip is ESP32-S3" か "ESP32-D0WD..."。core の像は WROVER では、graphics-audio の像は
  S3 では起動しない)。どの busid がどちらかは、片方の電源を `power off` して
  `list` から消えた方で分かる。
- `power cycle`: attach 済みなら detach → off → 待つ (既定 3 秒) → on → 貸し出しに
  戻るのを待つ (最大 15 秒) → attach → シリアルのデバイスが出るのを待つ。
  `on` も貸し出しを待って attach まで行う。
- busid `a-b.c.d` はハブ `a-b.c` のポート `d`。uhubctl は USB3 側の対のハブも一緒に切る。
- **off の間も USB ホスト PC のカーネルはデバイスを一覧に残すことがある**。lsusb や sysfs を
  電源が切れた証拠にしない (VBUS は実際に落ちている)。
- capture (MCP の serial_start ほか) がポートを開いたまま cycle するとそのポートは消える。
  先に止め、後で開き直す。MCP の `board_power` は止めてから cycle する (開き直しはしない)。
- 電源を入れてから attach まで 2〜5 秒かかるが、CH343 の P4-Nano では、cycle の直後に
  `--no-reset` で開いた capture に ROM バナー (`rst:0x1 (POWERON)`) から残っていた。

## 書き込みとシリアルを USB ホスト PC で行う (ボードごとの「ローカル」)

usbip 越しの CH340 は遅く、長い転送が化ける (esptool の read_flash は 460800 でも
115200 でも失敗し、書き込みは 115200 でだけ通り 6〜7 MB の app に 5〜6 分)。USB ホスト PC
の上で直接なら 921600 で 1 MB を 13.7 秒で読め、中身も一致する。そこで、ボードごとに
次のどちらかを選ぶ。

| モード | ボードの居場所 | 書き込み・シリアル |
|---|---|---|
| 貸し出し (lent) | usbip-host に bind、WSL が attach | 従来どおり WSL の `/dev/tty*` |
| ローカル (local) | USB ホスト PC の `/dev/ttyUSB*`・`ttyACM*` | USB ホスト PC の上で esptool・capture |

```
ruby tools/fmrb_remote_usb.rb setup          # 最初に 1 回 (sudo 不要): 道具を送り、esptool の venv を作る
ruby tools/fmrb_remote_usb.rb local <busid>  # ローカルにする (WSL に attach 中なら detach、unbind、チップを調べて記録)
ruby tools/fmrb_remote_usb.rb lend <busid>   # 貸し出しに戻す
ruby tools/fmrb_remote_usb.rb list           # 最後に「local on the host」としてローカルのボードとチップ
ruby tools/fmrb_remote_usb.rb flash [busid] [--build DIR] [--app-only] [--baud B]
ruby tools/fmrb_remote_usb.rb capture start|stop|status [busid] [--reset] [--baud B]
ruby tools/fmrb_remote_usb.rb log [busid] [--tail N]
ruby tools/fmrb_remote_usb.rb run <busid> [--push FILE|DIR]... -- CMD...
ruby tools/fmrb_remote_usb.rb pull <REL> <LOCAL_DIR>   # run が work/ に残した物を取ってくる
ruby tools/fmrb_remote_usb.rb work-rm <REL>            # それを USB ホスト PC から消す (鍵の入った退避は残さない)
```

- USB ホスト PC 側の半分は `tools/remote_usb/fmrb_usbhost.rb` (Ruby の標準ライブラリだけ)。
  呼ぶたびに rsync で `~/.cache/fmrb-usbhost/bin/` へ送り (変わっていなければ送らない)、ssh で動かす。
  capture は WSL と同じ `tools/fmrb_serial_capture.py` (ルートのリポジトリ) をそこで動かす。
- esptool は USB ホスト PC の venv (`~/.cache/fmrb-usbhost/venv`、`esptool>=4.8,<5`)。
  ビルドの像 (ESP-IDF v5.5.4) と同じ 4 系で、flasher_args.json の引数がそのまま通る。
  docker の像 (数 GB) を USB ホスト PC に置かずに済み、起動も 1 秒かからない。
- ローカルのボードの一覧は USB ホスト PC の `~/.config/fmrb-usbhost/local` (busid とチップ)。
  udev の規則 (setup_host.sh) はここにあるボードを挿し直し・電源の入れ直しで貸し出さない。
  規則が古いままでも、`power on`・`cycle` の後に道具が unbind し直す。
- **書き込み**: `rake flash`・`rake flash:app` (と、それを使う `flash:keep_home`・`flash:app_sync`)
  は、`USB_HOST` があり、`BUSID=` のボードか build/ のチップ (flasher_args.json) に合う
  ローカルのボードが 1 つあれば、そこで焼く。要る物だけ (flasher_args.json と、全部なら
  bootloader・パーティション表・app・storage、app だけなら app) を
  `~/.cache/fmrb-usbhost/boards/<busid>/image/` へ rsync し、921600 → 460800 → 115200 の順に
  試す (`REMOTE_FLASH_BAUD=` で始めを下げる。`FLASH_BAUD` は WSL の口用で、ここでは見ない)。
  `PORT=` を付けたら必ず WSL の口。graphics-audio の `rake flash` も同じ (WROVER のチップ esp32)。
- **チップの取り違え**: S3 と WROVER は同じ CH340。ローカルにするときに `esptool chip_id` で
  チップを記録し、像のチップと違うボードは選ばず、記録と違えば焼く前に断る。esptool にも
  `--chip` を渡すので、記録が無くても違うチップには書かない。
- **シリアル**: capture は USB ホスト PC で開きっぱなし (`--reset` で RTS のリセットから、
  無しは `--no-reset`)。書き込みと `run` はその間 capture を止め、終わったら `--no-reset` で
  開き直す。ログは `~/.cache/fmrb-usbhost/boards/<busid>/` の `current.log` (今の区切り) と
  `capture.log` (前までの区切り)。WSL からは `log`、MCP の serial_log は rsync で写して読む。
- **run**: USB ホスト PC の上で、そのボードの口を使う道具を動かす (シリアルのファイル転送など)。
  `{port}`・`{python}` (venv の python、pyserial 入り)・`{esptool}` を置き換え、環境変数
  `FMRB_PORT`・`FMRB_PYTHON` も渡す。`--push` のファイルは `~/.cache/fmrb-usbhost/work/` へ送り、
  そこで動かす。結果は `pull` で取ってくる。シリアルのファイル転送
  (ルートの `tools/fmrb_serial_fs.rb`、1 ファイルで標準ライブラリと stty だけ) なら
  `run <busid> --push ../tools/fmrb_serial_fs.rb -- ruby fmrb_serial_fs.rb -p {port} backup bk`
  → `pull bk <dir>`。例 (パーティション表を読む):
  `run <busid> -- '{esptool} --chip esp32s3 -p {port} -b 921600 read_flash 0x8000 0x1000 pt.bin'`
- **電源**: ローカルのボードの `power off`・`cycle` は、USB ホスト PC の capture を止めてから
  切る。`on`・`cycle` の後は attach せず、ローカルの口が出るのを待つ (capture は開き直さない)。
- 実測 (2026-12-02、NARYA v3 の S3、app 6.9 MB): app だけの書き込みが 921600 で 70 秒
  (像の転送 0.6 秒、esptool 67.5 秒)。usbip 越しの 115200 では 5〜6 分。

rake からは `rake remote:local BUSID=`・`remote:lend BUSID=`・`remote:log [BUSID=] [TAIL=]` も。

rake からは `rake remote:list`・`remote:attach`・`remote:detach`・`remote:power_cycle`
(`BUSID=`、`WAIT=`)。`USB_HOST` があれば `rake attach`・`rake detach` もこちらを通る
(無ければ従来の Windows の usbipd)。

## うまくいかないとき

- `no answer ... on TCP 3240`: USB ホスト PC が落ちているか、ファイアウォールが 3240 を捨てている。
- `refused TCP 3240`: usbipd が動いていない (`systemctl status usbipd`)。
- `sudo -n ... is not allowed`: WSL 側の setup_wsl.sh がまだ。
- `lends no board`: 挿さっていない、電源が切れている (`power on`)、ほかの PC が借りている。
  USB ホスト PC で `usbip list -l`。
