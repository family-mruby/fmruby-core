# T1〜T4・D1 の報告: タイルの道具と説明の直し

> 状態: 完了 | 更新: 2026-12-14 | 指示書 instruction_t.md の実装と確認の結果。set_viewport が Linux の sim で効かないことが分かった (見立てと違った点)

## 足した API (fmrb-tilemap.rb)

- **T1** `TileMap.from_bytes(str)`: `.map.bin` のバイト列でも `.map.json` の文字列でもよい。中身は今の
  `load_packed` / `load_json` (`TileMap.new(path)` と共通の `_load` を通る)。詰めた形の文字列は写さずに
  そのまま持つので、`set_tile` はその文字列を書き換える (.rbs に書いた)
- **T2** `TileSheet.new(..., transparent_color: 0)`。あわせて `TileSheet#gfx` (押す先の canvas) を読めるように
  した (TileRing が塗るのに使う)
- **T3**
  - `TileRing.new(..., clear_color: 0)`: マスに層を押す前に `fill_rect` で塗る。nil で塗らない (前の動き)
  - `TileRing#invalidate(x, y)` (地図のマスの座標。輪に今そのマスがあるときだけ印を -1 に戻す) と
    `#invalidate_all`。どちらも「押し直しがある」印を立て、次の `ensure_view` は見えている範囲が前と
    同じでも早抜けしない
  - `TileMap#set_tile(x, y, id, layer: 0)`: 詰めた形は setbyte (nil は 0xFF、番号は 0〜254)、JSON は配列を
    書き換える。地図の外・無い段・入らない番号は ArgumentError。TileRing には自動で伝えない (.rbs に書いた)
- **T4** `walkable?`: 256 バイトの String を表にして `getbyte` で引く。表に入らない番号 (JSON の 256 以上や
  整数でないもの) が walkable_tiles にあるときだけ、今までどおり `index` で探す。返す値は同じ
  (rpg_demo の 64x64 の地図の全マスで、表と `include?` の答えが一致することを CRuby で確かめた)

## clear_color の既定: 0 で塗る

- 決め方 (指示書のとおり): 見え方が変わるアプリと、費用を調べた
- **TileRing を使うアプリ**
  - fmruby-core の `flash/app/game/rpg_demo/rpg_demo.app.rb`: `CHIP_MODEL == "ESP32-P4"` のときだけ使う。
    地図は 1 段で、空のマスは 0 個。タイルの絵 (world.png) に色 0 (黒) の画素は無い。カメラは地図の中に
    留める。よって塗っても見え方は変わらない
  - family-mruby-apps の `apps/rpg_demo/engine/view.rb` (読んだだけ。リリース済みの runtime で動く):
    地図が替わるたびに同じ canvas に新しい TileRing を作る。今は前の地図の絵が空のマスに残りうる所を、
    地図の縁の水増しで隠している。塗ると前の絵は残らないので、悪くはならない
  - tour の Tiles のページ・`tile_map_test`・`ring_probe`・`json_probe` は TileRing を使っていない
    (draw_tile_raw か TileMap#render)
- **色**: 0。作ったばかりの canvas は、両方の描画側で全部 0 になっている (display_local は
  `ppa_alloc_buffer` が memset 0 と render 側の `clear(0)`、graphics-audio は mempool の memset 0)。
  透過の canvas でも、作った直後の中身は鍵の色ではなく 0。だから 0 で塗ったマスは「まだ何も描いていない
  マス」と同じに見える。canvas の背景色を問い合わせる口は無く、作ってから塗った色は TileRing には
  分からない (そういうアプリは今は無い)
- **費用**: 新しく押すマス 1 つにつき `fill_rect` が 1 つ増える (押す命令は層の数だけ)。1 マス歩くと、
  core の rpg_demo (176x176 の見える範囲) で 11〜12 個、apps の rpg_demo (426x240) で横に 15〜16 個・
  縦に 27〜28 個。sim (x86) で測った core 側の時間は、2 段の地図の輪 24 マスを 50 回押し直して
  塗りあり 111〜115 ms・塗りなし 59〜62 ms (3 回)。1 マスあたり +0.044 ms、core の rpg_demo の 1 歩で
  +0.5 ms ほど (1 コマは 33 ms、1 歩は 4 コマ)。P4 では VM が遅いぶん倍率がかかるが、増えるのは
  「押すマスの数と同じ数の境界の呼び出し」で、TileSheet#stamp (キーワード引数の Ruby の呼び出しを
  挟む) より軽い。無視できると見て、既定は塗るにした。気になるアプリは nil を渡す

## D1 の .rbs

- `set_viewport` / `clear_viewport` (fmrb_gfx.rbs): 効くのは core が自分で描く所 (Modern の ESP32・
  Linux 版・ブラウザ版。どれも display_local)。**Linux の sim (Retro・Modern とも) と Retro の ESP32 は
  効かない**と書いた (下の「見立てと違った点」)。分け方の例は `CHIP_MODEL == "ESP32-P4"` をやめて
  ```ruby
  @scroll =
    FmrbConst::HW_FAMILY == "modern" &&
    (FmrbConst::BOARD != "linux" ||
     FmrbConst::NATIVE)
  ```
  にした。HW_FAMILY は Modern の sim でも "modern" なので、それだけでは sim を入れてしまう。BOARD は
  sim とネイティブ版で "linux"、ブラウザで "wasm"、ESP32 は板の名前。NATIVE はネイティブ版だけ true。
  今のコードで display_local かどうかを直接言う定数は無い (core の中の `fmrb_host_display_caps()` は
  Ruby に出ていない)。指示書の「sim でも試せる分け方」は、sim が命令を捨てるので作れない
- TileRing.new の「Modern 専用」を「set_viewport が効く所だけで使う」に直した
- `create_canvas_gfx` (fmrb_app.rbs): シグネチャをキーワードの形
  (`width:, height:, ?z_offset:, ?transparent:, ?transparent_color:`) に直し (sig/README の「その API を
  触る段で直す」)、`z_offset:` (アプリの canvas の順に足す。既定 1 で上)・`transparent:`・
  `transparent_color:` (作った直後は全部 0 なので、0 なら描くまで透ける)・1 アプリ 2 枚までを書いた
- スプライトの透過色 (fmrb_sprite.rbs の SpriteImage.new と set_transparent): 0 以外の色は Modern の
  ESP32・Linux 版・ブラウザ版では 3.5.3 より後のファームで効き、それまでは 0 だけ (sim と Retro は前から
  効く)。0 以外を使うアプリは `app_min_os` を 3.5.3 より後の版にする、と書いた
- TileSheet・TileMap・TileRing の新しい引数とメソッド (fmrb_tile.rbs)
- 要約行はどれも 111 バイト以内。境界の生成器が読む要約行は変えていないので、生成物の変化は無い
  (`boundary:check` 通過)

## 確認の結果

- `rake clean` → `rake build:linux` (Modern: fmruby-core/.env に一時に `FMRB_HW_TARGET=TAB5` を足した)、
  終わりに .env を戻して `rake build:linux` (既定の Retro)。sim は落としてある
- `rake regress`: host 47 組すべて通過、描画の記録 359 件すべて通過
- ホストの試験: fmrb-tilemap.rb の試験の置き場は test/ に無かったので、指示書どおり試験アプリにした
  (rakelib/ に試験を足すのは範囲の外)。作業中の確かめとして CRuby で、rpg_demo の地図を
  `new`・`from_bytes` (bin・JSON) で読んだ全マスの一致と walkable? の一致、set_tile、invalidate の数を
  見た (残していない)
- 試験アプリ `/app/test/tile_ring_redraw.app.rb` を Modern の sim で見た: 10x6 の地図 (2 段) を
  `from_bytes` で作り、同じ地図の JSON と全マス比べる。6x4 マスの輪を 2 つ (A: 既定、B: `clear_color: nil`)、
  見える範囲を列 0〜4 から 6〜10 へ動かす
  - 左の 5 行がすべて ok (from_bytes の一致、walkable? の 40 番、set_tile nil、同じ範囲で描かない、
    invalidate で描く)
  - 地図の外の列 10 が入った枠 4: **A は黒、B は前の列 4 (木つき) が残る**
  - A の (7,1) が set_tile + invalidate で砂に描き変わった
  - 鍵 0xE3 の TileSheet の木は、まわりに草が見え、マゼンタは出ない
  - キー v で輪 A に set_viewport(16, 0, 48, 32): 画面は変わらず、graphics-audio のログに
    `Unknown graphics command: 0x57` (下)
- 一度だけ: sim を上げた直後の最初の起動で、A の枠 0 だけが前の絵 (列 0 の草) のままだった
  (B は正しかった)。描画側の絵を消して送り直した起動を含め、その後に起こし直した 3 回は起きなかった。エラーのログは
  無い。原因は分かっていない
- やっていない: ESP32 のビルド、実機、ネイティブ版・ブラウザ版での輪の目視 (set_viewport が効く所)、
  regress:screens・:run・:size

## 見立てと違った点

- **set_viewport は Linux の sim では効かない**。plan の D1 は「Linux sim でも効く」としていたが、
  graphics-audio に SET_CANVAS_VIEWPORT (0x57) を受ける所は無く、Modern の sim でも
  `Unknown graphics command: 0x57` で捨てられる (試験アプリで確かめた)。効くのは display_local
  (Modern の ESP32・ネイティブ版・ブラウザ版) だけ。S1 で分かった「実行環境」= Linux 版 (display_local)
  の取り違えと同じ形と見られる。説明は事実のとおりに直したが、指示書の「sim でも試せる分け方」は
  描画側に手を入れないとできない (範囲の外なので止めた)。選べる先:
  graphics-audio に viewport を足す (描画の実装)、または描画側の能力 (`fmrb_host_display_caps`) を
  FmrbConst に出す
- T2 の「0 以外の鍵は S1 の直しで効く」: タイルの道 (DRAW_TILE) は display_local でも前から鍵を
  RGB565 に直して比べていて、S1 の不具合はスプライトの合成だけだった。TileSheet の鍵は描画側を問わず
  効く。新しいのは `transparent_color:` の引数そのもの (3.5.3 より後のファームから)
- TileRing を使うアプリは、指示書の想定 (flash/app・tour・試験) のうち core の rpg_demo だけだった

## 残件

- set_viewport を sim で効かせるか、能力を Ruby に出すか (上)。決まったら set_viewport の説明の例を直す
- core の `flash/app/game/rpg_demo` は今も `CHIP_MODEL == "ESP32-P4"` で分けている (範囲の外なので
  触っていない)。ネイティブ版とブラウザ版でも輪の道を使えるので、上の式に替えられる
- 輪の道 (clear_color・invalidate) のネイティブ版と P4 実機での目視
- 最初の起動で一度だけ見えた枠 0 の描き残し (再現せず)
- rpg_demo (family-mruby-apps) が新しい API に移るときに、RdTileMap の子クラスと縁の水増しを外す
  (受け入れ条件 T1〜T3 はアプリ側で確かめる)
