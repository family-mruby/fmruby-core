# D1 指示: family-mruby-apps に、公開版の Family mruby を動かす MCP サーバを置く

計画は plan.md、前の段は report/d0.md (公開の .deb を Ubuntu 26.04 のコンテナで動かし、tools/fmrb_native.rb で
操作できた形。試しの Dockerfile は scratchpad の d0/Dockerfile.keep)。

## 作るもの (family-mruby-apps、worktree `<wt>/ai-app-dev`、ブランチ `ai-app-dev`)

1. **ランタイムの像**: `runtime/` (名前は案) に Dockerfile と準備の台本。
   - ubuntu:26.04 に、GitHub のリリースの .deb (版を固定、amd64。arm64 も選べる形) と socat を入れる。
   - .deb の取り方は `gh` に頼らず curl など標準の物で (gh の無い人もいる)。版と sha256 を 1 か所に書く。
   - 利用者の uid で動かし、run-dir と user-dir を PC のフォルダに bind mount する。user-dir は `.work/` など
     リポジトリの中の gitignore した場所 (利用者の ~/ 直下に勝手にフォルダを作らない)。
   - debugd を開けた system_conf を etc-seed として渡す。socat で中継し、`127.0.0.1` だけに出す。口の番号は
     `.env` (gitignore) で変えられ、既定は他と重ならない物。
2. **MCP サーバ**: `tools/` に、Ruby の標準ライブラリだけで書いた MCP サーバ (stdio)。`.mcp.json` で登録する。
   - 道具 (案): `runtime_up` (像が無ければ作る、起動して最初の画面を返す)・`runtime_down`・`app_run` (このリポジトリの
     `apps/<id>/` か作業中のフォルダを端末の置き場に写して起動、pid を返す)・`app_ps`・`app_kill`・`screenshot`・
     `input` (クリック・キー・文字)・`log` (コンテナのログ、アプリの例外を拾う)・`validate` (`rake validate` をその
     アプリだけ)。
   - 中身は family-mruby の `tools/fmrb_native.rb`・`tools/fmrb_input.rb`・`tools/mcp/` を読んで、要る所を写す。
     写し元のパスや作者の環境に依存しない。fmruby-core が無い PC で動くこと (キーの表など、要る物はこのリポジトリに持つ)。
   - 道具の説明 (description) に、使う順番と注意を書く (fmrb-mcp と同じ考え方)。
3. **README** (英語、日本語は README.ja.md があれば揃える): 要る物 (Docker・Ruby・Claude Code)、準備のコマンド、
   最初のアプリを作って画面を見るまで。

## 確かめること

- worktree で、像を作り、`runtime_up` → `app_run` (`apps/hello_store`) → `screenshot` → `input` → `app_kill` →
  `runtime_down` が MCP の経由で通る (stdio に JSON-RPC を送る小さな試験の台本を `tools/` に置いて回す)。
- 新しい空のフォルダに clone したのと同じ状態 (`git clone` した worktree の写し) で、README の手順だけで同じことが通る。
- 作者の実在の値 (IP・機器の名前・ホームのパス) が差分に無いこと (grep)。

## 範囲

- 触ってよい: worktree `<wt>/ai-app-dev` (ブランチ `ai-app-dev` にコミット、push しない)、
  scratchpad、自分で作るコンテナと像 (名前は `fmrb-apps-` で始める)。
- **AREA512 の作業を邪魔しない**: `tmp/family-mruby-apps` (ブランチ area512-compat)・fmruby-core・graphics-audio は触らない。
  sim (MCP の sim_*)・ブラウザ版 (web_*)・ネイティブ版 (native_*、port 5565) は使わない (A5 のサブが使っている)。
  ESP32 のビルドをしない。
- 利用者のホームの直下にフォルダを作らない。

## 止まる条件

- 公開のリリースのままでは足りず、本体の変更が要ると分かったとき。
- 利用者から見た動きを決める必要が出たとき (道具の名前と形は案のとおりでよい。変えるなら理由を report に)。
- 見立てと違う事実。

## report (fmruby-core/doc/ai_app_dev/report/d1.md)

作った物、道具の一覧、試験の結果、準備にかかった時間 (像の作成・起動)、見立てと違った点、残件 (D2 の skill へ)。
終わったら自分のコンテナを止める (像は残してよい)。
