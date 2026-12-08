# Y4a の指示: 実機を使わない測定と、ユーザの判断の材料

> 状態: 完了 | 更新: 2026-12-08 | report/y4a.md。 develop と feature/picoruby-sync を同じ条件で測り、判断の材料を表にする。regress:full を 1 回。実機は Y4b

計画は plan.md (Y4・Y5 の節)、直前の段は report/y2a.md〜y3.md。**この段は測って表にするまで**。
直しは、測るのに要る道具の直しと、明らかな不具合 (利用者から見た動きを変えないもの) だけ。判断の要るものは表にして返す。

## 比べ方

- 比べる相手は develop (`9c536917` 以降の develop の先頭)。「比較は同一コミットのビルド同士で」の決まりに従い、
  develop の数字は基準のファイルを信じず、この段で測り直す。
- sim を使う測定 (regress:run ほか) は docker が本体の checkout を mount するので worktree ではできない。
  本体の checkout で develop に切り替えて測り、feature/picoruby-sync に戻す
  (`git switch` の後に submodule と vendor の pin を合わせる。`rake setup` と各 `*:setup` の流れは Y3 の report の
  注意を読む)。切り替えのたびに build-linux を作り直す。最後に必ず feature/picoruby-sync に戻し、ビルドを戻す。

## 測るもの

1. **アプリごとの VM プール** (`rake regress:run`、Retro と Modern): develop と branch の表。
   Y2a で eval_free の mem_used が約 94 KB 大きく見えた件 (64 ビットの sim) の内訳を出す。新しい mruby の
   mrb_state・新しく入った gem (picoruby-random・mruby-random ほか)・Prism 2 の構文解析のどれの分か。
2. **ファームの大きさ** (`regress:size ALL=1` 相当で全機種): develop と branch の表 (DIRAM・IRAM・flash・区画の空き)。
   flash の約 +200 KB の部品ごとの内訳 (libmruby の中で何が増えたか: Prism 2・新しい gem・mruby 本体)。
   ATOMS3R・STICKS3 の区画の空き (y2c で 3%) が develop でいくつだったか。
3. **時間の区切りの自給** (ネイティブ版・ブラウザ版): 数える単位が「命令」から「確かめる場所」に変わった
   (y2a)。Task が切り替わる間隔 (実時間) を develop と branch で測る (task_turns などの場面、doc/regression/usage.md)。
   間隔の値 (65536) を変える必要があるかの材料にする。
4. **Task の中の Fiber**: doc/reference/mruby_task_fiber.md の 3 つの再現を、新しい mruby (f601369b9) で
   ホストのビルドで流す (mruby-task と mruby-fiber を入れた mruby。mruby-checkpoint の build を使ってよい)。
   3 つとも直っているか。
5. **判断の材料** (それぞれ短い表):
   - `MRB_USE_REDUCTION`: 入れると何が変わるか (Task の切り替えの基準)。y2b の注意 (reduction_expire の数え上げ)。
     入れた場合の sim での切り替えの間隔を 1 回測れれば測る (入れたままにはしない)。
   - メソッドキャッシュ (上流のマイコン向けの既定、64 件): 入れた場合の VM ごとの増え (mrb_state) と、速さ
     (「VM の速さは命令数で比べる」の決まり: ホストで同じ台本の命令数か時間を数回)。入れたままにはしない。
   - 引数なしの `rand`: Family mruby の本体とアプリ (fmruby-core の flash/、family-mruby-apps の apps/) で、
     引数なしの `rand` を使っている所の一覧と、整数 (picoruby-rng) と小数 (mruby-random) のどちらを前提にしているか。
   - JSON: 日本語を含む約 10 KB の JSON の `JSON.parse` の時間を、sim で develop と branch で測る。
6. **regress:full を 1 回** (branch で)。落ちたものは原因を書く。基準 (size・run・screens) は**更新しない**。

## 触ってよい範囲

- fmruby-core: 本体の checkout のブランチの切り替え (最後は feature/picoruby-sync に戻す)、feature/picoruby-sync への
  コミット (道具の直し・明らかな不具合の直し・report)。develop にはコミットしない。
- 測るための一時的な試験アプリ・台本は scratchpad か tmp/ に置き、コミットしない (残す価値があれば report に書く)。
- 実機・fmruby-graphics-audio・上流の写しは触らない。sdkconfig は編集禁止。

## 書くもの

- `doc/picoruby_sync/report/y4a.md`: 測った表 (1〜5)、regress:full の結果、ユーザに決めてもらうことの一覧
  (それぞれ背景・選択肢・推奨と理由)。
- コミットは feature/picoruby-sync に。規約は fmruby-core/CLAUDE.md。push はしない。

## 止まる条件

- develop と branch の切り替えで、本体の checkout が壊れて戻せないとき (手でいじらずに状況を書いて返す)。
- 利用者から見た動きを変える直しが要ると分かったとき。
- sdkconfig・graphics-audio・実機・sudo が要るとき。
