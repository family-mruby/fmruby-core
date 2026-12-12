# B0 の指示: mruby と Spinel の基底を比べる表 (調べだけ、目安 45 分)

> 対象: サブ (Opus) | 作業場所: fmruby-core (コードは変えない) | 2026-12-12

plan.md (この dir) の B0。比べる 2 つ:

- mruby: lib/gems/picoruby-fmrb-app/mrblib/ (FmrbApp・FmrbGfx・FmrbColors・GfxBlock・FmrbHitMask・FmrbFile ほか)
- Spinel: main/ruby/spinel/fmrb_app_base_spinel.rb (と、Spinel のアプリが gem から取り込む物: tools/spinel/gen_app_combined.rb)

## すること

1. クラスごとに、公開メソッドを並べ、それぞれを 4 つに分ける: **同じ** (中身が同じか書き方だけ違う) / **C の呼び方だけ違う**
   (引数をそのまま C へ渡す包み) / **中身が違う** (片方だけ処理がある、挙動が違う疑い) / **片方だけにある**。
2. 「中身が違う」と「片方だけにある」は 1 行ずつ、何が違うかと、それが不具合 (足し忘れ) か意図 (実行系の違い) かの見立てを書く。
   sig (sig/*.rbs) の公開メソッドのうち、片方の基底に無い物も挙げる。
3. plan の方針 1〜4 のどれで減らせるかをクラスごとに付け、減る行数の見込みを出す。B4 (FmrbApp の共通化) に効く部分と、
   Spinel の型の制約で共通にしにくい部分 (具体的なメソッド名と理由)。
4. 方針 4 の検査 (sig と両方の基底を照らす) を先に入れる価値: 今の足し忘れの数と、sig の読み手 (tools/ti) で作れるか。

## 決まり

- コードを変えない。ビルド・sim・実機を使わない (読むだけ。要るなら小さな Ruby で grep・行数を数えてよい)。
- 結果は report/b0.md (常体、表が主。長くしすぎない)。plan.md は触らない (親が反映する)。
- コミットは report だけ、英文、件名 `docs(app_base_unify): ...`、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。push しない。
