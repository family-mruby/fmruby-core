# D2b 指示: D2 で見つかった本体の不足を直す (次のリリース 3.3.0 に入れる)

経緯は report/d2.md (残件)。2026-12-07 ユーザ決定: 下の 1〜4 は全部直す。5 は付ける。
「ランタイム (ネイティブ版 426x240) で確かめたアプリは app_env の modern を確認済みとみなす」も決定 (skill の記述をそれに合わせる)。

## 直すもの

1. **FmrbUI の text_field が日本語を受けない**: いまは ASCII しか受けない。ime (かな漢字の確定) や
   UTF-8 のバイトごとに届く key_down を、文字として組み立てて受ける。カーソル・Backspace は文字単位
   (バイト単位で壊さない)。幅は字の幅で数える。エディタやシェルが UTF-8 をどう受けているかを読んで揃える。
   使っているアプリ (grep) が前と同じく動くこと。
2. **ネイティブ版で画面の大きさを選べる**: 320x240 (Retro の大きさ)・426x240・640x360 を、起動の引数か
   system_conf (etc-seed) で選べる形にする。既存の選び方 (sim の display_width/height、machine の定義、
   doc/reference/fullscreen_hires.md) を読んで、一番素直な所に足す。パッケージ版 (.deb) の利用者にも使える
   こと (引数なら `--help` と man に、設定なら既定の system_conf の注釈に)。
3. **sig の抜け**: アプリから使えるのに sig に無いメソッド (D2 で見つかった物: String#gsub、Kernel#format、
   Array#index ほか)。picoruby の実装 (mrbgems) と sig/ の核のクラスを突き合わせ、実装にあって sig に無い物を
   足す。逆に sig にあって実装に無い物があれば report に一覧 (直すかは親が決める)。sig の書き方は sig/README.md
   (1 行目 111 バイトまで、直したら rake clean してからビルド)。
4. **家の skill の古い記述**: family-mruby 直下の `.claude/skills/fmrb-app-new/SKILL.md` の
   Array#pack (3.2.0 で有る) と `text_width` の引数 (sig と合わせる) を直す。他にも今の sig・実装と食い違う
   記述があれば直す。memory は親が直すので触らない。
5. **family-mruby-apps の MCP の screenshot で切り出し**: worktree `<wt>/ai-app-dev` (ブランチ ai-app-dev) の
   tools/mcp_server.rb の `screenshot` に、矩形を指定して切り出し、ファイル (例 `apps/<id>/<id>.png`) に書ける
   引数を足す (中身は既にある `fmrb_dev.rb crop` を使う)。道具の説明と skill (fmrb-app) の店の絵の手順を
   それに合わせる。skill の app_env の扱いを上の決定に合わせる。mcp_smoke に 1 項目足す。

## 確かめること

- fmruby-core: `rake regress` (直しのたび)。1・2 は sim かネイティブ版で画面を撮って確かめる
  (text_field に日本語を打つ・Backspace、ネイティブ版を 320x240 と 640x360 で起動)。まとまりの終わりに
  `rake regress:screens` を 1 回。
- 3 は `rake ti:test` と型の db が作れること。
- 5 は worktree で `rake` と `ruby tools/mcp_smoke.rb`。

## 範囲

- 触ってよい: fmruby-core (ブランチ develop の上に作業ブランチ `feature/ai-dev-fixes` を切ってコミット)、
  family-mruby 直下の `.claude/skills/fmrb-app-new/`、worktree `<wt>/ai-app-dev`。push・マージしない。
- 触らない: fmruby-graphics-audio (親が ESP32 のビルドと焼きに使っている)、`tmp/family-mruby-apps`、実機。
  ESP32 のビルドをしない (graphics-audio の build と重なる)。
- 関係のない作業中の変更 (各リポジトリの未追跡物) はコミットしない。

## 止まる条件

- graphics-audio の変更が要ると分かったとき。
- 利用者から見た動きを決める必要が出たとき (例: 画面の大きさを選ぶ引数の名前や既定を変える、既存のアプリの
  text_field の動きが変わる)。案を report に書いて返す。
- 見立てと違う事実。

## report (fmruby-core/doc/ai_app_dev/report/d2b.md)

直した物、選び方 (2 の引数・設定の形と理由)、sig に足した物の一覧、確かめた結果、残件。sim を使ったら sim_down。
