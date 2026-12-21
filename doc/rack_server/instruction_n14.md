# N14 の指示書: スレッドとソケットのつなぎを compat から 1 つの gem に切り出す

## 前提 (ユーザ 2026-12-21)

- 「スレッドとソケットの繋ぎの切り出しを先にやりたい」(3.7.0 のリリースより先)
- 今の picoruby-cruby-compat (lib/gems/picoruby-cruby-compat) は CRuby の gem を読むための穴埋めと、Family mruby 固有の
  スレッドとソケットのつなぎ (N10) が 1 つに入っていて、CRuby の gem 一式 (CRUBY_GEMS、lib/gems/picoruby-fmrb-app/src/lazy_mrblib.c)
  とまとめて読まれる。つなぎだけを使いたいアプリ (Thread で受信しながら画面を描くふつうのアプリ) でも全部が載る
- 経緯: report/n10.md (mruby-task の上の Thread、待ちの間に順番を回す)、report/n11a.md (Thread を名指したときだけ用意する)

## 切り出すもの (読んで境界を決め、report に表で)

- 10_thread.rb・12_thread_ext.rb・14_monitor.rb (1 本だけの形と、Thread.current・Queue・SizedQueue・Monitor・MonitorMixin)
- 70_libs.rb のうち: 待ちの 1 回 (CRubyCompat.threads_wait? と関連)、SocketWait (readpartial・read_nonblock・ready?・read・gets・
  先読みの 1 バイト)、IO.select、socket の getbyte、CRuby 3 の引数の TCPSocket.new (socket の振る舞いの側に寄るなら)
- 05_errno.rb のうち socket が使う Errno (EPIPE・ECONNRESET など) をどちらに置くか。両方が要るなら新しい gem 側に置き、compat が頼る
- compat.c のうち、つなぎに要る物があれば

## やること

1. 新しい gem を lib/gems/ に (名前は役割が分かる英語。例 picoruby-fmrb-thread-io。決めた名と理由を report に)。mrbgem.rake の
   summary・description、LICENSE (MIT)。compat はこれに頼る (add_dependency)。compat の description から抜いた物を消す
2. 読み込み: 遅らせて読むまとまり (lazy_mrblib.c) に新しい gem を入れ、
   - Thread・Mutex・Queue・SizedQueue・Monitor・ConditionVariable を名指したとき、または socket の待ちが要るとき (TCPSocket などの
     socket の gem を用意したとき) に読む
   - CRUBY_GEMS (compat 一式) を読むときは一緒に読む
   - mruby-task-thread / mruby-task-monitor との順 (本物のスレッドがあるときは 1 本だけの形を出さない) は今の動きのまま
3. 動きは変えない: CRuby の gem (sinatra・rack・mqtt・webrick など) から見た動き、ブラウザ版 (本物のスレッド無し、1 本だけの形)、
   sim・ネイティブ・実機 (本物のスレッド) のどれも今と同じ。`require "thread"`・`"monitor"`・`"socket"`・`"timeout"` などの
   組み込み扱い (require_features) も、どちらの gem が持つかを整理して同じ結果に
4. ふつうのアプリから使える形の確認: compat の CRuby の gem を使わず、Thread で受信しながら画面を描く小さな試験のアプリ
   (flash/app/test/) を 1 本足し、compat 一式が読まれていないこと (VM プールの差、lazy の印) を示す
5. 写し: lib/gems の新しい gem を picoruby のビルドに見せる setup の行 (rakelib/setup.rake の setup_mirror と同じ形) と、
   ブラウザ版の構成 (lib/upstream/family_mruby_wasm.rb)・ネイティブ版の構成に入れる
6. 試験: compat の host の試験のうち切り出した物に関わるものを新しい gem 側へ。テストの suite が増えるなら rake regress に入れる

## 確認

- `rake regress` (host の試験・描画の記録)、`rake regress:run` (VM プール。compat を使うアプリは前と同じか小さい、つなぎだけの
  アプリは compat 一式より小さい)、`rake regress:size` (内蔵 RAM +0)
- ネイティブ版で mqtt (手元の mosquitto をコンテナで立てて、終わったら消す。gmktec は使わない) の送り受けと、Thread のアプリ
- ブラウザ版で hello の config.ru と Digest (compat が読まれること)
- 実機は使わない (P4-Nano の確認は親がリリースの前にまとめて)

## 止まる条件

- CRuby の gem・既存のアプリの動きが変わる形しか取れない、内蔵 RAM が増える、範囲外の変更

## 作業の決まり

- fmruby-core の本体 checkout (develop)。push しない。`rake clean_all` はしない。lib/ を変えたら使うビルドの `rake clean`
- コメントは ASCII、PC 固有の値を書かない。コミットはファイル名を指定し、規約どおり
- 見つけた不具合は直し、別のコミットにして report に
- report: report/n14.md、plan.md の状態は親が直す
