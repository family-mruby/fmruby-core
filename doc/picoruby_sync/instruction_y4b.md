# Y4b の指示: Retro と P4-Nano の実機で確かめる

> 状態: 完了 | 更新: 2026-12-08 | report/y4b.md。 NARYAv3 (Retro、S3) と NARYAv4 (P4-Nano) に feature/picoruby-sync の開発のビルドを焼き、起動・checkpoint・速さ・メモリを develop の版と比べる

計画は plan.md、直前の段は report/y4a.md・y4c.md・y4d.md (Y4b に回したもの)。実機の扱いはルートの CLAUDE.md
「実機の検証」と fmruby-core/tools/remote_usb/README.md。

## 使う実機

- USB ホスト PC (家のサーバ) にある 2 台: **NARYAv3 (S3)** と **NARYAv4 (P4-Nano)**。`ruby tools/fmrb_remote_usb.rb status` で
  busid を見る。P4-Nano のポートは電源が切れているので、`fmrb_remote_usb.rb power on <busid>` で入れてから
  `local` にする。
- **ほかの実機 (Tab5 ほか) は使わない**。
- 焼くときは /home を残す: 区画が変わらない 2 機種なので `rake flash:app_sync` (ファームだけ焼き、storage は WiFi で差分)。
  app_sync が区画やフォントの違いで止まったら、`flash:keep_home_serial` を使う。/home の控えは道具が
  ~/asterism_keys/devices/ に作る。秘密 (wifi.toml・鍵) の中身は表示しない。
- CH34x のボード (S3) の書き込みは 115200 から (「CH34x の書き込みは最初から 115200」)。シリアルの不調は
  まず USB の電源の入れ直し。
- graphics-audio (WROVER) は変わっていないので焼かない。

## やること

1. **前の値を測る (今入っているファームで)**: 焼く前に、それぞれの実機の今の版を記録し (develop か 3.4.0 なら
   それを develop 側の値とする。違えば develop の開発のビルドを先に焼く)、次を測る:
   - 起動のログの要約 (`rake regress:boot BOARD=<機種> FLASH=0`)
   - 速さの台本: y4a.md 4 章の so_lists・JSON 風の台本を試験のアプリにして、実機で数回 (時間)。メソッドキャッシュの
     前後を比べる材料
   - JSON: 日本語を含む約 10 KB の JSON の `JSON.parse` (P4。Retro でも測れれば)
   - アプリごとの VM プール (周期のダンプの `fmrb_app:` の行、または FmrbApp.ps の mem_used) を、決まったアプリ
     (デスクトップ・Kamon・FlappyDemo ほか、regress:run と同じもの) で
2. **焼く**: feature/picoruby-sync の開発のビルド (NARYAv3・NARYAv4) を app_sync で焼く。
3. **後の値を測る**: 1 と同じものを測る。加えて:
   - `rake regress:boot BOARD=<機種>` (crash の印 0、M1| の内蔵 RAM の行を前と比べる)
   - `rake regress:checkpoint BOARD=<機種>` (実機の場面。P4 で。Retro で動くなら Retro も)
   - `rand`・`Random`・`shuffle` が動くこと、再起動の後に `rand` の並びが変わること (y4d.md の種の直し)
   - 時間の区切り (FreeRTOS の tick と新しい vm.c): Task の試験 (task_turns など) が実機で進むこと
   - Fiber を Task の中で使う一時的な試験 (doc/reference/mruby_task_fiber.md の 3 つのうち実機で流せるもの)。
     Family mruby の gembox には mruby-fiber が無いので、流せなければ「Y5 で入れたら流す」と書く
4. 終わったら試験のアプリを消し (`tests clean` など)、シリアルの capture を止め、2 台を `lend` してポートの電源を
   落とす (ユーザの決まり「使わなくなったら電源を落とす」)。

## 触ってよい範囲

- 実機は上の 2 台だけ。fmruby-core の feature/picoruby-sync (試験のアプリ・台本を残す価値があれば
  flash/app/test に、道具の直し、report)。develop にはコミットしない。
- fmruby-graphics-audio・上流の写しは触らない。sdkconfig は編集禁止。

## 書くもの

- `doc/picoruby_sync/report/y4b.md`: 機種ごとの前と後の表 (起動の要約・内蔵 RAM・VM プール・速さ・JSON)、
  regress:boot・regress:checkpoint の結果、rand・tick・Fiber の確かめ、踏んだ罠、残件 (リリースへ)。
- コミットは feature/picoruby-sync に。規約は fmruby-core/CLAUDE.md。push はしない。実在の値 (IP・機械の名前・
  busid・MAC) は書かない。

## 止まる条件

- 焼いた後に起動しない・クラッシュが続く (ログを残して、develop の版に焼き戻してから止まる)。
- /home の控えや書き戻しが失敗したとき (控えは消さない)。
- 速さやメモリが develop より大きく悪いとき (表にして返す)。
- 実機のボタン・sudo・初めての usbipd bind が要るとき。
