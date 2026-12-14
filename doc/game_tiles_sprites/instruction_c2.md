# C2 の指示書: 追加の canvas を見せる・隠す、ほかの言語からも作る

> 計画: plan.md の C2。決定 (2026-12-14 ユーザ)

## 作るもの

### 見せる・隠す

- 追加の canvas の `FmrbGfx` に `set_visible(bool)` (と、今の値を読む `visible?`)。隠しても中身は残り、
  見せ直すと描いたままの絵が出る
- 命令は今ある `FMRB_LINK_GFX_SET_CANVAS_VISIBLE` を使う。描画側 2 つ (graphics-audio・display_local) は
  もう受けられるはずなので、読んで確かめる
- **カーネルの一時停止・再開とぶつけない**: 今は一時停止で canvas を全部隠し、再開で全部見せている
  (main/app/fmrb_app.c の suspend/resume)。アプリが隠した canvas は、再開しても隠れたままにする
  (アプリが決めた見え方を文脈に覚える)。アプリ本体の canvas に呼んだときの扱いも決めて .rbs に書く
  (止める・効かせる、どちらにしたかと理由を report に)
- checkpoint (doc/checkpoint F3、`FmrbGfx#_extra_canvas`) が追加の canvas を作り直すとき、見え方も運ぶ

### 作る・消すを境界に載せる

- `create_canvas_gfx`・`delete_canvas_gfx` はキーワード引数の包みなので `%a{fmrb.internal}` のまま残し、
  sig/README.md の決まり (包みは internal、隣に省略なしの `_raw` を境界に) に従って、
  境界に載る形 (例: `create_canvas_gfx_raw(width, height, z_offset, transparent, transparent_color)`) を足す。
  今の C のメソッド `_create_canvas` との関係は読んで決める
- Lua・MicroPython・WASM から作る・消す・見せる・隠すができるようにする (境界の生成器、
  family-mruby-sdk の言語ごとの包みも S2・S3 と同じ形で)
- .rbs の説明に、Window のアプリでは追いかけない注意と、機種ごとの枚数 (C1) を残す

### 通信プロトコル

- 形を変えずに済むはず。変えるなら、バージョンは 3.5.3 (8) から既に 9 に上がっているので 9 の行に足す
  (リリースごとに 1 つ。上げない)

## 触ってよい範囲

S2・S3 と同じ (instruction_s2.md の「触ってよい範囲」、report/s3c1.md で触った所)。push しない。
family-mruby-apps は触らない。

## 止まる条件

- 既存のアプリの動きが変わる直し方しか無いとき (一時停止・再開の見え方を含む)
- 内蔵 RAM が増えるとき
- 見立てと違う事実が出たとき

## 確認 (時間も資源)

- `rake clean`、`rake build:linux` (両リポジトリ)、`rake regress`。落ちたものだけ見る
- 試験アプリ 1 本 (flash/app/test/): 追加の canvas を 2 枚作り、キーで片方を隠す・見せる。見せ直したとき
  絵が残っていること。隠したまま Ctrl+Tab で裏へ回して戻し、隠れたままであること。
  sim の Retro で 1 回、native で 1 回。Lua か MicroPython から作る・隠すを 1 回
- ESP32 のビルドはしない (親が P4 で見る)

## report に書くこと

report/c2.md: API の形、一時停止・再開との関係の決め方、境界に載せた形、確認の結果、見立てと違った点、残件。
