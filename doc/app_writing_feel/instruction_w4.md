# W4 の指示: 3 本を FmrbUI の部品の見た目に合わせる (目安 30 分)

> 対象: サブ (Opus) | 作業場所: fmruby-core の本体 checkout (y8/patchify)。ストアの写しは worktree /home/kishima/fmrb/wt/apps-l1 | 2026-12-11

ユーザの決定 (plan.md「W3 の後」): piano (操作盤)・ntsc_color_test (調整ボタン)・robo_explorer (ボタン 1 個) を、FmrbUI の
Button・Toggle で書き直し、部品の見た目 (枠線・中央寄せ・押している間の反転、Toggle は離した時に反応) にする。見た目が変わるのは
認められている。encoder8 はそのまま。土台 (picoruby-fmrb-app・FmrbUI) は変えない (足しが要るなら止まって返す)。

## 確かめ (これだけ)

- sim Retro で 3 本を起動し、各ボタンを 1 回ずつ押して前と同じ働きをする (画面を見る。pngdiff はしない)。
- `rake regress` (描画の記録が変わったら意図した変化だけか見て、基準は別コミット)。
- ストアに写しがある物は `rake from_core` (未公開なら版はそのまま)。

## 範囲

- 実機・build/ は触らない。コミットは英文、件名 `<種類>(<場所>): <要約>`、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。
  push しない。report は report/w4.md (常体、数行)。終わったら sim を止める。
