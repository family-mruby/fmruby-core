# X1 の指示書: id の一周、.deb のパス、tour の重なり、歩き始めの 0 px

> 計画: plan.md の 1〜4

## やること (この順で)

1. **id の一周**: editor_overflow report/e1.md 5 章の表の場所 (display_local_sprite.cpp・display_local_task.cpp・
   m5gfx_task.cpp) と、graphics-audio に同じ書き方があればそれも。E1 の take_free_handle と同じく、次の番号が生きていれば
   飛ばす形にする (探す範囲は今ある表を使い、新しい表は足さない)。内蔵 RAM を増やさない (`rake regress:size` を 1 回)。
   確かめは、数え上げの始めを一時に 65,530 にしたビルドで、一周をまたいでスプライト・キャンバスの作り消しを繰り返す
   (ネイティブ版で十分。一時の変更はコミットしない)
2. **.deb のパス**: ブラウザ版で入れた直し (`-ffile-prefix-map`、mrbc を相対パスで呼ぶ。fmruby-core e740e579) を、ネイティブ版の
   ビルド (rakelib/native.rake、native/apps の mrbc など) にも入れる。`rake native:deb` (か同等) で作り、中の実行ファイルと
   データに `strings` でホームのパスが 0 であること。graphics-audio が要るなら同じく
3. **tour の重なり**: Lua tour と mruby tour の .app.toml の Window の位置をずらす (大きさはそのまま、Retro 320x240 に収まる
   こと)。ほかの言語の tour (あれば) も同じ位置か見る。regress:screens の apps の場面 (test/regress/screens/30_apps.rb、L1 で
   順を変えた) が通ること (`rake regress:screens SCENE=apps`)
4. **歩き始めの 0 px** (family-mruby-apps の作業木、パスは親の prompt を見る): rd_engine で、方向キーを押したコマに
   動きが始まらず、次のコマから動く理由を読み、押したコマから動くようにする。止まる・ぶつかる・NPC に塞がれる時の動き
   (R1 の CARRY_MS) は変えない。ネイティブ版で scroll_lab の記録 (`shown:`) か画面で、最初のコマが 0 px でないことを確かめる。
   rd_engine の版を上げ、registry を作り直す (R1・R2 と同じ手順)

## 触ってよい範囲

- fmruby-core develop・fmruby-graphics-audio develop (本体の checkout、`git status` でユーザの変更を避ける、`rake clean_all` しない)
- family-mruby-apps の作業木 (dev/rpg-editor)。family-mruby-apps の本体の checkout は触らない
- 実機は使わない。push しない

## 止まる条件

- 直すと見た目や動き (tour の位置以外) が変わるとき、歩きの速さ・止まり方が変わるとき
- 内蔵 RAM が増えるとき
- 3 時間を超えるとき

## 決まり

- 報告は日本語の常体で doc/followups_2026_12/report/x1.md。plan.md には触らない
- コミット: `fix(display_local): ...`・`build(native): ...`・`fix(apps): ...` など英語。apps も同じ規約。トレーラは
  `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>` と
  `Claude-Session: https://claude.ai/code/session_01Ay4JVQtvCrK2E7qBG9KRWK`
- 文書・コミットに PC 固有の情報 (手元のパス・ホスト名・IP) を書かない。起こしたプロセスは自分の PID だけで止める (`pgrep -x 名前 -a`)
- 確認は変更が効く道具だけ (`rake regress` と上に書いたもの)。全部は X2 の後に親が決める
