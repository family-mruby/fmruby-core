# ゲーム向けのタイルとスプライトの改善

> 状態: 進行中 | 更新: 2026-12-15 | 見下ろし型 RPG (family-mruby-apps の rpg_demo) を TileMap・TileRing・スプライトで作って当たった本体の制限と、その改善案

## 目的

family-mruby-apps の rpg_demo を、見下ろし型の JRPG のデモとして作り直している (2026-12-14 から)。
地図は本体の TileMap・TileSheet・TileRing と `set_viewport` で描き、人はスプライトにした。
この形で歩けるところまでできたが、本体の制限をいくつか回り道でしのいでいる。
ここに、見つかった制限・その根拠・改善案・アプリの側で消せる回り道を残す。

アプリ側の記録は family-mruby-apps の `apps/rpg_demo/doc/notes.md` (第1段) にある。

## 方針

- 先に、アプリが今まさに困るもの (スプライトの透過色、スプライトの絵の数) を直す。
  説明の直しと、Ruby だけで済むもの (fmrb-tilemap.rb) は小さいので同じ頃にまとめる
- 描画の境界の命令 (fmrb_link_protocol.h) を足す・変えるものは、命令の大きさと
  描画側の記憶を見積もってから決める
- 回り道で動いているアプリ (rpg_demo) を壊さない。直ったら、アプリは回り道を外す
- 描画の実装は 2 つある。sim・Retro は fmruby-graphics-audio (RGB332 の絵、`main/graphics/`)、
  Modern の ESP32 (P4) は fmruby-core の `main/drivers/display_local/` (RGB565 の絵)。
  スプライトとタイルの直しは両方に入れ、両方で確かめる (マスクの解放・BLEND_RECT と同じ形)。
  上限の値も実装ごとに違う

### 進める順 (2026-12-14)

1. S1 透過色: 済 (2026-12-14)。原因は display_local だけで、sim (graphics-audio) には無かった。
   下の S1 の「確かめた結果」
2. T1〜T4: 済 (2026-12-14、report/t.md)。sim の Modern と P4-Nano で試験アプリ tile_ring_redraw を確認。
   TileRing の `clear_color` は既定 0 で塗る (費用は 1 マス約 0.044 ms、見え方の変わるアプリは無かった)
3. D1: 済 (同)。ただし `set_viewport` は Linux の sim (graphics-audio) では効かないと分かった。
   効くのは display_local (Modern の ESP32・Linux 版・ブラウザ版)。sim には足さない (2026-12-14 ユーザ決定:
   アプリは runtime = Linux 版で作るので困らない)。.rbs の分け方 (HW_FAMILY と BOARD・NATIVE) のまま
4. S2: 済 (2026-12-14、report/s2.md)。案 A と案 B の両方、案 B は Modern だけ (ユーザ決定)
5. J1: 済 (2026-12-14)。上流で解消済みだった。下の J1

## 見つかったことと案

### S1. スプライトが絵の透過色を使わない (色 0 しか抜けない) — 済

- 確かめた結果 (2026-12-14、試験 `flash/app/test/sprite_key.app.rb`: 0x00・0x01・0x49 の帯の絵を
  それぞれの鍵で置き、PNG の透ける画素を鍵 0x01 で読む行も置く):
  - sim (graphics-audio) は、どの鍵も、PNG を読んだ絵も正しく抜けた。直すことは無い
  - 「実行環境」は family-mruby-apps の runtime、つまり Linux 版 (.deb) で、P4 と同じ display_local で描く。
    直す前の Linux 版 (native) で、下の P4 の見立てどおりになった: 鍵 0x01 は 0x01 が濃い青で残り黒が抜け、
    鍵 0x49 は何も抜けない
  - 直し: `display_local_sprite.cpp` の合成で、鍵を `lgfx::rgb332_t` で渡す。Linux 版と P4-Nano で、
    sim と同じ見え方になった。display_local で鍵を `uint32_t` で渡す所はここだけだった
  - アプリの回り道 (鍵 0) は、直したリリースが runtime に入るまで要る。それまで app-guide の項目は残す

- 現象: `SpriteImage.new(..., transparent_color: 0x01, use_transparent: true)` の絵を
  SpriteInstance で置くと、0x01 の画素が濃い青 (0,0,85) のまま出る。`load_bmp` で読んでも
  (PNG の透ける画素は 0x01 になる)、`set_transparent(0x01, true)` をしても同じ。
  `transparent_color: 0` の絵だけが抜ける。Linux sim (実行環境) で確かめた。実機は未確認。
  P4 は絵を RGB565 で持ち、合成も別のコード (display_local_sprite.cpp) なので、
  原因も直す場所も sim と同じとは限らない。P4 でも同じ 2 枚で確かめる
- 同じ絵でも `draw_tile_raw` では 0x01 が抜ける。透過の canvas (`create_canvas_gfx(transparent: true,
  transparent_color: 0x01)`) も 0x01 が抜ける
- 根拠の候補: fmruby-graphics-audio `main/graphics/sprite_manager.cpp` の
  `sprite_manager_composite()` は `lgfx::rgb332_t` を作って `pushSprite(render_buf, x, y, trans_color)` に渡す。
  抜ける 2 つの道は、DRAW_TILE が生の画素値をそのまま比べ (`graphics_handler.cpp` の
  FMRB_LINK_GFX_DRAW_TILE)、canvas の push が `uint8_t` を渡している。色の型の変換で、
  0 以外の鍵がずれている見込み。**まず 0x01 と 0x49 の絵を 1 つずつ置いて確かめる**
- P4 (読んだだけ、未確認): `display_local_sprite.cpp` の合成は `pushSprite(target, dx, dy,
  (uint32_t)img->transparent_color)` と渡す。LovyanGFX は `uint32_t` の色を RGB888 と読む
  (`colortype.hpp` の `convert(uint32_t)` → `convert_rgb888`)。鍵 0x01 は (0,0,1) になり、RGB565 では
  真っ黒 0x0000 になる。つまり P4 では、鍵 0x01 の絵は 0x01 の画素が残り、代わりに真っ黒の画素が抜ける見込み。
  鍵 0 は 0 のままなので、色 0 の約束 (下の回り道) は P4 でも効く。sim とは原因が違うので、直す場所も別
- 案: 合成の鍵を、canvas の push と同じ渡し方にそろえる (または DRAW_TILE と同じく生の値で比べる)。
  P4 は鍵を `uint8_t` (RGB332 と読まれる) か `lgfx::rgb332_t` で渡す
- 回り道 (rpg_demo): 透ける色を 0 に決め、PC の焼き込みで、透ける画素を真っ黒、元から黒い画素を
  (36,0,0) にしている。直れば、絵の黒をそのまま使える

### S2. スプライトの絵の数 (sim・Retro は全体で 64 枚、P4 は 160 枚) と、1 体のコマが 8 枚まで

- 決定 (2026-12-14 ユーザ): 案 A と案 B の両方。案 B は Modern だけ (Retro は今のまま)

- 現状: sim・Retro は `SPRITE_MAX_IMAGES` 64 (graphics-audio の sprite_manager.h、全アプリとデスクトップで共有)。
  P4 は `DISPLAY_LOCAL_MAX_SPRITE_IMAGES` 160・`DISPLAY_LOCAL_MAX_SPRITE_INSTANCES` 320
  (fmruby-core の display_local_sprite.h)。
  `FMRB_SPRITE_MAX_FRAMES` 8 (fmrb_link_protocol.h。CREATE_SPRITE_INSTANCE の命令に絵の番号を並べて送る)
- 困ること: 人 1 種が 4 向き × 2 歩 = 8 枚。仲間 4 人で 32 枚、町の人の見た目を 4 種足すと sim・Retro の
  64 枚に届く (P4 の 160 枚なら 20 種)。アプリは実行環境 (sim) で作るので、P4 向けのアプリでも 64 枚が先に効く。
  歩きを 4 コマにする、攻撃や倒れのコマを足す、もできない。9 枚以上渡すと `argument out of range`
  とだけ出て、原因が分からない (.rbs にも上限が書いてない)
- 案 A (推奨): スプライトに「1 枚の絵のうち、どの矩形を出すか」を持たせる命令を足す
  (例: `SpriteInstance#source_rect = [x, y, w, h]`、命令 SET_SPRITE_SOURCE)。人の絵は 1 枚のシートの
  ままで済み、絵の数もコマの数も制限にならない。合成は矩形の分だけ pushSprite の元をずらす。
  命令を足すので、描画側 2 つ (graphics-audio の sprite_manager と P4 の display_local) に加えて、
  境界の生成器 (tools/boundary/gen.rb) から Lua・MicroPython・WASM の包みにも届く
- 案 B: 上限を上げる (絵 256・コマ 16)。命令が 16 バイト大きくなり、描画側の表も増える
- どちらにしても、上限を超えたときのエラーに数を入れ、.rbs に上限を書く

### T1. TileMap を文字列から作れない

- 現状: `TileMap.new(path)` はファイルを `File.read` するだけ (fmrb-tilemap.rb)
- 困ること: 1 つのファイルに地図とほかの表 (通れるか・出口) を入れると、TileMap に渡せない
- 案: `TileMap.from_bytes(str)` (詰めた形と JSON のどちらも)。中身は今の `load_packed` / `load_json`
- 回り道 (rpg_demo): `class RdTileMap < TileMap` が private の `load_packed` を呼んでいる

### T2. TileSheet の透過色が 0 に決まっている

- 現状: `TileSheet#initialize` が `SpriteImage.new(..., transparent_color: 0, use_transparent: true)` で作る
- 案: `TileSheet.new(..., transparent_color: 0)` を足す (既定は今のまま 0)

### T3. TileRing がマスを消さずに押す / 描き直しを頼めない

- 現状: `ensure_view` は新しく見えたマスに層を順に押すだけで、先に消さない (コードの NOTE のとおり)。
  見えている範囲が前と同じなら何もしない。マスの中身が変わったことを伝える口がない
- 困ること: 地面の層に透ける画素や空のマス (地図の外) があると、前の絵が残る。
  水のアニメ・開いた宝箱・開いた扉のように地図が変わっても、描き直せない
- 案:
  - `TileRing.new(..., clear_color: nil)`: 色を渡すと、押す前にそのマスを塗る
  - `TileRing#invalidate(x, y)` と `#invalidate_all`: 次の `ensure_view` で押し直す
    (今の `@stamped` の印を -1 に戻すだけ)
  - TileMap に `set_tile(x, y, id, layer:)` (詰めた形なら setbyte)
- 回り道 (rpg_demo): 地図のまわりに縁を足し、見える所にいつもタイルがあるようにしている。地図の変化はまだ扱っていない

### T4. `walkable?` が速いのはタイル番号 30 未満だけ

- 現状: `build_walkable_mask` が 30 以上の番号でビットの表をあきらめ、`index` の線形探索に落ちる
- 案: 256 バイトの String を表にして `getbyte` で引く
- 回り道 (rpg_demo): 使わず、マスごとの印を自前の表で持つ

### D1. 説明 (.rbs・ガイド) の直し

- `set_viewport` / `clear_viewport`: 「Modern (ESP32-P4) だけ、`CHIP_MODEL == "ESP32-P4"` で分ける」とあるが、
  Linux sim (`CHIP_MODEL` は "linux") でも効く。この書き方どおりに分けると sim で試せない
  (古い rpg_demo がそうなっていた)。効く環境を並べ、分け方の例を直す
- `create_canvas_gfx` の `z_offset:`・`transparent:`・`transparent_color:` が .rbs の説明にない。
  地図の上にウィンドウを重ねるのに要る
- スプライトの上限 (S2、実装ごとの値) と、直るまでの透過色の扱い (S1、鍵は 0 にする)

### S3. スプライトの重なりの順 (z) を後から変えられない (rpg_demo 第2段、2026-12-14) — 済

- 現状: z は `create_sprite_instance` で決まり、変える命令が無い。人が縦に並ぶと、下の人の頭が上の人の足の後ろになる
- 決定 (2026-12-14 ユーザ): 足す。`FmrbGfx#set_sprite_z(instance_id, z)` と `SpriteInstance#z=`。
  描画側 2 つ (graphics-audio・display_local) と境界の生成器 (Lua・MicroPython・WASM) に入れる。指示書は instruction_s3c1.md
- 結果 (report/s3c1.md): 命令 SET_SPRITE_Z、通信プロトコルのバージョンは S2 で上げた 9 のまま (リリースごとに 1 つ、2026-12-14 ユーザ)。sim の Retro・Modern、Linux 版、
  P4-Nano で z の入れ替えを確認。同じ z どうしの順は決まっていない (並べ替えが安定でない) と .rbs に書いた

### C1. 1 つのアプリの追加の canvas が 2 枚まで (rpg_demo 第2段、2026-12-14) — 済

- 現状: `FMRB_APP_MAX_EXTRA_CANVAS` 2 (fmrb_app.h)。3 枚目は `Extra canvas limit reached (2)`。
  rpg_demo は地図の canvas と、窓をまとめた canvas で 2 枚を使い切っている
- 決定 (2026-12-14 ユーザ): Modern だけ 4 枚に。Retro は 2 枚のまま (WROVER は canvas 1 枚ごとに画面分の画素を 2 つ持つ)
- 結果 (report/s3c1.md): 文脈の枠の数はチップで、作れる数は機種で分けた (機種の印は一部の部品にしか付かないため)。
  画面全体の canvas は P4 で 8 → 10、graphics-audio の Linux 版は Modern のとき 10 (Retro の sim と WROVER は 8)。
  文脈の表は PSRAM。P4-Nano で 4 枚作れることを確認

### C2. 追加の canvas を見せる・隠す、ほかの言語からも作る (2026-12-14) — 済

- 現状: canvas を見せる・隠す命令 (SET_CANVAS_VISIBLE) はあるが、使うのはカーネルの一時停止・再開だけで、
  アプリの API が無い。`create_canvas_gfx`・`delete_canvas_gfx` はキーワード引数の包みなので
  `%a{fmrb.internal}` (境界に載らない) で、Ruby のアプリからは使えるが Lua・MicroPython・WASM からは作れない
- 決定 (2026-12-14 ユーザ): 見せる・隠すを足す。作る・消すも境界に載せ、アプリから使える印にする。
  指示書は instruction_c2.md
- 結果 (report/c2.md): `FmrbGfx#set_visible`・`visible?`、境界に `create_canvas_gfx_raw`・`delete_canvas_gfx_raw`
  (Lua・MicroPython・wasm・SDK)。隠した canvas は再開でも隠れたまま。本体の canvas は ArgumentError。
  通信プロトコルは変えていない。`FmrbGfx#destroy` は追加の canvas を消して枠を空ける。sim の Retro と Linux 版で確認

### W1. 画面の一番下に一瞬白い線が出る (rpg_demo 第8段、2026-12-15)

- 出方: 周りが黒い地図で上へスクロールすると、画面の一番下に一瞬白い横線。GPD (Linux 版) と P4-Nano の両方。
  実行環境の画面取りには写らない (取りこぼしがあるので、合成に無いとは言えない)。rpg_demo の notes.md が詳しい
- 指示書は instruction_w1v1.md
- 調べた結果 (2026-12-15、report/w1v1.md): 未解決。native (426x240 と 640x360) で試験アプリ viewport_scroll と
  rpg_demo を動かし、合成した絵の一番下の行を数えたが白は 0 回。拡大して送る段階にも白を作る所は無い。
  押し続けて歩く場面と P4 実機が残り。432x240 は JPEG の符号器の幅そろえ (別物)

### V1. viewport を動かすだけで合成が走る (rpg_demo 第8段、2026-12-15)

- 現状: SET_CANVAS_VIEWPORT が合成を求めるので、アプリが present する前の絵 (背景だけ動いて人が前の位置) が出る。
  rpg_demo は viewport を present の直前に動かして避けた
- 決定 (2026-12-15 ユーザ): viewport の変更は次の present で効かせる。指示書は instruction_w1v1.md
- 止めた (2026-12-15、report/w1v1.md): 2 つの rpg_demo と TileRing の説明の形は、輪の canvas を present せず
  `set_viewport` のあと主の canvas を present する。「その canvas の次の present」では地図が 1 マスごとにしか
  動かなくなる。案は「同じアプリのどれかの canvas の次の present」(推奨) ほか。決め待ち

- 結果 (2026-12-15): 案①に決定 (ユーザ)。SET_CANVAS_VIEWPORT は値を覚えるだけにし、どれかの canvas の次の present
  (PUSH_CANVAS で画面へ) で取り込む。canvas は持ち主のアプリを覚えていないので、ほかのアプリの present でも取り込まれる。
  アプリも説明も直さずに済んだ (どれも viewport のあとに主の canvas か地図の canvas を present する)

### J1. JSON.parse が日本語を含む文字列で遅い (参考、上流) — 上流で解消済み

- 現状: picoruby-json (picoruby の mrbgem、Ruby で書かれている) は `String#[]` で 1 文字ずつ進む。
  日本語があると毎回先頭から文字を数え、長さの 2 乗で遅くなる。dungeon_tale の 8.6 KB で約 21 秒 (P4-Nano)
- 回り道: ノヴァ戦線・dungeon_tale・rpg_demo が、`getbyte` と `byteslice` で進む読み手を写して持っている
- 確かめた結果 (2026-12-14、コードを読んだだけ。速さは測っていない): 上流の picoruby-json は、手元が追従した
  39c6c132 の時点で Parser も Digger も `getbyte` / `byteslice` で byte 単位に進む (`String#[]` で進む所は無い)。
  手元の写し (lib/upstream/patch/picoruby-json) も同じで、2026-12-08 の追従から入り、3.5.0 で公開された。
  上流に出すものは無い。21 秒はそれより前のファームでの値の見込み
- アプリ: 写した読み手は、`app_min_os = "3.5.0"` 以上にするなら外せる。外す前に P4 で 1 回測る

## スコープ

- 含む: S1・S2・S3・T1〜T4・C1・C2・D1・J1 (J1 は上流で解消済みと確かめた)
- 含まない: TileMap の形式の変更 (詰めた形の版 1 のまま)、地図エディタ

## 受け入れ条件

- S1: 0x01 の鍵の絵が、スプライトで抜ける (sim と P4 の実機)
- S2: 1 枚のシートの矩形を出すスプライトで、人 10 種 × 8 コマを同時に出せる。上限のエラーに数が出る
- T1〜T3: rpg_demo が回り道 (RdTileMap の子クラス、地図の縁の水増し) なしで同じに動く
- D1: .rbs の説明が上のとおりになっている

## 未確定事項

- 「実行環境」の取り違え: family-mruby-apps の runtime は Linux 版 (display_local) で、fmruby-core の sim
  (graphics-audio) ではない。上の S1 と D1 の見立てはどちらもこれで外れた。スプライトの絵の上限も、
  runtime は P4 と同じ (3.5.3 で 160 枚)
- report/t.md の残件: sim を上げた直後の最初の 1 回だけ、輪 A の 1 マスが前の絵のままだった (再現せず)
