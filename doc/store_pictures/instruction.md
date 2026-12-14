# store_pictures の指示書

> 計画: plan.md (方針は 2026-12-15 ユーザ決定。変えない)

## 作るもの

plan.md の「作るもの」全部。先に未確定事項 2 つを読んで決め、report に理由を書く:

1. 絵の大きさの上限: `draw_picture` (sig/fmrb_gfx.rbs) が縮められるかを読み、Modern のストアの Window に
   入らない絵をどうするか (縮める・中央を切る) を決める。上限 (画素とファイルの大きさ) は、今 apps/ にある
   絵 (10〜18 KB) と画面写真 (426x240・640x360) が通る値にする。`validate` に入れる
2. P4 の描画側の画像枠と、4 枚の行き来: 開いている絵 1 枚だけを持ち、切り替えで前のを捨てるなど、
   枠を使い切らない形にする

## 作業場所

- fmruby-core: 本体の checkout (develop)。ほかに誰もビルドしない
- **family-mruby-apps はユーザの checkout (~/fmrb/family-mruby-apps) を触らない** (作業中の変更がある)。
  `git -C ~/fmrb/family-mruby-apps worktree add /home/kishima/fmrb/wt/store-pictures-apps -b store-pictures origin/main`
  で作り、そこで直してコミットする。終わったら worktree は残してよい (親が main へ入れる)

## 止まる条件

- 3.5.3 のストアが新しい一覧で壊れると分かったとき
- 既存のアプリの .app.toml が `validate` で落ちるようになるとき
- 内蔵 RAM が増えるとき、見立てと違う事実が出たとき

## 確認 (時間も資源)

- fmruby-core: `rake regress` を 1 回
- family-mruby-apps (worktree): `rake` (registry の生成と検査)
- ストア: Modern の sim か native のどちらか 1 つで、一覧・スペース・左右・Esc・言語 (ja/en) を見る。
  一覧は worktree の registry を手元で配る形で (ストアの配信元の決まりは spec.md と report/ を読む)。
  Retro の sim で絵のボタンが無いことを 1 回。3.5.3 のストアで新しい一覧を読めるかは、
  3.5.3 のタグの appstore.app.rb の読み方をコードで確かめれば足りる (動かさなくてよい)

## report

report/p1.md: 未確定 2 つの決め方、一覧の形の変更、確認の結果、見立てと違った点、残件。
