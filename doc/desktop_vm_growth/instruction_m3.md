# M3 の指示書: regress:run の基準に入った、関係のない増えの出どころ

> 計画: plan.md。前の段: report/m2.md

## 背景

M2 で `rake regress:run` の基準を更新したとき (bd3e85ef)、案 A と関係のない増えも基準に入った: Kamon・MML・Lua tour・
FlappyDemo・Transfer・Services・compile の数が +0.5〜1.4KB、Spinel Hello が +520 バイト。前の基準 (b5121f73) から 91 コミットの
間のどこかの変更による。ユーザの決まり: 整理で KB 単位のメモリを増やさない。出どころを追い、減らせるなら減らす
(2026-12-17 ユーザ)。

## やること

1. b5121f73 と今の develop の間で、どのコミットで増えたかを絞る。まず差分を読んで当たりを付ける (mruby のアプリに共通して
   効く所: 基底クラス・FmrbApp・Window・フォント・picoruby の gem・mrblib・VM の作り方)。要るなら、その前後のビルドで
   `rake regress:run ONLY=<アプリ>` などに絞って測る (全部の bisect はしない。時間も資源)
2. 増えが意図した機能の代価か、減らせるものかを判断する。減らせるなら、動きを変えずに減らす
3. 減らした場合、`rake regress:run` で前の値に戻ったことを示し、基準を更新 (別のコミット)。減らさない場合は、理由
   (何の機能の代価か) を報告に書く

## 触ってよい範囲

- fmruby-core (develop の本体の checkout、`git status` でユーザの変更を避ける、`rake clean_all` しない)。前後のビルドは
  worktree を作らずに済むなら `git stash` や一時の checkout で (終わったら develop の HEAD に戻す)。sim の build-linux/ は
  終わったら Retro に戻す
- 実機は使わない (P4-Nano は電源を落としてある)。push しない

## 止まる条件

- 減らすのにアプリから見た動きが変わるとき
- 2 時間を超えるとき (途中までを返す)

## 決まり

- 報告は日本語の常体で doc/desktop_vm_growth/report/m3.md。plan.md には触らない
- コミット: `perf(...)`・`test(regress): ...`。トレーラは `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>` と
  `Claude-Session: https://claude.ai/code/session_01Ay4JVQtvCrK2E7qBG9KRWK`
- 起こしたプロセスは自分の PID だけで止める (`pgrep -x 名前 -a`。`pgrep -f`・`ps | grep` は使わない)
