# A5 指示: App Store の依存と、要るファームの版

計画は plan.md (段 A5)、経過は report/a1〜a4c.md。fmruby-core はブランチ `feature/area512-a4a`、
family-mruby-apps はブランチ `area512-compat` の上に積む。

## 決まっていること (2026-12-06 ユーザ決定)

- **依存**: ゲームを入れるとき AREA512 ランチャーが無ければ、黙って一緒に入れる (詳細の画面に「一緒に入る物」を書く)。
  ゲームを消しても AREA512 ランチャーは残し、消すかは利用者が決める。AREA512 ランチャーを消すとき、それに
  頼っている入れたアプリがあれば確認を出す (ダイアログの形は App Store の既存の確認に合わせる)。
- **要るファームの版**: 古いファームの端末の App Store では、そのエントリを一覧に出すが「要 <版> 以降」の印を付け、
  入れる操作を断る。

## 作るもの

1. **family-mruby-apps の道具** (`tools/manifest.rb`・`validate.rb`・`registry.rb`・`selftest.rb`、README):
   - `.app.toml` に依存 (例 `app_requires = ["area512_runner"]`) と要るファームの版 (例 `app_min_os = "3.3.0"`)
     の鍵を足し、registry.json・registry.tsv に載せる。名前は既存の `app_*` に揃える。
   - 検査: 依存先の id が registry にあること、依存が輪にならないこと、版の書式。selftest に、検査が
     それを捕まえる例を足す。
   - registry の `format_version` は、古い App Store が読めなくならない範囲で決める (上げると古い端末が
     一覧ごと読めなくなるなら上げない。どちらか report に書く)。
2. **fmruby-core の App Store** (`main/ruby/default_app/appstore.app.rb`):
   - 依存を先に入れる (入っていなければ)。途中で失敗したら、入れかけた物の扱いを決めて report に書く。
   - 要るファームの版と端末の版 (`FMRB_OS_VERSION` に当たる Ruby の値) を比べ、足りなければ印を出して断る。
   - 消すときの確認 (上の決定)。
   - 古い registry (鍵の無い物) も今どおり読めること。
3. **AREA512 のエントリ**: 全部に依存と要るファームの版を書く。版の値は、C の gem が入る次の版 (今は 3.3.0 と仮定。
   fmruby-core の `FMRB_OS_VERSION` は 3.2.0 のままなので、sim で「足りない」場面と「足りる」場面の両方を
   確かめる方法を考える)。
4. **古い App Store (今のファーム) で依存を知らずにゲームだけ入ったとき**: ゲームの数行の `.app.rb` が、
   AREA512 ランチャーが無いことを分かる言葉で出す (今は require の LoadError)。数行のままで済む形にする。

5. A4c の残件 (report/a4c.md): File Manager が関連付けの表を 1 回しか読まないので、AREA512 ランチャーが
   `/home/associations.toml` に行を足す前に File Manager を使っていると、main.manifest からの起動が再起動まで効かない。
   本体の FmrbAssoc に読み直しの口を足して直せるなら直す (表の中身や見え方は変えない)。仕様が変わるなら止まって返す。
   道具 5 本と host の `large_memory` は、ゲームと一緒に A6 の実機の計測で決めるので、変えない。

## 確かめること

- sim (Retro と Modern) とブラウザ版で、App Store から Bomb を入れると AREA512 ランチャーも入る、Bomb がランチャーと
  AREA512 ランチャーの一覧に出て起動する、Bomb を消してもランチャーは残る、ランチャーを消すと確認が出る。
- 版が足りない場面の印と、入れる操作が断られること。
- App Store の一覧は、ローカルの registry を指して試す (`/home/appstore_base.txt` の仕組み。公開の registry は変えない)。
- family-mruby-apps の `rake` (selftest を含む)、fmruby-core の `rake regress`。

## 範囲

- 触ってよい: family-mruby-apps (ブランチ `area512-compat`)、fmruby-core の appstore.app.rb とその周り
  (ブランチ `feature/area512-a4a`)。push・マージしない。公開の registry・GitHub Pages は変えない。
- 関係ない作業中の変更はコミットしない (instruction_a4b.md と同じ)。

## 止まる条件

- 上の決定で決まっていない、利用者から見た動きを決める必要が出たとき。
- registry の形の変更が古い端末を壊すとき。
- 見立てと違う事実。

## report (report/a5.md)

作った物、registry の形の変更点、古い端末での見え方、確かめたこと、見立てと違った点、残件。画面の写しは scratchpad の
a5_shots/ と NAS (手元の共有の置き場)。
終わったら sim_down・web_down し、build-linux を既定 (Retro) に戻す。
