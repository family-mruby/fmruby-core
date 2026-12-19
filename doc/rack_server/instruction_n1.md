# N1 の指示書: sim とネイティブ版で config.ru を配る

> 計画: plan.md (方針・アプリの形はユーザ決定済み)。fmruby-web の doc/report/r1〜r3.md (ブラウザ版の Rack の層・見本・比べの試験)

## やること

1. **小さな Rack の層** (Ruby): `call(env)` と `[status, headers, body]`、Builder の run・use・map、config.ru を読む、
   Request の env (SPEC の必須の鍵、`rack.input`)。本物の rack は使わない (今の VM プールに収める)。置き場は lib/gems の
   新しい gem か既存の gem。fmruby-web と写しを作らずに使う置き方を報告に書く (fmruby-web の RackApp の env の組み立てと比べて)
2. **HTTP サーバ**: picoruby-socket の TCPServer の上で、要求を 1 つずつ読み (要求行・headers・Content-Length の本体)、
   env に直して呼び、応答を書く。Connection: close で 1 要求ごとに閉じてよい。public/ の静的なファイル (Content-Type・
   大きいファイルは少しずつ書く)。誤った要求は 400、アプリの例外は 500 にしてサーバは続ける
3. **アプリの形** (ユーザ決定): config.ru と public/ を入れたフォルダに .app.toml を置き、`rack = "config.ru"` (名前は決めてよい)
   で Web アプリと示す。ランチャーに並び、起動すると待ち受けを始め、Window に URL (端末の IP・名前とポート) と要求のログを出す。
   閉じるとソケットを閉じ、もう一度起こせる。ポートの既定は 8080 (toml で変えられる)。既存のアプリの toml の読み方は変えない
4. **見本**: fmruby-web の見本のうち本物の gem を要らないもの (hello・use と map・Static) と TODO の JSON API と画面を、
   /app (かサンプルの置き場) に入れる。どれも同じファイルが CRuby の `rackup` でも動くこと
5. **確かめ**: sim (Modern) とネイティブ版で起こし、ホストから curl と headless の Chromium で開く。fmruby-web の
   test/rack の要求と同じ答えになるか (Rack の小さな層で扱えるものについて) を比べる。CSS・JS・画像を並べて取りに来たときの
   時間、VM の量 (アプリの est の使用量) を測る。コンテナのポートをホストへ出す必要があれば docker compose の設定に足してよい
   (足した物と理由を報告に)

## 触ってよい範囲・止まる条件・決まり

- fmruby-core の本体の checkout (develop)。リポジトリ直下の docker compose の設定は、ポートを出すためだけなら触ってよい。
  graphics-audio・fmruby-web・family-mruby-apps は触らない。submodule は直接触らない
- `rake clean_all` をしない。lib/ を直したら `rake clean`。実機は使わない (電源を落としてある。入れない)。push しない
- 止まる条件: 既存のアプリの起動やランチャーの動きが変わるとき、内蔵 RAM が増えるとき、picoruby-socket の C を直さないと
  待ち受けができないとき、3 時間を超えるとき
- 確認: `rake regress` (直しのたび)、最後に `rake regress:run` と `rake regress:screens` を 1 回ずつ
- 報告は report/n1.md (層と サーバの形、toml の項目、見本、比べと時間と VM の量、fmruby-web との共有の案、実機 (N2) で確かめること)。
  コミットは `feat(rack_server): ...` など、コメントは英語、ファイルは名指しでコミット
