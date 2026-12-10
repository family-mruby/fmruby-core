# L1 の指示: 実機の像だけの除外と、ストアへの登録の準備

> 対象: サブ (Opus) | 作業場所: fmruby-core の本体 checkout (ブランチ y8/patchify のまま続ける)、family-mruby-apps は worktree | 2026-12-10

決めたことは plan.md「決めたこと」、アプリごとの中身は report/l0.md の 3 章・6 章。

## やること

1. **像だけの除外のリスト**: 実機の storage の像 (CMake が作る storage.bin と、app_sync が比べる build/storage_root) だけが
   読むリストを足す。共通のもの 1 つと機種ごとのもの (無ければ無し) の 2 段。今の storage_exclude_common /
   storage_exclude_<機種> (ブラウザ版の bundle も読む) とは別にし、ブラウザ版 (rakelib/wasm.rake) と sim は読まない。
   名前と置き場は今のリストに並べて決める (例: config/image_exclude_common.txt・image_exclude_<機種>.txt)。
   各リストの冒頭に、何が読むかを英文のコメントで書く。
2. **リストの中身**: plan.md の決めたとおり。ストアへ移すアプリと debug・PyBench を共通に入れる (Modern だけのアプリも
   共通に書いてよい。Retro の像には元から無い)。GPIO Viewer は実機の像に入れ、ブラウザ版から外す
   (今 Retro の像から外しているなら理由を調べ、Retro に入れて困るなら Retro は外したままにし report に書く)。
   共有の素材 (/usr/share の sprites・sounds/midi など) で、移すアプリだけが使うものも外す。残るアプリが使うものは残す。
3. **回帰の道具**: tools/regress/targets.rb の `carries?` などが、実機の機種について新しいリストを読むようにする
   (sim・ブラウザ版の場面は変わらない)。regress:size が storage の大きさを見ているなら基準の変化を report に書く (基準は親が更新)。
4. **ストアへの登録の準備** (family-mruby-apps): `git -C /home/kishima/fmrb/family-mruby-apps worktree add
   /home/kishima/fmrb/wt/apps-l1 -b feature/bundled-apps origin/main` で作業場所を作る (ユーザの checkout は
   切り替えない・触らない)。移すアプリを apps/<id>/ に置き、.app.toml (app_env・app_min_os・app_files)、registry を
   リポジトリの決まり (README・道具の validate) どおりに作る。アプリの中の絶対パスを /app/usr/<id>/ の形に直す
   (共有の素材はアプリへ持ち込む、midi_apu と rpg_demo の曲、麻雀の icon・require)。robo_explorer は分け方の案を
   report に書き、案の 1 つで作る。validate が通ること。app_min_os は次のリリース (3.5.1 の次) で動く版にする。
   公開のリポジトリなのでコメントは ASCII だけ。
5. **名指しの直し**: fmruby-core の /usr/share/doc (ai_helper.md・chat.md など) は「ストアから入れる」と書く。
   tools の例 (fmrb_rd_http.rb・fmrb_rd_launch.rb の mic_spectrum) は残るアプリに付け替える。
   サイト (tmp/family-mruby.github.io) の名指しは一覧を report に書くだけ (直すのはリリースのとき)。
6. **確かめ**: `rake regress`。Retro (NARYAv3) と Tab5 の像を作り、build/storage.bin の使っているブロックを
   report/l0.md 4 章の見積もりと比べる。build/storage_root に外したものが無く、残すものがあること。
   ブラウザ版の bundle (rake wasm:site 相当の中身の一覧) に外したものが残っていること (ビルドが重ければ一覧を作る段だけ)。
   ストアの登録は family-mruby-apps の validate と、移したアプリの 1〜2 本 (rb・bas) を sim で /app/usr/<id>/ に置いて
   起動できること (sim_app でパスを起こす。sim は本体 checkout の build-linux)。

## 止まる条件

- 外すと本体の動き (関連付け・デスクトップの既定・ショートカット・ヘルプ) が壊れるものが見つかったとき (そのアプリは外さず report へ)。
- ストアの決まり (id とスクリプトの 1 対 1、validate) に合わせるためにアプリの作りを大きく変える必要があるとき。
- 端末の店 (fmruby-core のストアのアプリ) やストアの道具の仕様を変える必要が出たとき。

## 範囲

- fmruby-core: config/、CMake の storage の像を作る所、rakelib (像と app_sync の所)、tools/regress、flash/usr/share/doc、
  tools の例、doc/launcher_curation/。flash/app のアプリ自体は動かさない (ブラウザ版・sim に残るため)。
- family-mruby-apps: 上の worktree の feature/bundled-apps だけ。push しない。
- コミット: fmruby-core は y8/patchify へ (`feat(storage): ...` など英文、Co-Authored-By)、family-mruby-apps は作業ブランチへ。
- 終わったら family-mruby-apps の worktree は残してよい (親が検収する)。build/ をどの機種で終えたか report に書く。

## report/l1.md に書くこと

リストの形と読む所、外したもの・残したもの、ブロックの実測、ストアに置いたアプリと直したパス、robo_explorer の案、
名指しの一覧 (直したもの・リリースのときに直すもの)、流した道具の要約の行、残件。
