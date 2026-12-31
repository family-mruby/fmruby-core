# P2b の指示書: 書き出すのは /app/usr だけ、create_app はフォルダに作る

> 更新: 2026-12-31 | スタジオの書き出しから `/home` を外し、Shell の `create_app` を `/app/usr/<名前>/` に書き出す形へ変える

## 1. 決まっていること (2026-12-31 ユーザ)

- `create_app` は、アプリのフォルダを作ってその中に書き出す。今の `/app/usr/<名前>.app.rb` に直接置く形はやめる。
- 書き出しに `/home` 以下は要らない。

## 2. 作る物

### create_app (`main/ruby/default_app/shell/shell_commands.rb`)

- `/app/usr/<名前>/<名前>.app.rb` と `.app.toml` を作る。`/app/usr` とフォルダがなければ作る。
- `/app/usr/<名前>/` がある、または前の形の `/app/usr/<名前>.app.rb`・`.app.toml` がある場合は、何も書かずに理由を出す。
- 途中で書けなかったとき、作りかけのフォルダを残さない (自分が作った物だけを消す)。
- ヘルプ、使い方、結果の表示を新しい場所に直す。テンプレート (`/usr/share/template/`) に場所を書いた所があれば直す。
- 前の形で作られたアプリは、ランチャーと Shell から今までどおり使える。移動や変換はしない。

### スタジオの書き出し (`wasm/web/apphtml.js`・`index.html`、要れば `edge/html/export.mjs`)

- 一覧は `/app/usr` のアプリだけ。`/home` は `/home/lib/ruby/gems` の gem を読むほかは見ない。「Also」の一覧にも `/home` を出さない。
- `/home` にアプリのプログラムがある場合は、一覧の近くに 1 文で知らせる
  (`/home` のアプリは書き出せないこと、`/app/usr/<名前>/` に置くこと)。
- アプリのプログラムに `/home` のファイルの名前があるときは、知らせだけを出し、「Add」は付けない。アプリが読むファイルなら
  アプリのフォルダに入れることを 1 文で書く。
- `/app/usr/<名前>/` のアプリはフォルダごと。`/app/usr/<名前>.app.rb` (前の形) は同じ名前のファイルだけ。どちらも今のまま。
- `/home` のためだけにあった処理は消す。`mayHoldKeys` は、`/app/usr` の中の鍵の名前のファイルのために残す。
- `rake edge:html` の動きは変えない (`PLACE=/home/...` を渡せばそこに置く)。

### 文書

- `doc/html_export/plan.md`・`report/p2b.md`。How to use it の 1 項目。
- サイトの checkout (`../tmp/family-mruby.github.io`) の英語・日本語のページのうち、`create_app` と、アプリを `/app/usr/<名前>.app.rb`
  に作ると書いた手順 (`getting_started/hello_world`・`shell`、`file_formats/app_toml`、`tools/` ほか) を、フォルダの形に直す。
  `docs/api/reference/` は `sig` から作るので触らない (直すべき所があれば報告に書く)。`.toml` の説明のように、前の形でも動くことに変わりはない所は、
  誤りにならない範囲で例だけを直す。

## 3. 範囲と決まり

- 触ってよいのは、2 章の所と、その試験。**コミット・push・公開をしない** (サイトの checkout も、変更を残すだけ)。
- `localhost:8007` で、ユーザが試すページを親が動かしている。止めない。別のポートを使う。
- Shell は Retro と Modern で共通。picoruby で使えない書き方をしない (スキル fmrb-app-new)。メモリを増やす作りにしない。
- 音を鳴らさない。自分が起動した物だけを止める。

## 4. 受け入れ条件

1. `create_app my_clock` でフォルダと 2 つのファイルができ、起動でき、ランチャーに出る。同じ名前の 2 回目と、前の形の同じ名前があるときは、
   理由を出して何も書かない。ブラウザ版かネイティブ版で確認する。
2. `create_app` で作ったアプリを Editor で直して保存し、スタジオのボタンから書き出し、`file://` で開いて動く。
3. `/home` のアプリとファイルが、一覧にも書き出した HTML にも入らない。gem は今までどおり入る。
4. `rake regress`・`rake edge:html_test`・`../tools/wording_check.rb` が通る。サイトは `./build.sh` と `ruby scripts/check_links.rb` が通る。

## 5. 止まる条件と報告

利用者から見た動きを、ここにない所で選ぶ必要が出たときは止まる。`report/p2b.md` に、作った物、決めたこと、確認の結果の表
(悪い結果も同じ表に)、残件を書く。
