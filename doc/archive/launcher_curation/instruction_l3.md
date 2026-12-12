# L3 の指示: wasm の hello 4 本をどこからも消す

> 対象: サブ (Opus) | 作業場所: fmruby-core の本体 checkout、ブランチ y8/patchify | 2026-12-10

## 目的

言語の見本は wasm のツアー (c・rust・tinygo・zig の tour) で足りる (2026-12-10 ユーザ)。hello 4 本
(flash/app/c/hello・rust/hello・tinygo/hello・zig/hello と、その .app.toml・アイコンなど) を、像・ブラウザ版・sim の
すべてから消す (flash/ から git rm)。

## やること

1. 名指しの洗い出し: fmruby-core (tools/regress の sim_run・install・live・fixtures・size、test/、doc/regression/usage.md、
   ほかの doc、sig、/usr/share/doc)、リポジトリ直下 (/home/kishima/fmrb/family-mruby の tools/・doc/。作業ブランチ
   launcher/curation が checkout されている)、family-mruby-sdk (/home/kishima/fmrb/ の下にあれば。getting_started などが
   パスで起こす)、サイト (tmp/family-mruby.github.io、default_apps など) を grep で一覧にする。
2. 回帰の道具の付け替え: hello を的にしている場面は、同じ確かめができる別のアプリ (同じ言語のツアー) に付け替える。
   付け替えで確かめる中身が変わるなら (例: install の大きさ、wasm の起動の速さ) report に書く。
   描画の記録・基準 (baseline) が変わるなら、変化を report に書いて別コミット (更新は `:update` を使い、親が検収する)。
3. 消す: flash/ から git rm。hello を作るビルドの手順 (wasm の SDK の例を flash に置く rake など) があれば、それも外す。
4. 文書: fmruby-core の中は直す (過去の report は経緯なので直さない)。直下のリポジトリは作業ブランチ launcher/curation に
   コミットしてよい。SDK とサイトは公開のリポジトリなので、直す所の一覧と差分の案を report に書くだけにする (直さない)。

## 確かめ

`rake regress`、`rake regress:run` (sim_run の場面が変わるので)、install の道具を流しているなら同じものを 1 回。
エディタを 1 回起動して 1 打鍵まで。

## 止まる条件・範囲

- hello でしか確かめられないもの (ツアーでは代わりにならない試験) が見つかったら、それは消さずに止まって返す。
- コミットは英文、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。push しない。自分のファイルだけ add。
- report は doc/launcher_curation/report/l3.md (常体)。
