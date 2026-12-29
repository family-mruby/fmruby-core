# 無線チップ (C6) の更新と、起動しなくなったときの戻し方

> 状態: 完了 | 更新: 2026-12-29 | Tab5 と P4-Nano (NARYAv4) の無線チップ ESP32-C6 を esp-hosted 2.12.13 に更新する手順 (画面・SD カード)、開発者向けの storage のイメージの作り方、C6 が起動しなくなったときの戻し方。経緯は doc/c6_update/

## 1. 更新が要る端末

ESP32-P4 の端末の WiFi と Bluetooth は、別のチップ (ESP32-C6) が受け持つ。P4 側と C6 側のファームウェアの系統 (1.x と 2.x) が
違うと、どちらも使えない。

| Family mruby | 合う C6 |
|---|---|
| Tab5 の 3.8.0 まで | 1.x |
| Tab5 の 3.8.0 より後 | 2.x |

- 工場出荷時の状態の Tab5 と、3.8.0 以前の Family mruby で使ってきた Tab5 の C6 は 1.x。3.8.0 より後の Family mruby を使うには、C6 の更新が要る。更新は一度行えばよい。
- 今のバージョンは、画面の「ネットワーク」と About (`C6 Ver`) に出る。
- **更新した後に 3.8.0 以前の Family mruby に戻すと、WiFi と Bluetooth は使えない。** C6 を 1.x に戻す機能は用意していない。

## 2. 画面から更新する (Web Installer の「C6 の更新付き」)

1. Web Installer の Tab5 の欄で「C6 の更新付き」を書き込む。端末の中のファイル (/home) は消える。
2. 起動すると「無線チップ (C6) のバージョンが古い」という通知が出る。「更新」を押す。閉じた後は、「ネットワーク」の「C6 を更新」から始める。
3. 確認の画面で「更新」を押す。約 20 秒かかる。**途中で電源を切らない。** 更新中は USB での給電を勧める。
4. 端末が自分で再起動し、「C6 を更新しました。」と出る。

付いてきたファイル (約 1.2 MB) は、P4 と C6 の系統が合っていれば、起動時に自動で消える (更新の直後は、WiFi がつながってから)。
同じフォルダ `/usr/share/c6` のライセンスの文 (`LICENSE`・`NOTICES.txt`・`SOURCE.txt`、約 70 KB) は残る。

## 3. SD カードから更新する

端末の中のファイルを消したくないとき、「更新なし」を書き込んだ後で C6 が古いと分かったときに使う。

1. [配布元のリリース](https://github.com/esphome/esp-hosted-firmware/releases/tag/v2.12.13) から `network_adapter_esp32c6.bin` を取る。
   大きさは 1,240,368 バイト、SHA-256 は `09e4ed4ff648444ad045c1d934825af407648f58898586ce9f4275e53fdb23f6`。
2. SD カードに `c6` フォルダを作り、`esp32c6-hosted.bin` という名前で置く (`c6/esp32c6-hosted.bin`)。
3. SD カードを端末に入れて起動し、2 章の 2 から進む。SD カードのファイルは自動では消えない。

## 4. 更新できないとき

- 途中で送信が切れたときや、書く前の確認 (壊れたファイル・別のチップ用のファイル) で止まったときは、C6 は元のファームウェアで起動する。画面に理由が出る。もう一度やり直す。
- 「無線チップ (C6) が応答しません。」と出るときは、端末の電源を入れ直す。何度入れ直しても同じなら、5 章へ。

## 5. C6 が起動しなくなったとき

端末の画面と SD カードの更新は使えない。USB シリアル変換器をつないで、C6 に直接書き込む。

- Tab5: [M5Stack の手順](https://docs.m5stack.com/en/guide/restore_factory/m5tab5_c6_wifi)。基板にある C6 用の書き込み端子に
  USB シリアル変換器をつなぎ、M5Burner で M5Stack の配る WiFi モジュールのファームウェアを書く。つなぎ方は手順の図を見る。
- 戻した後の C6 は 1.x と見込まれる。3.8.0 より後の Family mruby では、2 章か 3 章の更新をもう一度行う。
- この戻し方は、手元では試していない。

## 6. 開発者向け: 「C6 の更新付き」の storage のイメージ

```
FMRB_HW_TARGET=TAB5 rake build:esp32                    # P4-Nano は FMRB_HW_TARGET=NARYAv4 FMRB_HOSTED2=1
rake c6:storage                                         # build/storage_c6.bin
```

- C6 用のファイルの取得先・大きさ・SHA-256 は `config/c6_firmware.yml` の 1 か所で決める。取った物は `tmp/c6_firmware/` に置いて使い回す。違えば止まる。
- 中身は `build/storage_root` に `/usr/share/c6` の 3 つを足した物。`build/storage.bin` と `build/storage_root` には触らない。
- 作ったイメージを読み戻し、全部のファイルを照合して空きを出す。空きが 1 MB を切ると止まる。`flash_local/` の中身もイメージに入るので、
  大きいと止まることがある。
- 書くときは、`storage.bin` の代わりに同じアドレス (道具が出す) へ書く。/home は消える。`rake flash` は更新なしのイメージを書く。
  手元の端末の C6 だけを更新するときは、3 章の SD カードを使える。
- リリースでは直下のリポジトリの CI がこの命令を呼び、Web Installer の `fmruby-core-tab5-c6` に置く。
