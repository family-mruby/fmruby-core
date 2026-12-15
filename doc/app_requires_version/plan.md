# 依存のアプリに版の下限を書けるようにする

> 状態: 完了 | 更新: 2026-12-15 | `app_requires_min = { id = "x.y.z" }`、TSV の Q 行、店は古い依存を先に更新 (report.md)

## 目的

RPG を作る道具の企画 (family-mruby-apps の apps/rpg_demo/doc/editor.md) は、エンジンを 1 つのアプリ
(`rd_engine`) として出し、各ゲームが `app_requires` で頼る形にする。今の `app_requires` は名前だけで、
店は「入っていなければ入れる」しかしない。そのため:

1. 新しいゲームが新しいエンジンの機能を使っても、端末に古いエンジンが入っていればそのまま。ゲームが動かない
2. (エンジンの更新が古いゲームを壊す件は、エンジンの約束で防ぐ。この計画の外)

1 を防ぐ。

## 方針

- **書き方**: `.app.toml` の `app_requires` は名前の配列のまま。下限は別の欄
  `app_requires_min = { rd_engine = "1.2.0" }` (書いた名前だけ。`app_requires` に無い名前は validate が落とす)。
  `app_requires = ["rd_engine>=1.2"]` の形にしないのは、3.5.3 までの店が名前ごと読んで
  「一覧に無い」と止まるため
- **一覧**: registry.json はアプリの欄に `requires_min` (名前 → 版)。registry.tsv は新しい先頭の字の行
  (例 `Q <TAB> id <TAB> min_version`、直前のアプリの分)。知らない字の行は 3.5.3 の店が読み飛ばす
- **店**: 導入の計画 (`install_plan`) で、入っている依存の版が下限より古ければ、その依存の更新を計画に入れる
  (入っていなければ今どおり入れる)。詳細に「also updates rd_engine to 1.2.0」のように出す。
  一覧の依存が下限より古いときは導入を止め、理由を出す
- **validate**: 下限の版の形、名前が `app_requires` にあること、一覧の依存の版が下限を満たすこと
- **古い店 (3.5.3 まで)**: 下限を知らないので、今どおり名前だけで入れる。下限の要るゲームは `app_min_os` を
  この機能の入った版にして、古い店には入れさせない

## 作る所

- fmruby-core: doc/app-distribution/spec.md (3.2・5 節)、main/ruby/default_app/appstore.app.rb
- family-mruby-apps: tools/manifest.rb・registry.rb・validate.rb・selftest.rb、README の Dependencies

## 未確定

- 更新するとき、その依存を使っているほかのアプリにも新しい版が効く (エンジンの約束で守る前提)。
  店がそれを知らせるか
