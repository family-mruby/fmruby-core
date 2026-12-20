# N10 の指示書: mqtt を mruby-task の上で動かす

## 前提

- report/n7.md: mqtt 0.7.0 は sim で connect・送受信・TLS まで通った。足りないのは `Thread.new` (受信のスレッド) だけで、試しのアプリは
  on_update で `receive_packet` と `keep_alive!` を回して代わりにした。compat の Thread (lib/gems/picoruby-cruby-compat の 12_thread_ext.rb) は
  1 本のスレッドの形で、Thread.new を持たない (走らない Thread.new は黙って誤動作するので置かない、という決まり)
- plan.md「N7 の後の決定」(ユーザ): mruby-task の上に Thread の層を挟む方向。アプリの VM には mruby-task があり、アプリの枠組み
  (picoruby-fmrb-app の main_loop の Task.pass) と shell (Task.new) が使っている
- 条件: 受信のスレッドの読みが VM ごと止めない (読める物が無ければ Task.pass する)

## やること

1. **Thread の層** (compat、Task がある VM のときだけ): `Thread.new` / `Thread.start` を Task で走らせる。`join` (timeout つき)・`value`・
   `alive?`・`kill`・`raise` (mqtt は読み手のスレッドから親へ `raise` する)・`Thread.current` がタスクごとに別の物・`report_on_exception`・
   `abort_on_exception`。`Mutex` と `Queue`/`SizedQueue` の待ちは Task.pass で譲る (今の「空の pop は ThreadError」は、ほかのスレッドが
   ある VM では待つ形に)。CRuby と違う所 (協調で切り替わる、優先度) は短くコメントに
2. **待つ読み**: socket (TCP・SSL) の読み (`read`・`readpartial`・`getbyte`・`gets`・`IO.select`) が、読める物が無いとき VM 全体を止めず、
   タスクに譲る。主のタスク (アプリの on_update を回す方) が待つときも、ほかのタスクが進むこと。どこで譲るか (compat か socket の binding か)
   は読んで決め、report に理由を
3. mqtt を試しのアプリ (flash/app/test/gem_mqtt_probe) で、**手を入れない本物の使い方** (`MQTT::Client.connect` → `subscribe` →
   `get` のブロック、別に `publish`) で動かす。アプリの描画は止まらない
4. **見つけた不具合**: ファーム内蔵の chat (flash/app/modern/chat/stamps.rb) が `/app/usr` だけを見て、SD に入れたスタンプのパックが出ない
   (report/n9c.md の残件)。N9b の置き場の API で両方を見る形に直す (from_core で運ぶ形と合わせる)
5. 動いたら、mqtt を公式の一覧に載せる準備: fmruby-web の web/gems.json に mqtt の版と sha256 を足し (tools/fmrb_sd_gems.rb はそこにある gem
   しか扱わない)、family-mruby-apps の作業木で gems/ に置いて registry を作り直す (N6b と同じ形、.mrb は版ごと)。mqtt は MIT

## 確認

- `rake regress` (lib を直したら `rake clean`、build:linux は `FMRB_HW_TARGET=TAB5`)。fmruby-web は `rake build:host` と `rake test:rack`・
  `test:gems` (compat の変更が fmruby-web の VM に効くため)
- sim: 手元の mosquitto (docker、終わったら止める) に、3 の形で 3 通受ける・送る・keep-alive が 60 s 続く・切れたら例外が親に届く。その間アプリの
  描画が止まらない (sim_screenshot を 2 枚、時刻の表示か何かが進んでいる)。shell と、Thread を使わない既存のアプリは今までどおり
  (`rake regress:screens` を 1 回)
- 公式の一覧に載せる準備まで: apps の `rake` (ruby:3.2 のコンテナでもコミットの後に 1 回)、sim で `gem install mqtt` が通る
- `rake regress:size` (内蔵 RAM ±0)

## 止まる条件

- mruby-task の上流 (picoruby・mruby) を大きく変える必要が出たとき、既存のアプリの動きが変わるとき、利用者から見た動きの選び方が要るとき。
  report/n10.md に書いて返す

## 作業の決まり

- fmruby-core の本体 checkout (develop)、fmruby-web の本体 checkout、family-mruby-apps の作業木 (場所は親が依頼文で渡す)。push しない。
  `rake clean_all` はしない。実機は使わない
- コメントは ASCII、PC 固有の値 (手元のパス・IP) を文書にもコミットにも書かない。コミットはファイル名を指定し、規約どおり、リポジトリごとに分ける
- 見つけた不具合は直し、別のコミットにして report に書く (利用者から見た動きが変わる直し方なら止まる)
- report: report/n10.md
