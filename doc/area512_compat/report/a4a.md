# A4a 報告: 本体の直し (efont 10 と、スプライトの絵に描く向け先)

> 状態: 完了 | 更新: 2026-12-06 | `set_font(:ja, 10)` が全端末で efontJA_10 を選ぶようにした (WROVER のファーム・P4 の font_ja の区画・sim 系)。スプライトの絵に描く向け先を canvas ごとにし、絵の透ける色を後から替える命令 (`SET_SPRITE_IMAGE_TRANSPARENT`、`SpriteImage#set_transparent`) を足した。link 7 → 8、GA 3.1.0 → 3.3.0。区画の表は変えていない。再現の試験 (`regress:screens` の `sprite_target`) は直す前に落ち、直した後に通る。指示書は instruction_a4a.md

## 1. コミット

どちらもブランチ `feature/area512-a4a` (develop から)。push はしていない。

| リポジトリ | コミット | 中身 |
|---|---|---|
| fmruby-graphics-audio | `9bb8ca1` feat(gfx): sprite image target per canvas, colour key change, efontJA_10 | 描画側の 3 つ (2・3 章) と GA 3.3.0 |
| fmruby-core | `aa3d16b1` feat(gfx,font_ja): sprite image target per canvas, colour key change, efont 10 | 線の形 (link 8)、core の命令・境界・display_local・Ruby・sig・SDK・MicroPython の qstr、フォントの像 |
| fmruby-core | `4f98a67a` test(regress): two apps check that drawing into a sprite image stays per canvas | 試験のアプリ 2 本、`regress:screens` の場面、描画の記録の代役、usage.md 9 章の表 |

この report と doc/area512_compat/ は追跡していない置き場にあるので、コミットしていない (指示どおり)。doc/README.md の変更 (前からあった物) にも触れていない。

## 2. スプライトの絵に描く向け先を canvas ごとに

### 2.1 直した所

| 所 | 中身 |
|---|---|
| `components/fmrb_wire/include/fmrb_link_protocol.h` | `fmrb_link_graphics_set_sprite_image_target_t` に `canvas_id` を足した (image_id の後ろ、4 B)。新しい命令 `FMRB_LINK_GFX_SET_SPRITE_IMAGE_TRANSPARENT` = 0x43 と `fmrb_link_graphics_set_sprite_image_transparent_t` (image_id・transparent_color・use_transparent、4 B) |
| `fmrb_link_version.h`・`fmrb.h` | link 8、`FMRB_GA_VERSION` "3.3.0" (履歴の注を足した) |
| `components/fmrb_msg/fmrb_gfx_msg.h`・`components/fmrb_gfx/fmrb_gfx_cmd.c/.h` | `GFX_CMD_SET_SPRITE_IMAGE_TRANSPARENT` (列挙の末尾) と組み立て。union の中の 4 B なので `gfx_cmd_t` は増えない |
| `main/kernel/host/host_task.c` | 向け先の命令に `cmd->canvas_id` を載せる。新しい命令を線の形へ |
| `main/app/fmrb_boundary_gfx.c` | 境界 `set_sprite_image_transparent(image_id, transparent_color, use_transparent)` (host の列を通る。前に頼んだ draw_tile は前の色) |
| `main/drivers/display_local/` | `p4_canvas_t::image_target` (PSRAM の表)。`get_sprite` は自分の canvas の向け先だけを見る。全体で 1 つの `g_sprite_target_id` を消した。`display_local_sprite_image_set_transparent` |
| graphics-audio `main/graphics/graphics_handler.cpp` | `canvas_state_t::image_target` (canvas_id の後ろの詰め物の 2 B に置いたので構造体は大きくならない) と画面 (canvas 0) 用の 1 つ。`resolve_draw_target` は命令の canvas の向け先だけを見る。全体で 1 つの `g_sprite_image_target` を消した。canvas を消すと向け先も消える |
| graphics-audio `sprite_manager.cpp/.h` | `sprite_manager_set_image_transparent` (置く・押す・型抜きは前から描くたびに絵の色を読むので、替えればそのまま効く) |
| `lib/gems/picoruby-fmrb-app/mrblib/fmrb-sprite.rb` | `SpriteImage#set_transparent(color, use = true)`・`#transparent_color`・`#use_transparent?` (mruby と Spinel で同じファイル) |
| `main/ruby/spinel/fmrb_app_base_spinel.rb` | Spinel の基底に `set_sprite_image_transparent` |
| `sig/fmrb_gfx.rbs`・`sig/fmrb_sprite.rbs` | 境界の関数と包み 3 つ。`set_sprite_image_target`・`SpriteImage#set_target` の説明に「向け替わるのはこの canvas だけ」 |
| 生成物 | `sdk/boundary.json`・`sdk/c/fmrb_boundary.h` (足しただけ)、MicroPython の qstr の表 |
| `tools/regress/recorder.rb` | 描画の記録の代役 (基準は変えていない) |

AREA512 の `Sprite#push(x, y, t)` は、A4b で「t が今の透ける色と違えば `set_transparent(t)` してから置く」に合わせる (互換の層は触っていない)。

### 2.2 再現の試験

- `flash/app/test/sprite_target_a.app.rb`: 48x48 の絵を緑で塗り、濃い緑の点を 8 つ打つ。点の間に 3 ms ずつ待つ (Ruby のループが次に描く物を考えている間、向け先が立ったままになる様子)。絵を赤い枠の中にスプライトとして置く。50 ms ごと。
- `flash/app/test/sprite_target_b.app.rb`: 自分の canvas を黄と水色で交互に塗る。50 ms ごと。
- `test/regress/screens/60_sprite_target.rb` (`rake regress:screens` の場面 `sprite_target`、retro・modern・native と -mruby): 2 本を開き、8 秒の間 0.1 秒おきに画面を取り、a の Window の中の赤い枠の内側に b の色が 1 点でも出たら落ちる。

| 時点 | 結果 |
|---|---|
| 直す前 (develop の sim、Retro) | 3 回とも落ちた。2〜3 枚目の画面で、枠の内側に b の色が約 1,740 点 (`Sprite target A` の絵が水色に塗られた。`retro_sprite_target_before.png`) |
| 直した後 (sim Retro) | `--attach` で 4 回、全部通った (48 枚ほど見て 0 点) |
| 直した後 (`rake regress:screens` の通し) | retro・modern・native の 3 つとも通った (native は display_local の経路) |

直す前に落ちることを見たのは sim の Retro (graphics-audio の経路) だけ。display_local (native・ブラウザ版・P4) は同じ形の全体で 1 つの向け先だったので同じく落ちたはずだが、直す前の native では流していない。

試験を作る途中で分かったこと: 2 本が向け先をすぐ戻す (Ruby の待ちが無い) と、host の列に入る順で間に割り込まれず、直す前でも通ってしまった。命令は列に入る順に描画側へ届くので、取り合いは「向けてから戻すまでの間にほかのアプリのタスクが命令を入れた」ときだけ起きる。A3 の tour は点を 60 個 Ruby で打っていたので起きた。

### 2.3 透ける色の命令

sim (Retro・Modern) で、マゼンタの縁と緑の中身の 16x16 の絵を、スプライトとして置いたものと `draw_tile` で押したものを青の上に並べ、3 秒後に `set_transparent(MAGENTA)` を呼んだ。両方とも縁が抜けて青が見えるようになった (`retro_fonts_and_key.png`・`modern_fonts_and_key.png` の下半分)。ブラウザ版・ネイティブ版・P4 は同じ display_local のコードだが、画面では見ていない。

### 2.4 線の形と版

- 今の決まり (doc/release.md の 2: 「GA に命令を足したら、GA の版と link の番号も上げる」) に合わせて link 7 → 8、GA 3.1.0 → 3.3.0 にした。GA の 3.2.0 はタグがある (3.1.0 と同じコミット) ので、次の版の番号にした。リリースのときに番号を付け直すかは、3.1.0 のとき (3.2.0 を付けて 3.1.0 に戻した) と同じくリリースで決める。
- 古い GA と新しい core (またはその逆) は、版の照合でつながらない (今までと同じ断り方。Retro の実機は S3 と WROVER の両方を焼き直す必要がある)。これを「組み合わせを壊す」とは見なさなかった: どの命令の追加でも同じ扱いで、黙って描き間違えるより断る方が今の決まりだから。
- `rake wire:check` は通る (`rake regress` の中)。

## 3. efontJA_10 を `:ja` の 10 に

### 3.1 直した所

| 所 | 中身 |
|---|---|
| graphics-audio `graphics_handler.cpp` の SET_FONT | 10 → `efontJA_10` (`FMRB_FONT_JA_EXTRA` の中、16 と太字 12 と同じ扱い)。`FMRB_FONT_JA_EXTRA` の注を測った値に直した (4 章) |
| core `display_local_task.cpp` の SET_FONT | 10 → `font_ja_get(FONT_JA_10)`、無ければ 12、それも無ければ美咲 8 |
| `fonts/font_ja/font_ja.h`・`font_ja_builtin.cpp`・`font_ja_partition.cpp` | `FONT_JA_10` (列挙の末尾)、ネイティブ版・ブラウザ版は M5GFX の `efontJA_10` をつなぐ。P4 は区画の像の `efont_ja_10` を引く |
| `tools/font_ja/font_ja_image.rb` | 像に `efont_ja_10` を足した (末尾) |
| `main/app/fmrb_boundary_gfx.c` | `set_font_raw(:ja, 10)` を通す (今までは ERR_ARG) |
| `fmrb-gfx.rb` | `FONT_AVAILABLE` (modern・retro とも) と `FONT_METRICS` に `[:ja, 10]` (全角 10・半角 5・半角カナ 10・行 10) |
| `fmrb_app_base_spinel.rb` | 同じ表と `resolve_font` |
| `sig/fmrb_gfx.rbs` | `set_font`・`set_font_raw` の大きさの一覧に 10。「Retro は 12 まで」という古い記述を直した (Retro も 16 を持っている) |

- **区画の像の版は上げていない**。像の形 (見出し・目録) は変わらず、目録に 1 行増えただけなので、版 (形の版) は 1 のまま。10 の無い古い像を読んだファームは「the font image has no efont_ja_10」とログに出し、10 を 12 で描く。像の CRC が変わるので、`rake flash:app_sync` (tools/fmrb_flash_keep.rb) は「端末の像がこのビルドのものでない」と止まり、全体を焼く (keep_home) よう言う。これは今の作り (doc/flash_layout F4) のまま。
- 字の幅は sim で測った: 行 `"ABCabc 012 あいう漢字 ｱｲ|"` の `text_width` が 10 で 135 (半角 13 x 5 + 全角 5 x 10 + 半角カナ 2 x 10)、画面の `|` の位置も合う (Retro・Modern)。efontJA_10 も半角カナを持たず全角の箱になる (12・16 と同じ)。

### 3.2 sim の画面

`a4a_probe` (scratch のアプリ、`flash/app/usr` に置いて後で消した) で 8・10・12・16 を並べた。10 は efont の字形で、8 (美咲) とも 12 とも違う。8・12・16 は前と同じ見え方 (描画の記録 `rake regress` の 308 件も変化なし)。

- Retro: `retro_fonts_and_key.png`
- Modern: `modern_fonts_and_key.png`

## 4. 大きさ

| 対象 | 前 | 後 | 差 |
|---|---|---|---|
| WROVER の graphics-audio の bin | 1,629,040 B (0x18db70) | 1,855,216 B (0x1c4ef0) | +226,176 B |
| WROVER のアプリの区画 (2,048,000 B) の残り | 418,960 B (20%) | **192,784 B (9%)** | 約 188 KB。ユーザ決定の「約 190 KB まで」に収まる |
| WROVER の内蔵 RAM (DRAM .bss / .data / IRAM) | 24,920 / 8,624 / 70,111 | 同じ | 0 (向け先は構造体の詰め物に置いた。最初は後ろに置いて .bss が +64 B になったので置き直した) |
| P4 の font_ja の像 | 1,083,882 B | 1,309,602 B | +225,720 B |
| P4 の font_ja の区画 (1,376,256 B) の残り | 292,374 B | **66,654 B** | 計画の見込み (約 65 KB) どおり |
| P4 (TAB5) のファーム | — | 7,076,528 B (区画の残り 1,246,544 B、15%) | regress:size の基準 (4452d6c5) から +864 B。フォントは区画にあるので増えない |
| S3 (NARYAv3) のファーム | — | 6,948,704 B | 基準から +4,368 B (境界・host の命令) |
| 内蔵 RAM (S3・P4、regress:size) | — | NARYAv3 DIRAM +0・IRAM +0、TAB5 DIRAM -8 | 増えていない |
| ブラウザ版 core_web.wasm | 7,760,873 B (12/3 のビルド、develop と同じコード) | 7,992,601 B | +231,728 B (gzip -9 で 3,153,820 → 3,319,204、+165,384 B) |

- WROVER の「前」は同じ木で graphics-audio の main/ の変更だけを stash して作ったもの (core は link 8 のヘッダのまま)。
- regress:size の「前」は基準の 4452d6c5 で、develop の HEAD ではない。差には develop の途中の変更も入る。基準の更新はしていない (親がする)。
- ブラウザ版の core_web.data は 2,763,303 → 3,309,088 B (+545,785 B) に増えたが、この変更は追跡している flash/ を変えていない (試験のアプリ 2 本は 3.5 KB ほど)。中身はヘルプ (`webflash/help`、871 KB) ほか。原因は調べていない。

## 5. 確認

| 道具 | 結果 |
|---|---|
| `rake regress` (最後のコミットの後) | ホスト 43 件・描画の記録 308 件、全部通った |
| `rake regress:size` | 2 台とも ok (上の表) |
| `rake regress:screens` (Retro・Modern・web・native・native-keys) | 35 件全部通った (10.1 分)。`sprite_target` は retro・modern・native で通った |
| 再現の試験 (直す前 / 後) | 落ちる (3/3) / 通る (上の 2.2) |
| ESP32 のビルド | graphics-audio (WROVER) と fmruby-core (TAB5) が通った。fmruby-core の NARYAv3 も regress:size の中で通った。焼いていない |
| `rake font_ja:test` | 24/24 (新しい像で `efont_ja_10` も読める) |

## 6. 見立てと違った点

- **今 10 を頼むと選ばれていたのは 12 で、8 (美咲) ではなかった**。core の `FmrbGfx.resolve_font` (と Spinel の `resolve_font`) は持たない大きさを 12 にする。指示書の「今は 10 を頼むと 8 が選ばれている」は、AREA512 の互換の層の側の読み替えのことかもしれない (互換の層は見ていない)。どちらにしても「10 を頼んでいるアプリは 10 に変わる」は決定どおりで、止まる条件には当たらないと見た。
- **`set_font_raw` は 10 を ERR_ARG にしていた**。表だけ直すと `set_font(:ja, 10)` が黙って描けなくなるので、境界も直した。
- **再現には「向けている間にほかのタスクが動く」ことが要る** (2.2)。単に 2 本を並べて速く描くだけでは起きない。
- **sig の「Retro は 12 まで」は古かった** (16 と太字 12 は WROVER にもある)。直した。

## 7. 撤回した仮説

- 最初は試験のアプリが毎フレーム描く量を多くし、待ち無しで回せば取り合いが出ると考えた。実際には描画側が 1 秒に約 650 命令しか捌けず、列が詰まって Window が出ないまま (present も 1 秒に 1 回ほど) になった。描く量を減らし、Ruby の待ちを向け先の間に入れる形にした。

## 8. 残件

- A4b: 互換の層の Sprite を、絵の向け先が canvas ごとになったことと `SpriteImage#set_transparent` に合わせる (`push(x, y, t)` の t)。A3 の「最後の全体の塗りの色を透ける色にする」の近似はやめられる。
- 実機での確認 (焼いていない): Retro は S3 と WROVER の両方の焼き直し (link 8)、P4 は font_ja の区画を含む全体の焼き直し (keep_home) が要る。実機で 10 の字と、2 本のアプリでの取り合いが無いことを見る。
- display_local の経路 (native) で直す前に試験が落ちることは確かめていない (2.2)。
- ブラウザ版の core_web.data の増え (4 章) の中身。
- regress:size の基準の更新 (親)。

## 9. 後片付け

- sim_down した。build-linux/ は既定 (Retro、NARYAv3) で作り直した (core)。graphics-audio の build-linux は最後のコミットのコードで作り直した。graphics-audio は最後に 426x240 を覚えているので、次の Retro の sim_up は 1 回起こし直す (sim_up が自分で直す)。
- ESP32 の build/: fmruby-core は TAB5 で、graphics-audio は WROVER で、どちらも最後のコミットのコードで作ったまま。
- scratch のアプリ `flash/app/usr/a4a_probe.app.rb` は消した。worktree は作っていない。
- 画面の写し: `<scratchpad>/a4a_shots/` (scratchpad なので、残すなら移す)。`retro_sprite_target_before.png` (直す前、枠の中に b の色)・`retro_sprite_target_fixed.png` (直した後)・`retro_fonts_and_key.png`・`modern_fonts_and_key.png`。
