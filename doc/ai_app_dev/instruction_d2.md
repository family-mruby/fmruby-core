# D2 指示: family-mruby-apps に、アプリを作る流れの skill を置く

計画は plan.md (段 D2)、前の段は report/d1.md (MCP サーバ fmrb-apps と、残件の「D2 の skill へ」)。

## 作るもの (family-mruby-apps、worktree `<wt>/ai-app-dev`、ブランチ `ai-app-dev`)

1. **skill** `.claude/skills/<名前>/SKILL.md` (名前は案 `fmrb-app`。英語で書く。公開リポジトリなので
   コメントと文書は ASCII。日本語の利用者が日本語で頼んでも使われるよう、description に日本語の言い回しの例を足すのはよい)。
   流れ: 頼まれる → `apps/<id>/` に雛形を作る → 書く → `app_run` で動かす → `screenshot` で見る・`input` で触る →
   `log` で例外を読む → 直す → `validate` → App Store に出す (PR の下書きの手前まで。PR を出すのは D3)。
   入れること:
   - アプリの書き方の要点: 家の `.claude/skills/fmrb-app-new/SKILL.md` (family-mruby の直下) から、App Store の
     アプリに要る所を英語で持ってくる (骨格・ライフサイクル・描画・日本語フォント・キー入力・FmrbUI・関連付けで
     開かれる・picoruby の地雷)。`flash/app` に置く話・本体のビルドの話は落とす。置き場は `apps/<id>/`
     (形は既存の `apps/hello_store` と README の App Store の節、`rake validate` の規則に合わせる)。
   - d1 の残件にある道具の使い方: 道具の順番、`app_run` の errors と syntax_check の読み方、`puts` はログに出ること、
     ime の届き方、VM プールの見方 (`app_ps` の mem_used / mem_total、7 割を超えたら危ない)。
   - 確かめ方: 画面は撮って見る。論理の試験をどう回すか (PC の Ruby で回せる所・端末の中でしか確かめられない所の
     分け方) を決めて書く。大掛かりな試験の仕組みは作らない。
   - Retro (320x240) と Modern (426x240 / 640x360) の両方で崩れないように、という注意 (ランタイムは sdl の機械。
     解像度を変えて確かめる手段が今の道具にあれば使い方を書く。無ければ残件に)。
2. **型の情報 (sig)**: アプリが使える API の型を AI が読めるようにする。fmruby-core の `sig/` (約 1 MB、54 本) を
   どう渡すかを比べて決める。案: (a) 公開版の版 (runtime/release.env の版) に合わせた写しをリポジトリに置き、写し直す
   台本を持つ、(b) `rake setup` で公開のタグから取って `.work/` に置く、(c) アプリに要る物だけ写す。
   clone だけで使えること・版がランタイムと揃うこと・リポジトリの大きさを比べ、選んだ理由を report に書く。
   skill からはどのファイルを読めばよいか (FmrbApp・FmrbGfx・FmrbUI など) を指す。
3. README の Claude Code の節に、skill があることと頼み方の例を 2〜3 行足す。

## 確かめること

- 試しに 1 回、skill と MCP だけで小さなアプリを作らせる: worktree を scratchpad に `git clone` した写しで
  `claude -p` (非対話、MCP の許可は `--allowedTools` か設定で渡す) に「キーで動く簡単なアプリ (例: 矢印で四角を
  動かし、日本語で座標を出す) を作って、画面で確かめて」と頼み、`apps/<id>/` ができ、validate が通り、ランタイムで
  動いて画面が出るか。どこで迷ったか (道具の失敗・読み違え) を見て、skill を直す。回数は 2 回まで
  (費用がかかるので、それで足りなければ気づきを report に書いて止める)。
- 家の fmruby-core に無い PC (fmruby-core を参照しない) でも skill の内容が成り立つこと (家のパスを書かない)。
- `rake` (family-mruby-apps の validate・selftest) が通る。
- 作者の実在の値 (IP・機器の名前・ホームのパス・人の名前) が差分に無いこと (grep)。

## 範囲

- 触ってよい: worktree `<wt>/ai-app-dev` (ブランチ `ai-app-dev` にコミット、push しない)、scratchpad、
  自分で作るコンテナと像 (名前は `fmrb-apps-` で始める)。
- 読むだけ: family-mruby 直下の `.claude/skills/`、fmruby-core の `sig/`・`doc/`。
- 触らない: `tmp/family-mruby-apps`・fmruby-core・graphics-audio の作業中の物 (この指示書と report を除く)。
  sim (sim_*)・ブラウザ版 (web_*)・ネイティブ版の fmrb の道具 (native_*、port 5565) は使わない。ESP32 のビルドをしない。
- 利用者のホームの直下にフォルダを作らない。

## 止まる条件

- 公開のリリースのままでは足りず、本体の変更が要ると分かったとき (report に書いて返す)。
- 利用者から見た動きを決める必要が出たとき (道具の形を変える・既定を変えるなど)。
- 見立てと違う事実。

## report (fmruby-core/doc/ai_app_dev/report/d2.md)

作った物、sig の渡し方と理由、試しに作らせた結果 (何回目でどこまで行ったか・迷った所・直したこと・かかった時間)、
見立てと違った点、残件 (D3 の端末へ送る・D4 のスマホへ)。終わったら自分のコンテナを止める (像は残してよい)。
