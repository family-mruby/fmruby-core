# 端末で Rack の Web アプリを配る (fmruby-web の R5)

> 状態: 進行中 | 更新: 2026-12-21 | N1〜N14 済 (gem を公式の一覧に、アプリの依存で自動インストール、アプリも SD 優先、置き場の API、mqtt を上流の mruby-task-thread の上で、ブラウザ版・ネイティブ版の VM もページで、ブラウザ版で gem と Web アプリ、SD に隠れたアプリの片付け・ストアの分割、ストアのボタンを役割ごとに、スレッドとソケットのつなぎを picoruby-fmrb-thread-io に)。残りは実機の SD の抜き差しの確認と TLS の mqtt。 Modern の端末で config.ru と public/ のまとまりを配り、同じ LAN のブラウザで開けるようにする。まず sim で作り、実機はユーザが戻ってから

## 目的

fmruby-web で、本物の rack・WEBrick・Sinatra がブラウザの擬似サーバで動くようになった (fmruby-web の doc/report/r1〜r3)。
同じ config.ru を、Family mruby の端末で本物の Web サーバとして動かす。看板は「端末の Web アプリを、ブラウザで作って試して、
そのまま端末へ」(fmruby-web の doc/plan.md、2026-12-19 ユーザ)。

## 方針

- **小さな config.ru から始める** (2026-12-19 ユーザ「その進め方で」): Rack の取り決め (`call(env)` と `[status, headers, body]`、
  run・use・map) だけの小さな層で、今の VM プール (Modern 1〜2 MB) で動くもの。本物の rack・Sinatra を端末に載せるのは、
  doc/vm_mem_pages (VM のメモリを 1 MB のページで配る) が入ってから
- **サーバ**: picoruby-socket の TCPServer の上に、要求を読んで Rack の env に直し、config.ru に渡す小さな HTTP サーバを Ruby で書く。
  要求は 1 つずつ (VM が 1 本)。本物の WEBrick の待ち受けは端末のソケットの待ち方と合わない見込み (fmruby-web の report/r0.md) なので、
  使わない
- **ソースは 1 つ**: Rack の層 (env の組み立て、Builder の小さな版) は、fmruby-web と写しを作らずに使う置き方を決める
  (fmruby-web の report/r1.md の残り: RackApp の env の組み立ては FmrbWeb に頼っていない)
- **アプリとして動く**: config.ru と public/ のまとまりを 1 つのアプリとして起動し、待ち受けを続ける。ポートは遠隔操作の
  HTTP サーバ (main/drivers/remote_desktop) と分ける (例 8080)。止めるとソケットを閉じる
- **対象**: Modern (Tab5・P4-Nano・CoreP4X) と sim・ネイティブ版 (どれも picoruby-socket がある)。Retro とブラウザ版は対象外
  (Retro はネットワークの gem が限られ、ブラウザ版にはソケットが無い)

- **アプリの形** (2026-12-19 ユーザ決定): config.ru と public/ を入れたフォルダに、今と同じ .app.toml を置き、
  `rack = "config.ru"` のような項目で Web アプリだと示す。ランチャーに並び、起動すると待ち受けを始め、画面には URL と要求のログを出す。
  ブラウザ版で作ったフォルダをそのまま端末に送れる。項目の名前と細部は N1 で決めて報告する

## スコープ

- **N1 (sim)**: 小さな Rack の層と HTTP サーバ、見本の config.ru (fmruby-web の見本のうち本物の gem を要らないもの、と TODO の API)
  を、sim とネイティブ版で動かし、ホストから curl とブラウザ (headless の Chromium) で開く。CSS・JS・画像を並べて取りに来たときの
  時間、VM の量を測る
- **N2 (実機)**: Tab5 か P4-Nano で動かし、同じ LAN の PC から `http://<端末の名前>.local:8080/` で開く。ユーザが戻ってから
  (2026-12-21 夜以降。ボードは電源を落としてある)
- **N3**: VM のページ (doc/vm_mem_pages) が入った後、本物の rack・Sinatra を端末に載せる
- **N4**: 端末の上で gem を入れる。ストアの品 (gem) と shell の `gem` コマンド、入れる先 (SD / 内蔵) を選べる (2026-12-20 ユーザ
  「ストアからも shell のコマンドからも」「インストール先は選べるように」)。公式の一覧 (family-mruby-apps) に gem を載せるのは
  ユーザの確認の後
- 対象外: https、同時に複数の要求、外からの公開 (Asterism でどこからでも、は fmruby-web の R6)

## 受け入れ条件

- sim で、見本の config.ru に curl とブラウザから要求を投げ、fmruby-web の 3 か所の比べと同じ答えが返る (N1)
- アプリを止めるとポートが閉じ、もう一度起こせる
- 内蔵 RAM が増えない (`regress:size`)。既存のアプリの動きが変わらない (`regress:run`・`regress:screens`)
- 実機で LAN のブラウザから開ける (N2、ユーザが確認)

## N3 の決定 (2026-12-20 ユーザ)

- VM を CRuby に寄せる補いの gem (picoruby-cruby-compat) は **fmruby-core の lib/gems を正にする**。fmruby-web は隣の fmruby-core から取る
- rack・Sinatra ほかの gem 本体は **SD に任意で入れる** (storage の像には入れない)
- (N3 の途中で親から) gem の置き方は道具に依らない形にする: root の下に gem ごとのディレクトリ (NAME-VERSION) と
  小さな gem.json。後で端末の上 (ストア・shell のコマンド) からも入れ、入れ先も SD か内蔵の storage を選べるようにするため。
  探す root は SD (/mnt/sd/lib/ruby/gems) が先、次に /home/lib/ruby/gems。ストアと shell の部分は N3 では作らない (report/n3.md 3 章)

## N4 の決定 (2026-12-20)

- gem の品は**アプリと同じ registry.tsv** に G (gem) と H (そのファイル、sha256 つき) の記録で混ぜる (古いストアは知らない種類の
  行を飛ばす。3.5.3 のストアで確かめた)。道具は `tools/fmrb_sd_gems.rb catalog`。インストーラは main/ruby/default_app/common/
  fmrb_gems.rb の 1 つで、ストアと shell の `gem` が呼ぶ (report/n4.md)
- gem.json に `lib_files` (lib/ の下の .rb) と `mrb_root` (.mrb の向けた root) を書く。後の段で require を索引で答えるため

## アプリの依存の決定 (2026-12-20 ユーザ)

- **アプリが使う gem は、アプリを入れるときに自動で入れる** (「アプリの依存関係に合わせて自動インストールが望ましい」)。
  .app.toml に `app_gems = [...]` を書き、ストアはアプリを入れる・更新するときに足りない gem を同じ決まりの先へ入れる (N8)
- gem の削除はアプリの削除と連動させない (ほかのアプリも使うため。今の `gem remove` の確認のまま)
- **入れ先**: gem は SD 優先 (SD が無ければ、空きが足りるときだけ内蔵)。SD を抜いて gem が見えないときは、そのアプリの起動時に
  「SD が要る」と知らせる (ユーザ決定)
- **アプリも SD 優先** (2026-12-20 ユーザ「アプリも sd 優先に。ただし、ストアの指定で内蔵に入れることも選べる」)。ストアは SD があれば
  SD のアプリの置き場へ入れ、ストアの指定で内蔵 (/app/usr) も選べる。ランチャーは両方を一覧にする (N9)
- **アプリの置き場は API で聞く** (2026-12-20 ユーザ、report/n9.md の案 C): `/app/usr/<id>` を決め打ちしている公式の 18 本を、
  置き場を聞く API で書き直す。古いファームでも動くよう、API が無ければ今のパスに戻る書き方にする。決め打ちの残るアプリ
  (書き直す前の物・ほかの一覧の物) は一覧の印で見分け、SD へは入れない
- **内蔵を選んだアプリの gem は内蔵へ** (2026-12-20 ユーザ): gem はアプリと同じ場所へ。空きが足りなければ入れる前に理由を出して断る

## N7 の後の決定 (2026-12-20 ユーザ)

- **mqtt**: mruby-task の上に Thread の層を挟む方向で調べる (ユーザ「mruby task を使う層を挟めば大体同じになるか」)。アプリの VM には
  mruby-task があり、アプリの枠組み (main_loop の Task.pass) と shell (Task.new) が既に使っている。受信のスレッドの読みが VM ごと止めない
  (読める物が無ければ Task.pass する) ことが条件 (N10)
- **midilib**: 今は公式の一覧に載せない (README の「丸ごと写すなら」の一文と、同梱の曲の非商用の条件のため)
- **ブラウザ版**: gem を使えるようにし、Web アプリ (Sinatra) まで狙う。fmruby-web の擬似サーバの仕組みを借り、ブラウザ版で作ったページを
  同じブラウザで開けるところまで (N11)
- **ブラウザ版・ネイティブ版の VM のメモリ** (2026-12-21 ユーザ): 既定は Modern と同じ (1 MB のページで途中で伸び、上限も同じ。
  `max_pages` も同じに効く)。加えて、いつか作るかもしれないブラウザ・ネイティブ専用のアプリのために、**上限無しの設定**を .app.toml に
  足す (ESP32 では効かない)。上限無しでも、全体の予備を残したところで止める (wasm はメモリが尽きるとページごと落ちるため)
- 作業の途中で見つけた不具合は直す (2026-12-21 ユーザ)
- **N10 の結果** (report/n10.md): Thread の層は compat に書かず、mruby の木にある mruby-task-thread・mruby-task-monitor を遅延の gem で
  入れた。アプリの _spin はスレッドのあるときだけ 10 ms ずつ譲り、socket の読みと IO.select は compat で read_nonblock と sleep_ms の
  形にした。相手が切った socket への書きは Errno::EPIPE (Errno のある VM)
- **N11a の結果** (report/n11a.md): ブラウザ版・ネイティブ版も Modern と同じページ (ブラウザ版 1 MB、ネイティブ版 1.5 MB) で伸びる。
  上限無しは `.app.toml` の `unlimited_memory = 1` (ホストの 2 つだけ。ESP32 と sim は読んで無視)。全体の予備 (ブラウザ版は wasm の
  最大から 128 MB、ネイティブ版は空きから最大 512 MB) か 1,024 ページの表で NoMemoryError。スレッドの gem は Thread・Mutex・Queue・
  Monitor を名指ししたときだけ入り、compat だけのアプリは VM が 46 KB 減った
- **N11b の結果** (report/n11b.md): ブラウザ版に compat・遅延の gem 群・Web アプリの server を入れ、gem は /home に入る。Web アプリは
  同じオリジンの `<ページのフォルダ>webapp/<port>/` を、ページの Service Worker (sw.js、coi-serviceworker を中で読む) がバイト列で
  VM の HTTPServer へ渡す (TCPServer の代わりの PageServer)。アプリの Window の Open in a tab で別のタブに開く。Set-Cookie は届かない。
  config.ru をパスで開くと隣の .app.toml (`rack =`) の Web アプリとして起動し、無ければ断る
- sim・ネイティブ版で、相手が切った socket へ書くと SIGPIPE で core が落ちる (report/n7.md 5 章)。直す (ネイティブ版は起こした
  プログラムに SIG_IGN が受け継がれる問題があるので、送りの MSG_NOSIGNAL を軸に)

## 残りの直し (N9b・N9c の残件、2026-12-21)

- (N12 済) 両方の置き場に同じ id があるとき、ストアの行に `+SD`、`Remove SD` のボタン、ランチャーのメニューに「SD の方を削除」。
  内蔵が勝つ決まりは変えない。実機の SD (抜き差しと再起動) では未確認
- (N12 済) appstore.app.rb を受け持ちごとに 8 つに分けた (各 450 行以下、`class AppStoreApp` の開き直し。mixin より VM が 1.3 KB 小さい)
- mahjong の core 側のコメントの直しは、次に mahjong の版を上げるときに apps へ運ぶ

## 未確定事項

- Rack の層 (picoruby-fmrb-rack の env_for) を fmruby-web と共有する置き方
