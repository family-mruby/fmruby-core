# R1 の指示書: RPG (rd_engine) で歩くときのつまずきを測る

> 計画: plan.md。前の段: report/f1.md

## 背景

F1 (表示の側が present で合成、ブラウザ版の待ち) の後も、ユーザは P4-Nano とブラウザ版の両方で「星灯りの井戸 (star_well) の
村を歩いている途中のつまずき」を感じた (2026-12-17)。出方 (1 マスごとか、不規則か) はユーザにも分からない。scroll_lab では
still・skip はほぼ 0 になっているので、残りは **RPG の側 (rd_engine の歩き方・描き方) か、scroll_lab が再現していない条件**
にある見込み。

rd_engine (~/fmrb/wt/rpg-editor/apps/rd_engine、ブランチ dev/rpg-editor) の歩き方の要点:
- engine/walk.rb: 1 マス 16px を STEP_MS=272 で滑らせ、位置は時刻から補間する (フレームの時刻の揺れがそのまま位置の揺れになる)。
  押し続けると前のマスの終わりの時刻から次のマスを始める
- rd_engine.rb の on_update: 歩いている間は向きを読まない (`@world.walking? ? nil : held_dir`)。待ちは FRAME_MS からその
  フレームの仕事の時間を引いたもの (ms の整数)
- engine/view.rb: TileRing と set_viewport で、入ってくる列・行だけを描く

## やること

1. **長押しを注入できるようにする**: sim (と、できればネイティブ版) で、矢印キーを押したまま N 秒、を注入できるようにする
   (今の `key` は押して離すだけ。tools/fmrb_input.rb ほかに key_down・key_up を足す。HID のイベントの型は既にあるはず。
   無ければ止まって返す)
2. **star_well を sim (Modern) で動かす**: rd_engine と star_well を sim の /app/usr に置いて起動する (置き方は sim の
   flash の木か sim_app の手順。置いたものは終わったら消す)。村で、右に 5 秒・左に 5 秒などを押し続けて歩かせる
3. **測る** (村を歩いている間):
   - 画面に出た絵: tools/scroll_probe.rb で、出た絵ごとの動いた画素 (地図が動く方向)。理想は 1 マス 272ms の間に 16px が
     均等 (34ms ごとに 2px)
   - アプリの側: rd_engine に一時的な計装を入れ、フレームごとの時刻・仕事の時間・待ち・その時の位置 (px)・マスの境目か、を
     ログに出す (計装はコミットしない)
   - 両方を並べ、つまずき (0px・4px 以上・間隔の伸び) が**どこで・何の時に**出るかを特定する (マスの境目、人が動く時、
     列を描き足す時、GC、ほか)
4. **見立てと直しの案**: 原因の層 (rd_engine の歩き方・描き方 / core / 表示の側) を数で示す。rd_engine の中の直しで、
   見た目と遊び方 (歩く速さ・操作) を変えないものなら、apps の worktree で直して前後を測ってよい。歩く速さや 1 マスの時間を
   変える直しは案だけ書く (ユーザが決める)
5. ネイティブ版でも同じ歩きを流せるなら流す (display_local。P4 と同じ表示の側)

## 受け入れ条件

- 歩いている間の、出た絵ごとの px の並びと、アプリのフレームごとの記録 (sim Modern、2 回以上)
- つまずきの出る場所と原因の層を数で言えること
- 直した場合は前後の表。`rake regress` (core を触ったとき) と、apps の worktree の rd_engine の試験 (触ったとき) が通る

## 触ってよい範囲

- fmruby-core: tools/ の入力の注入 (長押し)、scroll_lab の文書。core の本体を直す必要が出たら止まって返す。develop、
  本体の checkout、`git status` でユーザの変更を避ける。`rake clean_all` しない
- ~/fmrb/wt/rpg-editor (dev/rpg-editor): rd_engine の計装 (コミットしない) と、上の条件に合う直し (`rd_engine: ...` で
  コミット)。~/fmrb/family-mruby-apps (ユーザの checkout) は触らない
- fmruby-graphics-audio・sdl2-display: 読むだけ。長押しの注入に sdl2-display の変更が要るなら止まって返す
- 実機は使わない。push しない

## 止まる条件

- 長押しの注入に、入力の経路 (sdl2-display・graphics-audio の中継・fmrb_hid_event.h) の変更が要るとき
- 原因が core か表示の側にあり、直すのに仕様や土台の変更が要るとき (案と数で返す)
- 歩く速さ・操作が変わる直ししか無いとき
- 2.5 時間を超えるとき (途中までを返す)

## 決まり

- 報告は日本語の常体で doc/scroll_lab/report/r1.md に置く。plan.md には触らない
- コミットのトレーラ: `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>` と
  `Claude-Session: https://claude.ai/code/session_01Ay4JVQtvCrK2E7qBG9KRWK`
- コードのコメントは英語。sim・ネイティブ版は MCP の fmrb ツールで。起こしたものは止める
- 起こしたプロセスは自分の PID だけで止める (`pgrep -x 名前 -a`。`pgrep -f`・`ps | grep` は使わない)
