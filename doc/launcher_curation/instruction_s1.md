# S1 の指示: mruby のデスクトップのスタックが深くなる経路を P4-Nano で見つけて浅くする

> 対象: サブ (Opus) | 作業場所: worktree /home/kishima/fmrb/wt/stack-s1 (ブランチ desktop/stack-s1、y8/patchify から) | 2026-12-11

L5d (report/l5d.md) の P4-Nano (NARYAv4) で、mruby のデスクトップのタスクのスタック (16 KB、内蔵 RAM、
components/fmrb_common/include/fmrb_task_config.h の FMRB_SYSTEM_APP_TASK_STACK_SIZE) の最小の空きが、読み直しを 15 回した後に
**1,268 B** まで下がった。9 月の実測の最大は 11.3 KB (ランチャーの格子の描画) だったので、3〜4 KB 深くなった経路がある。
ユーザの決定 (2026-12-11): **案 1 = 深い経路を見つけて浅くする** (内蔵 RAM は増やさない。スタックを大きくしない)。

## やること

1. 計測: デスクトップの処理の区切りごと (読み直しの各刻み・描画・ランチャーの開閉・ファイルマネージャー・設定・時計の更新) に
   スタックの high-water (uxTaskGetStackHighWaterMark) を一時の計測の行で出し、どこで最大になるかを突き止める。
   要るなら、その区切りの中を細かく分ける (C の側で、深い所で backtrace を一度だけ出すなども可)。計測の行はコミットしない。
2. 原因の見立て: C から Ruby を呼び返す入れ子 (ブロック付きの sort・each・C の gem からの yield、TOML/JSON の解析、
   文字列の整形 vsnprintf、ログ) の段数、大きい局所の配列を持つ C の関数 (-fstack-usage で数える) など。
3. 直す: 利用者から見た動きを変えずに浅くする (例: コールバックの入れ子を外す書き方、C の大きい局所を static かプールへ)。
   直したら同じ操作で最小の空きが 9 月の水準 (約 4.7 KB) かそれ以上に戻ることを示す。
4. Spinel のデスクトップは対象外 (24 KB)。Retro (S3) の mruby のデスクトップを使っていないなら、同じ経路が S3 に効くかは読みで書く。

## 端末と作業場所

- P4-Nano (USB ホスト PC の busid 3-2.3.4、電源は入っている)。焼く前に busid とチップ (esp32p4) を確かめる。
  ほかの端末は触らない。焼き方は CLI の `BUSID=3-2.3.4 rake flash:app_sync` (MCP の flash は端末を選べない。L5d の report)。
  画面の操作は tab5_* (board: "naryav4")、ログは serial_start / serial_log。音を出すアプリは起こさない。
- **worktree で組む**: 本体の checkout では別のサブ (L5e) が sim でデスクトップを調べていて、デスクトップの Ruby を一時に変えている
  ことがある。worktree は `git -C /home/kishima/fmrb/family-mruby/fmruby-core worktree add /home/kishima/fmrb/wt/stack-s1 -b desktop/stack-s1 y8/patchify`、
  submodule は本体から写す (doc/fmrb_basic/reports/b7.md の手順)。.env は本体のを写してよい (git に入れない)。
- 最後に、直したファームか、直せなかったなら y8/patchify の既定のファームで焼き直して端末を戻す。worktree の build/ は消す。

## 確かめ

- `rake regress` (worktree で)。デスクトップの Ruby を直したら、sim での確かめ (`rake regress:screens`) は親が取り込んだ後に流すので、
  report に書くだけでよい。

## 止まる条件・範囲

- 浅くするのに利用者から見た動きの変更が要る。内蔵 RAM が増える。sdkconfig の変更が要る。端末が上がらない・届かない状態が続く
  (シリアルの不調はまず board_power の cycle)。
- 触ってよい: main/ruby/kernel/system_desktop*・main/ruby/kernel の共通の部品、デスクトップが使う C の gem (lib/gems)、
  doc/launcher_curation (report/s1.md)。上流 (submodule) は直接直さない。
- コミット: 英文 (`fix(desktop): ...` か `perf(desktop): ...`)、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。push しない。
  report は doc/launcher_curation/report/s1.md (常体)。
