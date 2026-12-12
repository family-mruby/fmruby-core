# L1b の指示: 本体からストアへ写す道具と、RoboExplorer の手引き

> 対象: サブ (Opus) | 作業場所: family-mruby-apps の worktree /home/kishima/fmrb/wt/apps-l1 (feature/bundled-apps) と、
> fmruby-core は読むだけ (道具の置き場が fmruby-core なら作業ブランチ y8/patchify) | 2026-12-10

## 目的

ストアへ移した 24 本 (report/l1.md) は、本体 (fmruby-core の flash/app、ブラウザ版と sim が使う) を**元**にする
(2026-12-10 ユーザ)。直すのは本体だけで、ストアの写しは道具で作り直せるようにする。

## やること

1. 道具: 本体の flash/app (と共有の素材) から、family-mruby-apps の apps/<id>/ を作り直す Ruby の道具。
   L1 で手で行った変換 (パスを /app/usr/<id>/ に、共有の素材の持ち込み、id とスクリプトの名前、アイコンの名前、
   requires、コメントの ASCII 化はどうするか) を、アプリごとの小さな設定 (表) と共通の変換で表す。
   店の絵・CREDITS・README などストアにしか無いものは消さずに残す。置き場は family-mruby-apps の tools/ が
   自然ならそこ、本体を読むので fmruby-core のパスは引数か環境変数で渡す。
   **道具で作り直した結果が、L1 で手で作った今の apps/<id>/ と同じになること** (違いが出たら、どちらが正しいか
   report に書き、道具か手の写しを直す)。rake の validate・selftest・check_registry が通ること。
2. コメントの日本語: 本体のアプリのコメントが日本語のとき (麻雀・othello・robo_pilot など)、公開のストアは ASCII
   だけにする決まり。道具での扱い (本体のコメントを英語に直しておく、など) を決め、本体を直す必要があるなら
   その一覧を report に書く (本体を直すのは fmruby-core の作業ブランチ y8/patchify。コメントだけの変更に限る)。
3. RoboExplorer の手引き: README.ja.md をアプリと一緒に端末へ配り (app_files)、端末で開ける形にする
   (PicoRabbit+ が md を開く関連付けがある)。手引きの場所をアプリの画面かコメントの先頭で案内する。
4. 使い方を family-mruby-apps の README (英語) と fmruby-core の doc/launcher_curation/report/l1b.md に書く。
   リリースのときに流す手順として fmruby-core の family-mruby/doc/release.md に足す 1〜2 行の案を report に書く (直さない)。

## 範囲・止まる条件

- 触ってよい: 上の worktree、fmruby-core の doc/launcher_curation/report/l1b.md、(要れば) flash/app の
  対象 24 本のコメントだけ。push しない。family-mruby-apps のユーザの checkout (/home/kishima/fmrb/family-mruby-apps) は
  触らない・切り替えない。公開のリポジトリなので非 ASCII のコメントと個人の値 (IP・ホスト名・人の名前) を入れない。
- 本体のアプリの動きを変える必要が出たら止まる。sim・実機は使わない (ランチャーの別のサブが使う)。
- コミット: 英文、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。
