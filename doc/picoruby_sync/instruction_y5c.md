# Y5c の指示: gem を入れた版を Retro と P4-Nano の実機で確かめる

> 状態: 完了 | 更新: 2026-12-09 | report/y5c.md。 Y5b の版 (feature/picoruby-sync の先頭) を NARYAv3・NARYAv4 に焼き、起動・checkpoint・gem・Fiber・Retro の 532 KB の区画を確かめる

計画は plan.md、直前の段は report/y5b.md (7 章の残件)、実機の手順は instruction_y4b.md・y4f.md の「実機」と report/y4b.md・y5.md。

## やること

1. feature/picoruby-sync の先頭の開発のビルドを、NARYAv3 (Retro、WiFi が無いので `flash:keep_home_serial`) と NARYAv4
   (P4-Nano、`flash:app_sync`) に焼く。P4-Nano は電源が入っていて、ユーザが使い終わっている (自由に使ってよいと言われた)。
2. 確かめる:
   - 起動 (crash の印 0、`rake regress:boot BOARD=..` を前の y4b の値と比べる。基準は 2.1.0 の時代なので合否は見ない)
   - `rake regress:checkpoint BOARD=naryav4` (Retro は WiFi が無いので流せない)
   - y5b の 42 項目の gem の確かめを両方の実機で (一時的な試験のアプリ、コミットしない)
   - Task の中の Fiber の 3 つの再現を両方の実機で
   - Retro の 532 KB の区画: Board Tour で VM を開いた直後・コンパイル直後・実行中の使用率 (y5 の rec の値と比べる)、
     PSRAM のヒープの空き (アプリを 3 つ開いた最小の時点)
   - 速さ (vm_methods_bench) と JSON.parse を y4b の値と比べる (1 回ずつでよい)
3. 終わったら、両方に feature/picoruby-sync の先頭の版を残し、試験のアプリを消し、capture を止め、2 台を lend して
   ポートの電源を落とす。

## 触ってよい範囲・注意

- 実機は NARYAv3 と NARYAv4 だけ。Tab5 は使わない。WROVER は焼かない。
- /home の控えは ~/asterism_keys/devices/ に残す (消さない)。秘密は表示しない。CH34x は 115200。シリアルの不調はまず電源の入れ直し。
- MCP の flash は esp32p4 が 2 台あると板を選べないので、P4-Nano は `BUSID=` 付きの rake で焼く (y4b)。
- WSL 側に usbip-client が無いという警告が出ている (tools/remote_usb/setup_wsl.sh が要るかもしれない。sudo が要るなら止まる)。
  local モード (USB ホスト PC の上で焼く・capture する) で済むなら、それで進める。
- コミットは feature/picoruby-sync に report だけ (と、残す価値のある試験のアプリ)。push はしない。実在の値は書かない。

## 書くもの

- `doc/picoruby_sync/report/y5c.md`: 機種ごとの結果の表、y4b・y5 との比べ、残件。

## 止まる条件

- 起動しない・クラッシュが続く (前の版に焼き戻してから)、/home の控え・書き戻しの失敗、Retro の区画が 7 割を超える、
  sudo・ボタン・初めての usbipd bind が要る。
