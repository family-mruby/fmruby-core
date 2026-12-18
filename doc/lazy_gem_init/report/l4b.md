# L4b の報告: regress:run の FlappyDemo が +2,720 B 増えた件

> 計画: [../plan.md](../plan.md) | 前の段: [l4.md](l4.md) | 2026-12-19

## 1. 結論

- 原因は 77bec244 (L4) の、読んだ組 (sprite・tilemap) を残す Object の隠れた ivar `__fmrb_lazy_mrblib__`。
  スクロールバー (c332f54b)・版の番号 (56b3ef87) は関係が無い
- Object の ivar の表は定数の表を兼ねる (整列した配列、満杯で 2 倍に伸ばす)。FlappyDemo の VM では、sprite の組を
  読む前の Object の表が 125 項目 (128 確保)、組が 3 つ足して**ちょうど 128 で満杯**だった。隠れた ivar の 1 項目で
  129 になり、表が 256 項目へ伸びた。1 項目は 20 B (MRB_NO_BOXING の mrb_value 16 B + シンボル 4 B) なので
  128 × 20 = 2,560 B。ネイティブ版で +2,568 B、sim の regress:run で +2,720 B と出た
- 避けられるので直した (26079b94)。記録を持たず、VM の今の状態から決める: `class X` の入り口
  (mrb_fmrb_lazy_define) は、組の最上位の proc が VM の呼び出しの列に居る (読み込み中) か、組の名前のどれかが
  定義済み (読み終わった) なら読まない。動きは変えていない
- FlappyDemo (ネイティブ版): 316,288 → **313,720 B** (隠れた ivar だけを外したビルドと同じ値)。
  sim の regress:run (retro・modern とも): 316,272 → **313,728 B**。基準 (a8c3a52f) は 313,552 で、残りの +176 B は幅 (512 B) の内。
  基準は更新していない

## 2. 切り分け (ネイティブ版、FlappyDemo、numbers.md の測り方)

測り方: ネイティブ版を利用者の場所を一時の空のディレクトリにして起こし、debug server の `spawn` で
/app/game/flappy.app.rb → 5 秒 → `gc` 2 回 → `ps` の `mem_used` → `kill`。各 2 回、2 回とも同じ値。
ビルドは lazy_mrblib.c だけを一時に変えて、ネイティブ版の libmruby (build/family-mruby-native) を消して作り直した。

| ビルド | FlappyDemo |
|---|---:|
| develop (0ae41e61、77bec244 を含む) | 316,288 |
| A: 入り口 mrb_fmrb_lazy_define を何もせずに戻す (一時) | 316,288 |
| B: A + 隠れた ivar を立てない (一時) | 313,720 |
| 直した後 (26079b94) | 313,720 |

- A で変わらないので、`class X` の入り口 (cfunc の proc・yield の枠) の費用ではない。B で −2,568 B。
  差は隠れた ivar を立てることだけ
- `__fmrb_lazy_mrblib__` は presym に入っていた (build の presym/table.h)。動的なシンボルは増えていない
- 一時の計装 (lazy_mrblib.c で組を読む前後に Object の iv の表の size・alloc を出す) で、表の伸びを確かめた:

| VM | 読む前 (ivar を立てる前) | 読んだ後 (ivar + 組の 3 つ) |
|---|---|---|
| system_desktop (ランチャーが sprite を読む) | size 145 / alloc 256 | 149 / 256 |
| FlappyDemo | size 125 / alloc 128 | 129 / **256** |

  ivar が無ければ FlappyDemo は 125 + 3 = 128 で満杯のまま止まり、表は伸びない (B の値)
- ほかのアプリが動かなかったのは、sprite・tilemap を読むアプリが FlappyDemo だけ (regress:run の組のうち)、かつ
  ランチャーの VM は表に余裕があったから

## 3. 直し方 (lib/gems/picoruby-fmrb-app)

- src/lazy_mrblib.c: `lazy_groups_loaded`・`lazy_group_load` (ivar の読み書き) を外した。`lazy_group_wanted(mrb, group)` を
  足し、入り口 (lazy_define_body) はこれが真のときだけ組を読む
  - 読み込み中: `mrb->c->ci` から `cibase` まで、組の最上位の proc (`fmrb_lazy_mrblib_<組>_proc`) を ci->proc に持つ枠が
    あれば読まない。組の mrblib 自身の `module FmrbSpriteLimits`・`class SpriteImage` はこれで止まる
    (組は const_missing か入り口の yield の中、つまり cibase より上で mrb_top_run が積んだ枠で走る)
  - 読み終わった: 組の 3 つの名前のどれかが Object にあれば読まない。前の「ビットが立っていれば読まない」と同じ
    (remove_const で X だけを消した後の `class X` は空の X を作る。前と同じ)
  - 前と違うのは、組の 3 つの名前を全部 remove_const した後の `class X` だけ (前は読まず、今は読む。
    const_missing が名前の無いときに読むのと揃う)
- const_missing の道は、ビットを立てずにそのまま読む。名前の表は switch から 2 × 3 の表にし、
  lazy_group_of と lazy_group_wanted が同じ表を引く
- mrbgem.rake: 組の生成ファイル (lazy_mrblib_<組>.c) に、static の proc を指す
  `const struct RProc *const fmrb_lazy_mrblib_<組>_top` を出す
- 動きの確かめ (ネイティブ版、直した後。/home に置いた一時のアプリ、リポジトリに入れていない):

| 確かめ | 結果 |
|---|---|
| 局所変数 a を置く → `class SpriteImage; def l4x` → `class TileMap; def l4y` → 局所変数 b | `SpriteImage.method_defined?(:width)` true、`:l4x` true、SpriteInstance・TileSheet が定義済み、TileMap の自前のメソッド 19 (18 + l4y)、a = 11・b = 22 のまま |
| その後 `remove_const(:SpriteImage)` → `class SpriteImage; end` | `method_defined?(:width)` false (読み直さない。前と同じ) |
| 別の VM で `SpriteInstance`・`TileRing` を参照 (const_missing の道) | SpriteImage に width あり、FmrbSpriteLimits あり、TileMap のメソッド 18。入れ子の読み込みは起きない |

## 4. 避けられない分かどうか

- 表が 2 倍に伸びるのは mruby の iv の表の作り (variable.c の iv_rehash) で、FlappyDemo の Object がちょうど 128 項目
  というのは偶然の位置。今回の 2,720 B は避けられた (記録が要らなかった) が、FlappyDemo はこの境目に居続ける:
  Object の直下に名前 (定数・隠れた ivar) が 1 つ増えるだけで、同じ +2.5 KB が出る。次にこの数が動いたら、まず
  Object の表の境目を疑う (2 章の計装で 1 回で分かる)
- メソッドの表と違い、iv の表は mrb_open の後に詰めていない (trim_method_tables はメソッドの表だけ)。
  詰めても、アプリが Object に 1 つ足した時点で 2 倍に戻るので、境目の問題は消えない。この段では触らない

## 5. 流した試験 (この順に)

| 道具 | 結果 | 時間 |
|---|---|---|
| ネイティブ版で FlappyDemo を測る (develop・A・B、各 2 回) | 2 章の表 | 1 回 30 秒ほど + 作り直し 1 分ほど |
| ネイティブ版の計装のビルドで Object の表の size・alloc | 2 章の表 | — |
| `rake clean` → `rake native:mruby native:core` (直した後)、FlappyDemo を 2 回 | 313,720 (2 回とも) | — |
| ネイティブ版の確かめのアプリ 2 つ | 3 章の表 | — |
| `rake regress` | host 48/48、描画 367/367 | 76 秒 |
| `rake regress:run` (直した後、1 回) | ok (retro・modern とも、落ちたもの無し) | 6.6 分 |

- 一時の変更 (A・B・計装) は戻してから直しを入れた。ESP32・ブラウザ版のビルドは作っていない
  (生成ファイルに 1 行足しただけで、どの構成も同じ mrbgem.rake で作る)

- regress:run の FlappyDemo の数 (retro・modern で同じ):

| | 基準 (a8c3a52f) | 直す前 (落ちた回) | 直した後 |
|---|---:|---:|---:|
| 使用量 (gc の後) | 313,552 | 316,272 (+2,720) | 313,728 (+176) |
| コンパイル直後のプール | 268,904 | — | 269,008 (+104) |

- 残りの +176 B (と、コンパイル直後の +104 B) は切り分けていない。幅の内で、この段の Object の表とは別
  (表の境目なら 2.5 KB 単位で出る)。a8c3a52f からの FmrbUI の変更 (c332f54b、メソッドと irep が少し増えた) などが候補

## 6. コミット

- 26079b94 perf(mruby): no hidden ivar in Object for the loaded sprite and tile map groups
- (この報告) docs(lazy_gem_init): ...
