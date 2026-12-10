# L2b の指示: ストアの入口を 1 つに、削除で依存を聞く

> 対象: サブ (Opus) | 作業場所: fmruby-core の本体 checkout、ブランチ y8/patchify | 2026-12-10

L2 (report/l2.md) の続き。ユーザの決定 (2026-12-10):

1. **ストアの入口は「＋ストア」だけ**: ランチャーの一覧 (どのタブでも) から、組み込みの「アプリの店」(App Store) の項目を
   外す。ストアは一覧の最後の「＋ストア」から開く。デスクトップのアイコンやほかの入口 (メニュー・ショートカットなど) が
   あれば、それは変えない (一覧からだけ外す)。回帰の場面が組み込みの項目を名指ししていれば付け替える。
2. **削除で依存を聞く**: ランチャーから /app/usr/<id> を消すとき、ストア自身の削除が聞く「このアプリを使うほかのアプリが
   入っています」の確認 (registry の requires など、ストアの店のアプリの実装を読む) を、同じ条件・同じ文言で出す。
   同じ判定のコードを共有できるなら共有する (コピーしない)。
3. タブの分け方とキー (PageUp/PageDown・1〜6、modern はデモ) はこのまま。
4. VM プール: Modern のデスクトップの +7.2 KB は、別の段 (L5: Modern のデスクトップを Spinel にする) で扱う。
   この段で増える分は小さく保ち、regress:run の Retro が基準の中に収まること、Modern は L2 の後からの差を report に書く。

確かめ: `rake regress`、sim の Retro か Modern で、依存のあるアプリ (stackchan と stackchan_remote を /app/usr に置く) を消す
ときに確認が出ることと、組み込みの「アプリの店」が一覧に無いこと。置いたものは消す。sim_down で片付ける。
実機は触らない (ユーザが使っている)。

コミット: 英文 (`feat(launcher): ...`)、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。push しない。自分のファイルだけ add。
report は doc/launcher_curation/report/l2b.md (常体)。
