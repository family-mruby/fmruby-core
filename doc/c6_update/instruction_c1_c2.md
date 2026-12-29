# 指示書 C1・C2: esp-hosted 2.12.13 と、P4-Nano の C6 の更新

> 状態: 計画済 | 更新: 2026-12-29 | P4 側の 2.x を 2.12.13 に上げ、P4-Nano の C6 (2.12.1) を端末の中のファイルから 2.12.13 へ更新する。先に、普段の組の Tab5 (1.x) が今までどおりかを見る

正は [plan.md](plan.md)。前の更新の記録は [../wifi_latency/report/c6_trial.md](../wifi_latency/report/c6_trial.md)、
バージョンの表示は [../wifi_latency/report/c6_version_notice.md](../wifi_latency/report/c6_version_notice.md)。

## 0. Tab5 の確認 (C6 は書き換えない)

バージョンの問い合わせを Bluetooth の初期化より前に移した変更が、1.x の C6 と 1.x の P4 側の組で効くかを見る。
いつものビルドで **app だけ**を焼く (storage・/home は書かない。区画が今と同じことを先に確認する)。

- WiFi がつながる。Bluetooth は、今の設定で入なら始まる。設定は変えない。
- 「情報」と「ネットワーク」に、1.x のバージョンか「不明」が出る。知らせのダイアログは出ない。`Guru`・`abort` が 0 件。

悪ければ直す前に報告する。

## C1. P4 側を 2.12.13 に

- `main/idf_component.yml` の 2 の行、`dependencies.hosted2.lock`、注釈。組み合わせる `esp_wifi_remote` のバージョンは、2.12.13 の求める条件と
  M5Stack・Espressif の例から決め、上げない理由か上げる理由を書く。1 の行と、ほかの lock は変えない。
- `c6_link.c`・`ble_task.c`・`c6_update.c` が使う内部の関数の形が変わっていないか、差分を読む。
- C6 が 2.12.1 のままの P4-Nano (CoreP4X と同じ組) で、WiFi、Bluetooth の入と切、知らせが出ないこと、ping 60 回の中央値。
- CoreP4X のビルドが通ること (実機は無い)。

## C2. C6 の更新

- C6 用のファイルは plan.md の第一候補 (ESPHome の配る 2.12.13)。SHA-256 を照合した写しを使う。リポジトリには入れない。
- 更新の元を、HTTP の本文だけでなく**端末の中のファイル**にもする (`/usr/share` の下・`/tmp`・`/mnt/sd`)。ファイルは少しずつ読み、丸ごと内蔵 RAM に載せない。
- 書く前の確認を C に置く: イメージの頭 (ESP32-C6・大きさ・アプリの名前とバージョン)、全体の SHA-256。違えば書かずに理由を返す。
  今の C6 と同じバージョンなら、強制の指定が無い限り書かない。
- 失敗の経路は、書く前の確認 (壊れたファイル・別のチップのファイル) だけ実機で見る。送信の途中で切る試験はしない。
- 更新は 1 回だけ。storage に置いたファイルから行う。更新の後、読み直したバージョンが 2.12.13。WiFi、Bluetooth の入と切、ping 60 回。
- 進み具合を読める口 (画面は C3 で作る) を用意する。送っている間、画面と入力が止まらない。
- 終わったら、置いたファイルを消す。

更新の入口は今までどおり `FMRB_C6_UPDATE=1` のビルドだけに入れる。ふだんのビルドに入れるのは C3。

## 止まる条件

- C6 が応答しなくなった (何度も書き直さず、状態を控えて報告する)。Tab5 の無線が今までどおりでない。
- sdkconfig・submodule の変更が要る。内蔵 RAM が増える。計画の決定を変える必要が出た。

## 終わりに

- `rake regress` を 1 回。`regress:size` の `FIRMWARE_ONLY=1` は `FMRB_HOSTED2=1` の NARYAv4 の分だけ、上げる前後の差。基準は更新しない。
- `c6_link.h` の冒頭の注釈は、無い関数 (`c6_link_check`) を指している。`c6_link_up` に直す。
- `report/c1_c2.md` (測った値、見立てと違った点、未確認)、plan.md、`rake docs:index`。コミットは develop に機能と文書を分けて。push しない。
- P4-Nano は、更新の口の無い `FMRB_HOSTED2=1` のファームを入れ、WiFi を確認して電源を切る。
- 公開する物に IP・ノード名・bus id・WiFi 名・MAC・手元のパスを書かない。用語は「版」でなく「バージョン」。
