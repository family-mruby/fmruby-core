# S0 の指示書: 下見と最初の計測

> 計画: plan.md

## やること

1. **読む**: doc/gfx/gfx_canvas_viewport_scroll.md、doc/reference/picoruby_performance_notes.md、doc/reference/screen_helpers.md、
   doc/archive の launcher・エディタ・RPG のスクロールに触れた記録 (grep で探す)、描画の経路 (アプリ → core の gfx →
   リンク → graphics-audio の描き終わり → 画面) のコード。既にある計装 (`GFX STATS`・`spx:`・`fmrb_app:` の周期ダンプ、
   graphics-audio の側の統計) も
2. **測れる層の一覧**: それぞれの環境 (sim・ブラウザ版・ネイティブ版、実機は読むだけ) で、次の時刻が取れるか・どう取るか:
   アプリの 1 フレームの始めと終わり、core が描画の命令を送り終えた時刻、graphics-audio が描き終えた時刻、画面へ出した時刻
   (フリップ・vsync)。時計の合わせ方 (別プロセス・別チップ) も
3. **アプリの最小形**: app/test/scroll_lab.app.rb (と .app.toml)。タイルの地図 (16px) を 1 画素ずつ横に、決まった秒数だけ
   動かし、毎フレーム全部描き直す。フレームの間隔を測り、終わりに要約の 1 行をログへ出す
   (`scroll_lab|tilemap|full|1px|<w>x<h>|n=..|median=..|p95=..|max=..|over=..|target=..`)。画面の隅に今の値。
   アプリの書き方は fmrb-app-new の skill と既存の app/test のアプリに合わせる。今の RPG (rd_engine) の地図の描き方を読み、
   同じ API で描く
4. **流す**: sim (Retro・Modern)・ブラウザ版・ネイティブ版で 2 回ずつ (揺れを見る)。取れる層の時刻も一緒に
5. **見立て**: 4 環境の数の違いと、層の時刻から、どこで時間が伸びているかの最初の見立て

## 受け入れ条件

- 4 環境の要約の行 (2 回ずつ) と、層の時刻が取れた環境ではその内訳
- 測れる層の一覧 (環境ごと、取り方と精度)
- S1 で足す型と条件の見直し (要るものの順)
- `rake regress` が通る (アプリを足しただけなので軽く)

## 触ってよい範囲

- fmruby-core: app/test/ に scroll_lab のアプリを足す、doc/scroll_lab/ に報告を置く。計装を足す必要が出たら、ログを
  1 行足す程度までにし、それ以上 (リンクのプロトコル・描画の経路の変更) は止まって返す
- ブランチ: develop の本体の checkout でよいが、作業の前に `git status` を見て、ユーザの未コミットの変更があれば触らない。
  `rake clean_all` はしない。sim・ブラウザ版・ネイティブ版のビルドは要るときだけ (古いと起動の道具が断るので、出たコマンドで)
- fmruby-graphics-audio は読むだけ (計装を足す必要が出たら止まって返す)
- 実機は使わない (S2 で)。push しない。コミットは develop にしてよい (`feat(scroll_lab): ...`・`docs(scroll_lab): ...`)

## 止まる条件

- 層の時刻を取るのに、リンクのプロトコルや描画の経路を変える必要が出たとき (案を書いて返す)
- 内蔵 RAM が増える変更が要るとき
- 3 時間を超えるとき (途中までを返す)

## 決まり

- 報告は日本語の常体で doc/scroll_lab/report/s0.md に置く。plan.md には触らない (親が直す)
- コミットのトレーラ: `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>` と
  `Claude-Session: https://claude.ai/code/session_01Ay4JVQtvCrK2E7qBG9KRWK`
- sim・ブラウザ版・ネイティブ版は MCP の fmrb ツール (sim_*・web_*・native_*) で。sim が既に動いていたらユーザのものかも
  しれないので、落とさずに使うか、止まって返す
- 起こしたプロセスは自分の PID だけで止める (`pgrep -x 名前 -a`。`pgrep -f`・`ps | grep` は使わない)
