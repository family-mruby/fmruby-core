# Y4f の指示: Retro の VM の基礎の増えを調べて減らす

> 状態: 完了 | 更新: 2026-12-08 | report/y4f.md。 ユーザ決定「VM の基礎を調べて減らす」。Retro の小さい区画 (512,000 B) で mruby の VM が開いた直後 62% → 67% (+24 KB)、実行中 73% (report/y4b.md 7 章の 1)

計画は plan.md、測定は report/y4a.md (sim の内訳: オブジェクト +234 個 (Proc +159、Env +60 ほか)、picoruby-json +3.5 KB、
picoruby-uri +2 KB、mrb_state +568 B)、report/y4b.md (Retro の実機の値)、report/y4d.md (メソッドキャッシュ +1,280 B)。

## やること

1. **内訳を Retro の実機で測る**。sim は 64 ビットで GC のページの大きさも違う (sim 1024、ESP32 128) ので、数字は実機で取る。
   - develop と branch で、mruby の VM を開いた直後 (アプリの本体を走らせる前) の VM プールの使用量と、その内訳:
     生きているオブジェクトの種類ごとの数 (ObjectSpace.count_objects ほか)、GC のページ数、mrb_state の大きさ、
     gem ごとの初期化の分 (gem の init の前後で数える仕組みが要るなら、計測用の一時的な道具を作ってよい。コミットしない)。
   - y4b.md の board_tour (startup_app にするとシリアルのログだけで測れる) を使ってよい。
   - 32 ビットのホストのビルド (mruby-checkpoint の 32 ビットのビルドなど) で同じ内訳が取れるなら、実機の前の見当に使ってよい。
2. **動きを変えずに減らせるものを減らす**。例 (確かめてから):
   - 新しい mruby で増えた組み込みの Proc・Env (mrblib の作り方、メソッドを proc でなく C で定義できるもの、
     起動時に作って捨てられるもの)
   - gem の初期化で作るが使われるまで要らないもの (遅らせられるもの)
   - picoruby-fmrb-core-ext と新しい mruby の重なり (同じメソッドを二度定義していないか)
   - 上書きが要る直しは lib/upstream に、理由と「上流が直したら外す」を書く。上流に出せる形なら report に書く。
3. **選択が要るものは入れずに表にする**: gem を Retro だけ外す、メソッドキャッシュを Retro だけ小さくする、区画の大きさを変える、
   など利用者から見た動きや性能が変わるもの。
4. 確認:
   - Retro の実機で、直した後の VM を開いた直後と実行中の使用量 (y4b と同じ測り方、develop・直す前・直した後の表)
   - `rake regress`、`rake regress:run` (基準は更新しない)、`rake regress:checkpoint WEB=0`
   - 内蔵 RAM が増えないこと (`regress:size FIRMWARE_ONLY=1` で NARYAv3)

## 実機

- **NARYAv3 (S3) だけ**。USB ホスト PC の busid は `ruby tools/fmrb_remote_usb.rb status` で見る。ポートの電源が切れているので
  入れてから使い、終わったら lend して電源を落とす。WiFi の設定が無いので、焼くのは `flash:keep_home_serial`
  (/home の控えは ~/asterism_keys/devices/。秘密は表示しない)。CH34x は 115200 から。シリアルの不調はまず電源の入れ直し。
- ほかの実機 (Tab5・P4-Nano) は使わない。graphics-audio (WROVER) は焼かない。
- 終わったら実機には feature/picoruby-sync の最後の版を入れておく。試験のアプリは消す。

## 触ってよい範囲

- fmruby-core の feature/picoruby-sync: lib/upstream、lib/gems (重なりの整理と、動きを変えない遅らせ)、rakelib、
  doc/picoruby_sync。develop にはコミットしない。
- fmruby-graphics-audio・上流の写しは触らない。sdkconfig は編集禁止。

## 書くもの

- `doc/picoruby_sync/report/y4f.md`: Retro の実機の内訳の表 (develop と branch)、減らしたものと量、残った増えと、選択が要る手の表
  (それぞれ背景・選択肢・推奨)、確認の結果。
- コミットは feature/picoruby-sync に。push はしない。実在の値 (IP・機械の名前・busid・MAC) は書かない。

## 止まる条件

- 減らすのに利用者から見た動きや性能を変える必要があるとき (表にして返す)。
- 内蔵 RAM が増えるとき。実機が起動しない・クラッシュが続くとき (前の版に焼き戻してから止まる)。
- /home の控え・書き戻しが失敗したとき (控えは消さない)。ボタン・sudo・初めての usbipd bind が要るとき。
