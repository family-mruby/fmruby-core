# S3・C1 の指示書: スプライトの z を後から変える、Modern の追加の canvas を 4 枚に

> 計画: plan.md の S3・C1。決定 (2026-12-14 ユーザ)

## 作るもの

### S3: スプライトの z を後から変える

- 命令を 1 つ足す (例: SET_SPRITE_Z: instance_id, z)。非同期。次の合成から新しい順で重なる
- Ruby: `FmrbGfx#set_sprite_z(instance_id, z)` と包み `SpriteInstance#z=` (`#z` で読める)。.rbs に日本語と英語で
- 描画側 2 つ (fmruby-graphics-audio の sprite_manager、fmruby-core の display_local_sprite) に入れる。
  同じ z どうしの順は今の決まりのまま (今のコードを読んで .rbs に書く)
- 境界の生成器 (tools/boundary/gen.rb の表) に足し、Lua・MicroPython・WASM でも呼べるようにする。
  family-mruby-sdk の言語ごとの包みも、S2 の set_sprite_source と同じ形で (report/s2.md)
- 通信プロトコルの形を変えたら `rake wire:check`。バージョンを上げる決まりがあれば従う

### C1: Modern の追加の canvas を 4 枚に

- `FMRB_APP_MAX_EXTRA_CANVAS` を Modern 4、Retro 2 に分ける (S2 と同じく、コアはビルドの機種
  `FMRB_HW_FAMILY_MODERN` で分かる)。エラーの文に機種を入れる (例: `Extra canvas limit reached (2, Retro)`)
- 描画側で canvas の全体の数が足りるかを確かめる (display_local と、Modern の sim を受け持つ
  graphics-audio の Linux 版)。足りなければ Modern の分だけ上げる。Retro の ESP32 (WROVER) の表は変えない
- アプリの文脈の表が内蔵 RAM に置かれているかを確かめ、内蔵 RAM が増える形なら止めて報告する
- .rbs の `create_canvas_gfx` に、機種ごとの枚数を書く

## 触ってよい範囲

S2 と同じ (instruction_s2.md の「触ってよい範囲」)。それに加えて fmrb_app.h と、canvas の数を数える所。
push しない。

## 止まる条件

- 既存のアプリの動きが変わる直し方しか無いとき
- Retro の内蔵 RAM・WROVER の記憶が増える形しか無いとき、P4 の内蔵 RAM が増えるとき
- 見立てと違う事実が出たとき

## 確認 (時間も資源)

- `rake clean`、`rake build:linux` (両リポジトリ)、`rake regress`。落ちたものだけ見る
- 試験アプリ 1 本 (flash/app/test/ に): z を入れ替えると重なりが変わる行と、追加の canvas を 4 枚作る行
  (Modern は ok、Retro は 3 枚目で機種つきのエラー)。sim の Retro と Modern で 1 回ずつ、native で 1 回
- ESP32 のビルドはしない (親が P4 で見て、regress:size で内蔵 RAM を数える)

## report に書くこと

report/s3c1.md: 命令の形、各上限の値と置き場、内蔵 RAM の置き場の調べ、確認の結果、見立てと違った点、残件。
