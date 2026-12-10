# L0 の指示: ランチャーに初めから入れるアプリの候補の表

> 対象: サブ (Opus) | 調べと文書だけ (ビルド・sim・実機は使わない) | 2026-12-10

## 目的

配布の像に入るアプリのうち、ストアへ移す候補を、ユーザが選べる表にする。**何も動かさない**。

## 調べること

1. 機種ごとに storage の像に入るアプリ: fmruby-core/flash/app/ の下と、config/storage_exclude_common.txt・
   storage_exclude_<機種>.txt で外れるもの (機種: naryav3 (Retro)、tab5・naryav4・corep4x (Modern)、
   sticks3・atoms3r (Headless))。ランチャーに出るものと出ないもの (test・usr など) を分ける。
2. アプリごとに: 種類 (デモ・ゲーム・道具・言語の見本 (basic/c/lua/python/rust/tinygo/zig)・設定など)、
   大きさ (アプリのディレクトリの合計。画像・音を含む。`du -b`)、どの機種に入るか、
   ほかから使われているか (ツアー・help・サンプル・回帰の道具 test/regress や tools/regress の場面、
   checkpoint の場面、ドキュメント・サイトが名指ししているか。grep で)、ストア (family-mruby-apps の
   main。/home/kishima/fmrb/family-mruby/family-mruby-apps にあれば読む、無ければ gh で) に既にあるか。
3. 判定の案: 残す / ストアへ / 迷う。理由を 1 行。初めての人に要るもの (Launcher・Editor・Shell・
   File Manager・設定・help の入口) と、回帰の道具が使うものは「残す」寄り。回帰の道具が使うが
   人には要らないものは、試験用 (tests_push で送る形、doc/flash_layout F1) に移せるかを書く。
4. 合計: 「ストアへ」の案を全部移したとき、機種ごとに storage が何 KB 減るか。storage の区画の大きさと
   今の使用量 (doc/flash_layout、`rake regress:size` の基準 test/regress/size_baseline.json) と並べる。

## 書くもの

- report/l0.md: 機種ごとの表 (アプリ・種類・大きさ・機種・使われている所・ストアにあるか・案・理由)、
  合計、迷うものの論点、移すときに要る作業 (ストアへの登録、回帰の道具の場面の付け替え、文書の名指しの直し)。
- 触ってよいのは doc/launcher_curation/report/l0.md だけ。コミットはしない (親がする)。
- ユーザのデータ・端末には触れない。family-mruby-apps の checkout にはユーザの作業ブランチがあるので
  checkout を切り替えない (読むだけ。必要なら `git show origin/main:<path>`)。
