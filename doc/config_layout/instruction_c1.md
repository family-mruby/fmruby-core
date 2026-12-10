# C1 の指示: config/ を機種ごとのフォルダへ

> 対象: サブ (Opus) | 作業場所: fmruby-core の本体 checkout (ブランチ y8/patchify)、直下のリポジトリ (ブランチ launcher/curation) | 2026-12-10

plan.md のとおりに移す。手順:

1. 移す前の基準を取る: 全機種の `rake build:esp32` の build/storage.bin・build/fmruby-core.bin の sha256、sim の build-linux の
   flash の写し、ブラウザ版の bundle のファイル一覧と sha256 を scratchpad に控える (機種ごとに clean_all が要るなら要るだけ)。
2. `git mv` で移し、参照を全部直す (plan.md の方針の一覧)。fmruby-graphics-audio と installer・サイト・family-mruby-apps が
   fmruby-core の config を読んでいないかも grep する (読んでいれば一覧を report に書き、直下と graphics-audio は直す、
   公開のリポジトリは差分の案だけ)。
3. 受け入れ条件の確かめ。sha256 が違うものがあれば、理由 (時刻の埋め込みなど) を確かめて report に書く。
4. 実機は触らない。

止まる条件: sdkconfig の作り直しが要る、移すと動きが変わる、公開のリポジトリを直さないと壊れる。

コミット: 英文 (`refactor(config): ...`)、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。push しない。自分のファイルだけ add。
report は doc/config_layout/report/c1.md (常体)。終わったら build/ をどの機種で終えたか書く。
