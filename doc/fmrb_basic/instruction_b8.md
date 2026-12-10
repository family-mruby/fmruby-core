# B8 の指示: 大きい行番号の書き出しと、強制終了での音の止め

> 対象: サブ (Opus) | 作業場所: worktree /home/kishima/fmrb/wt/basic-b8 (ブランチ basic/b8、y8/patchify から) | 2026-12-10

B7 (reports/b7.md の 6 章) で残った 2 つ。ユーザの決定 (2026-12-10): 直せるなら直す。**Family BASIC の本来の互換性は失わない**。

1. **LIST / SAVE が 32767 を超える数を負の数で書く**: `GOSUB 64000` は動くが、SAVE は `GOSUB -1536` と書き出し、読み直すと
   壊れる。原因 (行番号の参照の字句の符号、数の字句の 16 ビットの解釈) を突き止めて直す。互換の確かめ: Family BASIC で
   行番号として書ける範囲・数の字句の扱い (16 ビットの整数で 32767 を超える数を書いたときの本来の動き、`PRINT 40000` などの
   値) を調べ、**数としての値の扱いは今と変えず**、行番号 (GOTO・GOSUB・THEN・RESTORE ほかの行の参照と、行そのもの) の
   書き出しと読み直しだけを正しくする。本来の Family BASIC で行番号の上限が 65535 より小さいなら、その上限に合わせるかを
   report に書いて止まる (仕様の変更になるため)。golden の試験を足す (SAVE → 読み直し → 同じ動き)。
2. **強制終了 (kill) で BASIC の音が止まらない**: B7 は fmrb_basic_run の終わりで止めるので、タスクを外から止めたときは
   通らない。アプリの終わり (kill を含む) で、そのアプリが鳴らしていた音を止める経路を作る。案: カーネル／アプリの片付けの
   所 (main/app の終わりの処理) で、BASIC のアプリなら止める列を送る。またはアプリの種類によらず、終わったアプリの音
   (APU の声) を止める。ほかのアプリ (NSF Player・MML・ゲーム) の終わり方・音の扱いを変えないこと。どちらが既にある
   仕組みに合うかを読み、ほかのアプリの動きが変わるなら止まる。

## 確かめ

- `rake basic:test`、`rake test`。足した試験。
- sim は本体の checkout で別のサブが使っているので使わない。sim での確かめの手順 (kill の後に probe で peak が無音の値
  (45) になること、SAVE と読み直し) を report に書けば親が流す。
- worktree の作り方: `git -C /home/kishima/fmrb/family-mruby/fmruby-core worktree add /home/kishima/fmrb/wt/basic-b8 -b basic/b8 y8/patchify`
  (submodule は本体から写して init。B7 の report の手順と同じ)。終わったら build/ と build-linux/ を消す。

## 止まる条件・範囲

- Family BASIC との互換 (数の値・行番号の範囲・LIST の見え方) が変わるのを避けられない。ほかのアプリの音の動きが変わる。
- 内蔵 RAM が増える。sdkconfig の変更が要る。
- 触ってよい: components/basic、main/app の終わりの処理 (要るときだけ)、doc/fmrb_basic (reports/b8.md・known_differences)。
- コミット: 英文 (`fix(basic): ...`)、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。push しない。
