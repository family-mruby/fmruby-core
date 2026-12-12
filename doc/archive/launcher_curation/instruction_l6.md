# L6 の指示: StackChan 系・body_sound・walk_scroller を fmruby-core から外し、ストアへ移す (目安 60 分)

> 対象: サブ (Opus) | 作業場所: fmruby-core の本体 checkout (y8/patchify)。ストアは worktree /home/kishima/fmrb/wt/apps-l1
> (family-mruby-apps、feature/bundled-apps) | 2026-12-11

ユーザの決定 (plan.md の L6): stackchan・stackchan_remote・body_sound・walk_scroller を、初めから入れず、fmruby-core の管理から外し、
完全にストアへ移す。ストアでは **StackChan・StackChan Remote は `stage = "dev"`**、**body_sound・walk_scroller は一般**。
ファイルを fmruby-core から消すのはユーザの指示による (CLAUDE.md の「勝手に削除しない」の例外)。

## やること

1. ストアへ: 4 本 (flash/app/demo の stackchan.app.rb/.toml、stackchan_remote.*、body_sound.app.rb/.app.toml/body_sound.toml、
   walk_scroller.* とその dir) を family-mruby-apps の apps/ へ (`rake from_core` か手で)。.app.toml に `app_source` と、StackChan の 2 本に
   `stage = "dev"`。`rake registry`・`rake` (validate) が通ること。依存 (互いを呼ぶ・共有のファイル) があれば一緒に。
2. fmruby-core から外す: 4 本のファイル、storage の除外の一覧 (storage_exclude_common など) の名前、ランチャーや文書の名指し。
3. **回帰の道具と試験がこれらを使っている** (tools/regress/scenes/walk_scroller.rb・r6_small_apps.rb、tools/regress/live.rb・
   counterparts/steps.rb・test/regress/live/20_streams.rb、sim_run.rb、tools/imu/step_send.rb、test/native/wl/wl_check.rb、
   test/fmrb_text/run.rb、rakelib/wasm.rake・regress.rake)。それぞれ、
   - 試験が見たいもの (歩数の流れ・枠なしの窓・大きさを変えられる窓など) が、本体に残る別のアプリや試験のアプリ (flash/app/test) で
     見られるなら付け替える。
   - 付け替えられないものは、小さな試験のアプリを flash/app/test に作るか、場面を外す。**外すと確かめられなくなるもの (場面の数と中身)
     は report に表で**。live の歩数 (body_sound か walk_scroller が受け手) が見られなくなるなら止まって返す。
4. sig・doc (doc/reference ほか) の名指しを grep して直す (アーカイブは触らない)。

## 確かめ (これだけ)

- `rake regress` (場面を外した・付け替えた分の基準の更新は別コミット)。`rake regress:live` を 1 回 (付け替えた歩数の通し)。
  sim の画面は見ない。ストアの worktree で `rake`。

## 範囲

- 実機・build/ は触らない。ユーザの checkout /home/kishima/fmrb/family-mruby-apps と公開の main は触らない。push しない。
- コミットは英文、件名 `<種類>(<場所>): <要約>` (消すのは `feat(apps): remove ...`)、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。
  report は report/l6.md (常体、短く)。終わったら sim を止める。
