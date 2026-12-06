# A3 指示: 絵 (Sprite の画素の箱・Dot・QuaternarySprite)、Retro のメモリの決定の反映

計画は plan.md、経過は report/a1.md・report/a2.md。ブランチ `area512-compat` (family-mruby-apps) の上に積む。

## 作るもの

1. **Retro のメモリの決定の反映** (2026-12-06 ユーザ決定、plan.md の方針):
   - AREA512 のアプリ (AREA512 ランチャーを含む全エントリ) の `.app.toml` に `large_memory = 1`。
     意味と制約は fmruby-core/doc/reference/app_memory.md。
   - AREA512 互換層を削る。report/a2.md 6 章の (c) の案 (Sprite の命令を配列で持たない、など) を中心に、
     削った量を段ごとの表 (A2 と同じ測り方、sim とブラウザ版の 32 ビット) で示す。動きは変えない。
2. **Sprite の画素の箱**: 今は命令を溜めて描き直す近似 (線・円・枠を切らない、透ける色が命令ごと)。
   AREA512 と同じく画素を持つ箱にして、`push` の透ける色・はみ出しの切り取りを元と同じにする。
   Family mruby の描画の部品 (fmruby-core/sig/fmrb_gfx.rbs・fmrb_sprite.rbs・fmrb_picture.rbs) で
   画素の箱が作れるならそれを使い、Ruby の配列で画素を持たない (メモリのため)。
   1. を悪くするならやり方を report で比べる。
3. **Dot** (`.a5d` の読み・書き・`Dot.edit`・`push`・`overlap?` ほか sig の全部) と **QuaternarySprite**
   (4 色の箱と色の組、CRT の効果)。元は C (`components/area512/mrbgems/picoruby-area512-dot`・
   `-quaternary-sprite`、`components/area512_hal/gfx/area512_quaternary_crt.*`)。
4. AREA512 の **Paint** (`storage/home/tool/paint`) を元のソースのまま `apps/area512_paint/` で動かす。
   ほかに Dot・QuaternarySprite を使う AREA512 のアプリがあれば、それも。
5. デモ `area512_tour` に、Sprite の画素の箱・Dot・QuaternarySprite の場面を足す (AREA512 の API だけで)。
   `.a5d` の絵が要るなら、tour の中で作って描くか、AREA512 の元にある物を使う (出どころを README に)。
6. 小物: AREA512 ランチャーの一覧を、窓が前に来たときにも読み直す (store で入れた直後に出るように)。

## 確かめること

- sim (Retro と Modern) で、Paint で描いて保存し、開き直して同じ絵が出る。tour の新しい場面を全部撮る。
- Bomb・Solitair・Gallery・tour が A2 と同じく動く。
- VM プールの表 (素のアプリ・Bomb・Solitair・Gallery・tour・Paint) を、A2 と並べる。
- family-mruby-apps の `rake` が通る。

## 範囲・止まる条件・report

instruction_a2.md と同じ (fmruby-core の本体と AREA512 のアプリのソースは変えない、push しない、
利用者から見た動きの選択・見立てと違う事実・ユーザの作業が要る所で止まる)。
report は report/a3.md。画面の写しは scratchpad の a3_shots/。終わったら sim_down し、build-linux を
既定 (Retro) に戻す。
