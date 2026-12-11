# W1 の指示: 書き味の改善の最初の段 (調べと、既存のアプリを壊さない足し算)

> 対象: サブ (Opus) | 作業場所: fmruby-core の本体 checkout、ブランチ y8/patchify (push 済み)。ストアの写しは
> worktree /home/kishima/fmrb/wt/apps-l1 (family-mruby-apps、ブランチ feature/bundled-apps) | 2026-12-11

plan.md (この dir) の方針 1〜4 の最初の段。ユーザの決定 (2026-12-11): 書き味の改善から始める。
**既存のアプリがそのまま動かなくなる土台の変更は、入れる前にユーザに確認する** (plan.md 方針 5)。この段では入れない。

## やること

### A. 描画の後始末 (調べと案だけ。実装しない)
- `draw_window_frame` と `@gfx.present` を手で書いているアプリ 27 本で、呼ぶ順・回数・条件を調べる (表にする)。
- 土台に寄せる形の案を 2〜3 個作る (例: 自動で済ませる、`render` などの 1 行にまとめる、今のまま書けるが書かなくても
  よくする)。案ごとに、今のアプリがそのまま動くか、描画の順・present の回数・VM プール・速さがどう変わるかを書く。
  動かなくなるアプリがある案は、その本数と名前を添える。**入れるかはユーザが選ぶ** (親が聞く)。

### B. 足し算だけで済むもの (入れてよい)
1. キーの問い合わせをそろえる: 今ある `ev_ctrl?`・`ev_shift?` に、`ev_alt?` (と要れば `ev_gui?`) を足す。sig/ の rbs と
   doc (1 行目 111 バイトまで、sig を直したら `rake clean`) も。
2. キーの決まりを sig と fmrb-app-new の skill (/home/kishima/fmrb/family-mruby/.claude/skills/fmrb-app-new/SKILL.md、git の外) に書く:
   文字は `ev[:character]`、場所のキー (矢印・WASD・Enter・Esc) は `ev[:scancode]` と KEY_* 定数、`ev[:keycode]` は読まない
   (環境で値が変わる)。
3. FmrbUI の短い呼び方: よく手で書かれているもの (ボタン 1 つの描画と当たり判定、ラベルの中央寄せ、文字幅) を、既存の
   FmrbUI の API で書けるか調べる。書けないものだけを **足す** (既存の API は変えない)。文字幅は 6 ドット固定でなく、
   今のフォントから引く関数を使う (あれば)。
4. 見本 3 本 (flash/app の pub_demo・hello_store・dbg_sample) を FmrbUI で書き直す。見た目と動きは前と同じ
   (sim で前後を撮って比べる)。後始末 (A) はこの段では今のまま手で書く。

### C. keycode を読むアプリを直す (アプリ側の直し。土台は変えない)
- fmruby-core の 9 本: game/flappy・raycaster・rpg_demo/rpg_demo・blockgame、demo/i2c_kbd、debug/encoder8・ntsc_color_test、
  tool/smf_player・picorabbit。`ev[:keycode]` を `ev[:scancode]` (KEY_*) か `ev[:character]` に直す。実機と sim で同じ
  キーで同じ動きになること (sim で操作して確かめる。実機の操作は要らない)。
- ストアにも写しがある (i2c_kbd・raycaster・smf_player・rpg_demo)。family-mruby-apps の `rake from_core` (feature/bundled-apps の
  worktree で) で写し直し、そこにコミットする。ユーザの checkout /home/kishima/fmrb/family-mruby-apps は触らない。

## 確かめ

- `rake regress` (描画の記録が変わるなら、意図した変化だけか見て、基準の更新は別コミットにして report に書く)。
- sim (Retro と Modern) で: 見本 3 本の前後の画面、keycode を直したアプリの操作。最後に `rake regress:screens` と
  `rake regress:run` を 1 回 (VM プールの基準の更新は親)。

## 止まる条件・範囲

- 既存のアプリがそのまま動かなくなる変更が要る (A はもともと実装しない。B・C でも当たったら止まる)。内蔵 RAM が増える。
- 触ってよい: lib/gems/picoruby-fmrb-app (足し算だけ)、sig/、flash/app の上の 12 本、doc/app_writing_feel、skill の SKILL.md、
  family-mruby-apps の worktree。Spinel の基底は触らない (システムのアプリ用で、利用者は触らない)。
- コミット: 英文、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。push しない。report は report/w1.md (常体)。
  終わったら build-linux を既定で作り直し、sim を止める。用語: callback は「コールバック」。
