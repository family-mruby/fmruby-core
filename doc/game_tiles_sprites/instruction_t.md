# T1〜T4・D1 の指示書: タイルの道具と説明の直し

> 計画: plan.md の T1〜T4・D1。S1・S2 は済 (report/s2.md)

## 目的

見下ろし型の RPG (family-mruby-apps の rpg_demo) が回り道なしで書けるように、`fmrb-tilemap.rb` を直し、
.rbs の説明を実際の動きに合わせる。描画の実装 (graphics-audio・display_local) と通信プロトコルには触らない。

## 作るもの

- **T1** `TileMap.from_bytes(str)`: 詰めた形と JSON のどちらも受ける (中身は今の `load_packed` / `load_json`)。
  `TileMap.new(path)` は今のまま
- **T2** `TileSheet.new(..., transparent_color: 0)`: 既定は今のまま 0。0 以外の鍵は S1 の直しで効く
- **T3**
  - `TileRing.new(..., clear_color: ...)`: マスに層を押す前にそのマスを塗る。nil で塗らない (今の動き)。
    **ユーザの決定 (2026-12-14): 大きな欠点が無ければ既定で塗る**。次を調べてから既定を決める:
    TileRing を使うアプリ (flash/app・tour・試験) を全部挙げ、既定で塗ると見え方が変わるもの
    (透ける画素の下に canvas の背景を見せているものなど) があるか、塗りの命令が 1 マスごとに増える費用
    (歩いている間の 1 コマで何個増えるか)。既定の色は、見え方が変わらない色を選ぶ (canvas の背景色を
    使えるならそれ)。見え方の変わるアプリがある、または費用が無視できないなら、既定は nil のままにして
    report に理由と数を書く
  - `TileRing#invalidate(x, y)` (地図のマスの座標) と `#invalidate_all`: 次の `ensure_view` でそのマスを押し直す
  - `TileMap#set_tile(x, y, id, layer: 0)`: 地図の中身を変える (詰めた形なら setbyte)。
    TileRing で見せているなら、呼び手が `invalidate` する (自動ではしない。.rbs にそう書く)
- **T4** `walkable?`: 256 バイトの String を表にして `getbyte` で引き、タイル番号 30 以上でも速くする。
  返す値は今と同じ
- **D1** sig/ の .rbs:
  - `set_viewport` / `clear_viewport`: 効く所を並べる (Modern の ESP32・Linux の sim と Linux 版・ブラウザ版。
    Retro の描画側は無視する)。`CHIP_MODEL == "ESP32-P4"` で分ける例をやめ、`FmrbConst::HW_FAMILY` など
    sim でも試せる分け方にする (今のコードで何が使えるかを読んで決める)
  - `create_canvas_gfx` の `z_offset:`・`transparent:`・`transparent_color:` の説明を足す
  - スプライトの透過色: S1 の直しで 0 以外の鍵も効くようになったことと、それより前のファームでは
    0 しか効かないこと (app_min_os で分ける) を書く
  - TileSheet・TileRing・TileMap の新しい引数とメソッドを .rbs に足す
  - 要約行 (1 行目) は両言語で 111 バイトまで。sig を直したら `rake clean` してからビルド (sig/README.md)

## 触ってよい範囲

fmruby-core (develop) の `lib/gems/picoruby-fmrb-app/mrblib/fmrb-tilemap.rb`、`sig/`、`test/` (試験)、
`flash/app/test/` (試験アプリ)、この企画の doc。境界の生成器が .rbs から何かを作るなら、その生成物も。
ほかは触らない。push しない。

## 止まる条件

- 既存のアプリ (tour の Tiles のページ、tile を使う flash/app のアプリ、試験) の動きが変わる直し方しか無いとき
- 描画の実装や通信プロトコルに手を入れないと済まないと分かったとき
- 見立てと違う事実が出たとき

## 確認 (時間も資源)

- `rake clean`、`rake build:linux`、`rake regress`。落ちたものだけ見る
- 足したメソッドのホストの試験を、既存の試験の置き場があればそこに足す (無ければ試験アプリで)
- 試験アプリ 1 本 (flash/app/test/tile_ring_redraw.app.rb など) を sim の Modern で 1 回見る:
  `from_bytes` で作った地図を TileRing で見せ、地図の外に空のマスがある所で `clear_color` が前の絵を消すこと、
  `set_tile` + `invalidate` でマスが描き変わること、0 以外の鍵の TileSheet が透けること。
  Modern の sim の作り方は report/s2.md に書いてある (終わったら既定の Retro に戻す)
- ESP32 のビルドはしない

## report に書くこと

report/t.md: 足した API、決めたこと (D1 の分け方の例など)、確認の結果、見立てと違った点、残件。
コミットは機能と report を分ける。件名は `<種類>(<場所>): <要約>`。
