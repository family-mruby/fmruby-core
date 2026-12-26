# 指示書 S1・S2: Store の届いた分ずつの書き込みと日本語化

> 状態: 計画済 | 更新: 2026-12-26 | plan.md の S1 をコミットしてから S2 をする

動きは plan.md の表が正。

## 先に読むもの

- fmruby-core/CLAUDE.md、直下の CLAUDE.md と doc/agent_workflow.md
- doc/retro_store_fix/plan.md と report/r1.md (前回の測り方と罠)
- main/ruby/default_app/appstore.app.rb と appstore/、main/ruby/default_app/common/fmrb_gems.rb、`FmrbNet.request` (lib/gems)
- main/ruby/kernel/system_desktop/i18n.rb (言葉のそろえ先)

## 注意

- ブロックで受けるとき、成功 (2xx) でない応答の本文がブロックに渡るかを読んで確かめる。エラーの本文を書いてはいけない
- 端末の取得は同期で、ブロックの中でフラッシュに書く。書き込みの単位が小さすぎて遅くならないようにする
- リダイレクト・chunked・ブラウザ版の 3 つの経路を、それぞれ確認する
- ブロック・sleep・`String#length` の罠は CLAUDE.md と doc/spinel_aot/ruby_writing_constraints.md
- 文を英語で組み立てている所 (" with A, B" など) は、日本語では語順が違う。つなぎの部品を訳すのではなく、文ごとに言語で分ける
- 幅は `length * 6` では数えられなくなる。全角を含む幅の部品を今ある物から使う
- `@note.start_with?("could not")` のように、文の中身で判断している所を先に無くす

## 確認

- 直しのたびは `rake regress` だけ。終わりに `regress:run`・`regress:size`・`regress:screens` を 1 回ずつ、1 つずつ順に流す
- 受け入れ条件 1 は、前回の 32 ビットの VM をホストで動かすやり方で前と後を測る。加えて Retro の sim で、手元に立てた一覧から 2 MB のファイルのあるアプリを実際に入れ、中身を比べる
- 失敗の道筋は回帰に残る試験にする (今の Store の場面と同じ所)
- 日本語の画面は、Retro の sim とネイティブ版 426x240 で全部の画面を撮って見る。描画の記録に日本語の場面を足す
- 記録の基準に、この PC の名前 (フォルダ名・ユーザ名・アドレス) が入っていないことを、基準の文字列を並べて見て確認する
- 固まったら、起動し直す前に gdb を当てる (直下の doc/verification/sim_hang_gdb.md)

## 触ってよい範囲

上のファイル、test/・tools/regress、doc/store_stream_ja/report。`FmrbNet` に足りないものがあれば、今の呼び方を変えない追加だけ (lib/ を直したら `rake clean`、sig にも両言語で書く)。ブランチ `dev/store-stream-ja` にコミットまで。push しない。
submodule 2 つの変更の印は人の物なので、触らずコミットにも入れない。`git add -A` を使わない。vendor/spinel は読むだけ。端末には触らない。

## 止まる条件

ボタンの場所・大きさか画面の作りを変えないと日本語が入らない、一覧の形式か公開の API の動きを変える必要がある、受け入れ条件 1 か 4 を満たせない、内蔵 RAM・sdkconfig・submodule の変更が要る、見立てと食い違う事実が出た。止まって report に書いて返す。

## report (report/s1s2.md)

変えた所、VM の最大の前後 (ファイルの大きさごと、Retro と Modern)、入れる時間の前後 (sim の値でよい)、訳した言葉の表 (英語と日本語)、見立てと違った点、撤回した仮説、残件、画面の写しの場所。手元の情報を書かない。

## 後片付け

自分で起こした sim・ネイティブ版・手元のサーバだけを落とす。`build/` は今 TAB5 用。別の機種のまま残したら report に書く。
