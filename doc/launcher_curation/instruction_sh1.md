# SH1 の指示: シェルの Ctrl+C と、大きいファイルの cat を直す

> 対象: サブ (Opus) | 作業場所: fmruby-core の本体 checkout、ブランチ y8/patchify | 2026-12-11

S1b (report/s1b.md) で、S1 より前からあるシェル (main/ruby/default_app/shell.app.rb ほか) の不具合が 2 つ見つかった。
ユーザの決定 (2026-12-11): **両方直す**。

1. `run` で動かしているスクリプトの最中に Ctrl+C (Ctrl を押してから c) を押しても止まらない。どの経路で Ctrl+C を読むつもりの
   作りか (キーの受け方・shell_task と main_loop の順番・run の中の Task)、どこで取りこぼすかを突き止めて直す。
2. `cat /help/en.md` (452 KB) でシェルが応えなくなる (VM プール 1,470,584 / 1,572,864 B まで埋まる)。ファイルを一度に読んで
   文字列・行の配列を作っているなら、少しずつ読んで出す形にする。画面の行のバッファの上限 (スクロールの残り) も見る。
   Retro (プール 800 KB) でも落ちない大きさの扱いにする。

## 確かめ

- sim の Retro (既定) と Modern で: Ctrl+C で止まり、プロンプトに戻る。452 KB の cat が終わり、その後もシェルが応える。プールが戻る。
- 終わらないスクリプトの長い出力・60 文字の打鍵 (S1b の台本、/tmp/claude-1000/s/244388907479/scratchpad/s1b/) が前と同じ。
- `rake regress`。最後に `rake regress:screens` を 1 回。

## 止まる条件・範囲

- 利用者から見た動きが変わる直しが要る (例: cat が出す量に上限を付ける、Ctrl+C の割り当てを変える)。内蔵 RAM が増える。
- 触ってよい: main/ruby/default_app/shell.app.rb と、シェルが使うコマンドの Ruby (シェルのコマンドの置き場)、シェルが使う gem の Ruby。
  mruby のアプリの土台 (lib/gems/picoruby-fmrb-app) と C は触らない (要るなら止まって返す)。
- shell.app.rb の「_spin の間は VM ごと待つ」の注釈が S1 の後で古いので、合わせて直す (コールバックは main_loop の _spin_wait から呼ばれる)。
- コミット: 英文 (`fix(shell): ...`)、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。push しない。用語: callback は「コールバック」。
  report は doc/launcher_curation/report/sh1.md (常体)。終わったら build-linux を既定で作り直し、sim を止める。
