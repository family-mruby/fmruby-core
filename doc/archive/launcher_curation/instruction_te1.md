# TE1 の指示: mruby のアプリの Task が例外で終わったときに、土台で知らせる

> 対象: サブ (Opus) | 作業場所: worktree /home/kishima/fmrb/wt/stack-s1、ブランチ app/task-error (y8/patchify から) | 2026-12-11

SH3 (report/sh3.md 6 章) で、mruby のアプリの Task (mruby-task) が例外 (NoMemoryError など StandardError 以外も) で終わると、
例外は Task の結果に入るだけで何も出ず、アプリは黙って応えなくなると分かった (シェルだけは b552d55c で Ruby の中で直した)。
ユーザの決定 (2026-12-11): **土台で知らせる** (report の推奨案)。

## やること

1. lib/upstream/patch/mruby/mruby-task.patch (上流の submodule は直接直さない) で、Task が例外で止まったときに弱いフック
   (weak symbol) を呼ぶ。引数は mrb・Task・例外。フックが無ければ今と同じ。
2. main/ (fmrb_app.c など、mruby のアプリの土台の C) でフックを実装する: アプリ名・Task の名前 (あれば)・例外のクラスとメッセージを
   FMRB_LOGE で出し、既存の set_last_error / notify_error_to_kernel (名前は実際のコードに合わせる) でカーネルに知らせる。
   NoMemoryError なら VM プールの Used / Total / Largest も出す。メモリが尽きている時に呼ばれるので、フックの中で mruby の
   オブジェクトを新しく作らない (例外のメッセージは既にある文字列から読む)。
3. 画面に出すか (カーネルのエラーの通知がデスクトップに何か出すか) は今の仕組みに従う。新しい画面の部品は作らない。
4. シェルの b552d55c の rescue はそのまま残す (二重に出るなら、どちらかを抑えて report に書く)。
5. Spinel のアプリは対象外 (Task の作りが違う)。触らない。

## 確かめ

- `rake regress` (ホストの試験に、Task が例外で終わる場面を足せるなら足す)。
- sim は使えない (本体の checkout は別のサブが使う。worktree では sim を動かせない)。親が取り込んだ後に sim で確かめる。
  そのために、Task の中で raise するだけの小さい試験のアプリを flash/app/test/ に置く (NoMemoryError を起こす版と、RuntimeError の版)。
- `rake build:esp32` が S3 (NARYAv3) と P4 (NARYAv4) の両方で通ること。内蔵 RAM が増えないこと (`rake regress:size ONLY=narya_v3,naryav4`)。

## 範囲と止まる条件

- 触ってよい: lib/upstream/patch/mruby/mruby-task.patch、main/ の mruby のアプリの土台の C、flash/app/test/ の試験のアプリ、doc。
  実機・sim・本体の checkout は使わない。
- 止まる: アプリから見た動きが変わる (例: 例外で止まった Task を勝手に再起動する、アプリを終わらせる) 必要が出た。内蔵 RAM が増える。
- コミット: 英文、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。push しない。report は report/te1.md (常体)。
  終わったら worktree の build/ を消す。用語: callback は「コールバック」。
