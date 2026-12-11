# W2 の指示: render と最初の枠、テンキーの Enter、記号のキーの決まり

> 対象: サブ (Opus) | 作業場所: fmruby-core の本体 checkout、ブランチ y8/patchify。ストアの写しは worktree
> /home/kishima/fmrb/wt/apps-l1 (family-mruby-apps、feature/bundled-apps) | 2026-12-11

W1 (report/w1.md) の後のユーザの決定 (plan.md の「決めたこと」2026-12-11) を入れる。
**既存のアプリがそのまま動かなくなる土台の変更は入れない** (見え方が変わる場合も含む。当たったら止まって、本数と名前を添えて返す)。

## やること

1. **案 3 (最初の枠)**: 土台 (picoruby-fmrb-app の FmrbApp) が、Window を持つアプリの初めの描画の前に枠を 1 回描く。
   frameless・全画面・背景のアプリには描かない (今そうしているかを確かめて合わせる)。clear_user_area が枠を描く今の動きは変えない。
   アプリが自分で draw_window_frame を呼んでも、二重に描かれるだけで見え方が変わらないこと。
2. **案 2 (render)**: 枠 + present を 1 行にまとめる `render` (名前は既存の API・FmrbUI の flush と紛れないかを見て決め、
   report に理由を書く) を FmrbApp に足す。sig/ に rbs と doc (1 行目 111 バイトまで、`rake clean`)。fmrb-app-new の skill
   (/home/kishima/fmrb/family-mruby/.claude/skills/fmrb-app-new/SKILL.md) の雛形をこの形に。
3. **毎周期枠を描き直しているアプリ** (W1 の表: encoder8・midi_bench・midi_time・imu など) から、要らなくなった
   draw_window_frame の呼び出しを外す (見え方が同じこと。区画の外に描くアプリは残す)。ストアの写しは `rake from_core`。
4. **KEY_KP_ENTER** (HID 0x58) を定数 (FmrbConst と sig/fmrb_const.rbs) に足し、blockgame・smf_player・i2c_kbd で Enter と
   両方効かせる。ほかに Enter を scancode で見るアプリ (grep) にも同じく足すか、表にして report に書く (足すのは動きが
   増えるだけなので入れてよい)。
5. **キーの決まりの記号の例外** を sig (fmrb_app.rbs の on_event の注) と skill に書く: 配列で場所の変わる記号のキー
   ([ ] @ など) を刻印で選ばせる操作は character。

## 確かめ

- `rake regress` (描画の記録が変わるなら、意図した変化だけか見て、基準の更新は別コミットに)。
- sim の Retro と Modern で: 枠を自分で描かないアプリ (W1 の表の「clear_user_area を使わない 15 本」から数本) が、
  前と同じ見え方 (撮って fmrb_pngdiff で比べる)。render で書いた見本 (pub_demo を render に書き換えてよい) の前後。
  KP_ENTER (sim の注入でテンキーの Enter が送れるか確かめる。送れなければ report に)。
- 最後に `rake regress:screens` と `rake regress:run` を 1 回 (VM プールの基準の更新は親)。

## 止まる条件・範囲

- 既存のアプリの見え方や動きが変わる。内蔵 RAM が増える。VM プールが増える (増えるなら量と理由を書いて止まる)。
- 触ってよい: lib/gems/picoruby-fmrb-app、sig/、flash/app (上で名指ししたアプリ)、doc/app_writing_feel、skill の SKILL.md、
  family-mruby-apps の worktree。Spinel の基底は触らない。ユーザの checkout /home/kishima/fmrb/family-mruby-apps は触らない。
- コミット: 英文、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。push しない。report は report/w2.md (常体)。
  終わったら build-linux を既定で作り直し、sim を止める。用語: callback は「コールバック」。
