# D3 指示: 端末へ送る道具と、D5 (他の人の環境) の先行の確認

計画は plan.md (段 D3・D5)、前の段は report/d1.md・d2.md (MCP サーバ fmrb-apps と skill fmrb-app)。
3.3.0 を待たずに、今の公開版 (3.2.0) でできる所を進める (2026-12-07 ユーザ)。

## 作るもの (family-mruby-apps、worktree `<wt>/ai-app-dev`、ブランチ `ai-app-dev`)

1. **端末へ送る道具 (D3)**: Wi-Fi の遠隔操作で、作ったアプリを実機へ送って起動する。
   - 写し元は family-mruby 直下の `tools/fmrb_rd_*.rb` (fs・launch・ps・kill・snap・input・token・http)。
     D1 と同じく、要る所だけを標準ライブラリで `tools/fmrb_dev/` に持つ (写し元を冒頭に書く)。
   - MCP の道具 (案): `device_add` (端末の名前と IP を手元に登録。リリースのビルドなら端末に出た番号で pair し、
     トークンを手元に置く)・`device_list`・`device_push` (`apps/<id>/` を端末の `/app/usr/<id>/` へ。差分だけ、
     書けたかを md5 か大きさで確かめる。空きが足りなければ送る前に断る)・`device_run` (起動・止める・一覧)・
     `device_screenshot`・`device_input`。名前と形は案のとおりでよい。変えるなら理由を report に。
   - 置き場: 端末の登録とトークンは利用者の手元 (`~/.config/fmrb/` を写し元と共有するか、リポジトリの
     `.work/` か) を比べて決める。リポジトリに入れない。写し元の道具と同じ場所なら、同じ PC で両方を使う人が
     2 回登録しなくて済む。
   - 開発のビルド (認証なし) とリリースのビルド (pair が要る) の両方を扱う。
2. **App Store へ出す下書き (D3)**: skill fmrb-app の最後に、`apps/<id>/` を PR にする手順 (ブランチを切る・
   `rake` を通す・コミット・`gh pr create` の下書き)。PR を実際に出すのは利用者が言ったときだけ、と skill に書く。
   gh が無い人のための手順 (fork して push、GitHub の画面で PR) も 1〜2 行。
3. **D5 の先行の確認**: 今の README の手順だけで、素の環境から最初のアプリの画面まで行けるか。
   - 素の環境: Docker の入った別の環境を用意する (例: 使い捨ての ubuntu:24.04 のコンテナに docker の CLI を
     入れて、ホストの docker を使う。bind mount のパスがホストと食い違う所に注意。無理なら、scratchpad に
     新しく clone し、像を消してから (`fmrb-apps-` の像だけ) 測る形でもよい。どちらにしたかを report に)。
   - 時間を測る (clone・setup・像の作成・runtime_up・app_run まで)。README で詰まった所を直す。

## 確かめること

- 実機: P4-Nano (開発のビルド、Wi-Fi の遠隔操作が開いている) で、`apps/hello_store` と、D2 の試しで
  作ったようなアプリを `device_push` → `device_run` → `device_screenshot` → `device_input` → 止める、
  が MCP 経由で通る。端末の IP は家の道具で調べる (`ruby tools/fmrb_rd_fs.rb` の対話や MCP の tab5_ip。
  family-mruby 直下の CLAUDE.md の「Tab5 遠隔」)。IP はリポジトリにも report にも書かない。
- リリースのビルドの pair は、手元の端末がすべて開発のビルドなら試せない。その場合は写し元の
  `fmrb_rd_token_test.rb` 相当の試験で形だけ確かめ、残件に書く (ユーザに端末の操作を頼まない)。
- `rake` と `ruby tools/mcp_smoke.rb` が通る (実機の項目は端末が無いときは飛ばす形)。
- 作者の実在の値 (IP・機器の名前・ホームのパス・人の名前) が差分に無いこと (grep)。

## 範囲

- 触ってよい: worktree `<wt>/ai-app-dev` (ブランチ `ai-app-dev` にコミット、push しない)、scratchpad、
  自分で作るコンテナと像 (名前は `fmrb-apps-` で始める)。
- 実機は P4-Nano だけ、Wi-Fi の遠隔操作だけ。焼かない・電源を切らない・USB の貸し借りを変えない。
  端末の `/home` のユーザのファイルを消さない。送った試しのアプリは終わったら端末から消す。
- 触らない: fmruby-core・graphics-audio (別のサブが作業中。この指示書と report を除く)、
  `tmp/family-mruby-apps`。fmrb の MCP の sim_*・web_*・native_* は使わない (port 5565 も)。ESP32 のビルドをしない。
- 利用者のホームの直下にフォルダを作らない。

## 止まる条件

- 公開のリリースのままでは足りず、本体の変更が要ると分かったとき。
- 利用者から見た動きを決める必要が出たとき (道具の形は案でよい)。
- 見立てと違う事実。実機が答えないとき (電源やシリアルを触らず、そこで止めて返す)。

## report (fmruby-core/doc/ai_app_dev/report/d3.md)

作った物、道具の一覧、登録とトークンの置き場と理由、実機での結果、D5 の先行の結果 (時間・詰まった所・
README の直し)、見立てと違った点、残件 (pair の実機、D4)。終わったら自分のコンテナを止める。
