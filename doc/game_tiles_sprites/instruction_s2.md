# S2 の指示書: スプライトの矩形 (案 A) と Modern の上限 (案 B)

> 計画: plan.md の S2。決定 (2026-12-14 ユーザ): 案 A と案 B の両方、案 B は Modern だけ

## 目的

人の絵を 1 枚のシートのまま使えるようにし (案 A)、Modern ではスプライトの絵とコマの数を増やす (案 B)。
Retro の上限と内蔵 RAM は今のまま。

## 作るもの

### 案 A: 置いた物が絵の一部の矩形を出す

- 命令を 1 つ足す (例: SET_SPRITE_SOURCE: instance_id, x, y, w, h)。矩形を決めた置いた物は、
  今のコマの絵のうちその矩形だけを (x, y) に出す。w または h が 0 なら絵の全体 (今の動き) に戻る。
  矩形は絵の中に切る (はみ出しは描かない)
- Ruby: `FmrbGfx#set_sprite_source(instance_id, x, y, w, h)` と、包み
  `SpriteInstance#source_rect = [x, y, w, h]` (nil で全体)。.rbs に日本語と英語で説明を書く
- 描画の実装 2 つの両方に入れる: fmruby-graphics-audio の sprite_manager (sim・Retro) と
  fmruby-core の display_local_sprite (P4・Linux 版)。透過色はどちらも今の鍵のまま
- 境界の生成器 (tools/boundary/gen.rb の表) に足し、Lua・MicroPython・WASM でも呼べるようにする。
  family-mruby-sdk の言語ごとの包みが表から作られる/検査される (tools/check_bindings.rb) なら、
  そちらにも足す。手で書く量が大きいと分かったら、そこで止めて報告する
- 線の形 (fmrb_link_protocol.h) を変えたら `rake wire:check` を通す。版を上げる決まりがあれば従う

### 案 B: Modern だけ上限を上げる

- Modern の上限: 絵 256 枚、1 体のコマ 16 枚。置いた物の数は今のまま (P4 320、graphics-audio 128)
- Retro の上限は絵 64 枚・コマ 8 枚のまま。**ESP32-S3 の graphics-audio の表の大きさを変えない**
  (内蔵 RAM を増やさない。線の命令がコマ 16 個分の枠を運んでも、S3 の表はコマ 8 個分で持つ)
- Linux の sim は、動いている機種 (Retro か Modern か) の上限に従う。sim の Retro で作ったアプリが
  Retro の実機で上限に当たる、ということが起きないようにする。機種の分かり方は今のコードを読んで決める
- P4 の display_local は 160 → 256 枚、コマ 16 枚
- 上限を超えたときのエラーに数を入れる (例: `frame_count 9 > 8 (Retro)`)。.rbs に機種ごとの上限を書く

## 触ってよい範囲

- fmruby-core (develop): main/drivers/display_local、components/fmrb_wire/include、lib/gems/picoruby-fmrb-app、
  main/app の境界、tools/boundary、sig/、flash/app/test (試験アプリ)、この企画の doc
- fmruby-graphics-audio (develop): main/graphics/sprite_manager.*、graphics_handler.cpp の sprite の命令
- family-mruby-sdk (main): 上のとおり、表から要る分だけ
- ほかは触らない。push しない

## 止まる条件

- 既存のアプリの動きが変わる直し方しか無いと分かったとき (コマ 8 枚以下・矩形なしのアプリは今と同じに動くこと)
- Retro の内蔵 RAM が増える形しか無いとき
- 見立てと違う事実が出たとき (例: 機種が実行時に分からない)

## 確認 (時間も資源)

- `rake build:linux` (両リポジトリ)、`rake regress`。落ちたものだけ見る
- 試験アプリ 1 本 (flash/app/test/sprite_sheet.app.rb など): 1 枚のシート (人 4 向き × 2 歩) から矩形で
  4 体を歩かせる行と、Modern でコマ 16 枚の 1 体、Retro でコマ 9 枚がエラー (数つき) になる行。
  sim の Retro と Modern で 1 回ずつ、native で 1 回見る
- ESP32 のビルドはしない (親がまとめて P4 で見る)。Retro の内蔵 RAM は、S3 の表の大きさが
  変わっていないことをコードで示す

## report に書くこと

report/s2.md: 命令の形、機種の分け方、各上限の値と置き場、触った所、確認の結果、見立てと違った点、残件。
コミットはリポジトリごとに、件名は `<種類>(<場所>): <要約>`。
