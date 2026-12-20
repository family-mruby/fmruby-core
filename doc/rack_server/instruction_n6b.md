# N6b の指示書: .mrb をバイトコードの版ごとに持ち、公式の一覧に gem を載せる

## 前提

- instruction_n6.md と report/n6.md (版の違う .mrb を読むと require が `invalid RITE version` で止まり、.rb に戻らない)
- **ユーザの決定 (2026-12-20)**: 「バージョンごとの mrb を持つ」。公式の一覧は gem ごとに、バイトコードの版 (RITE の版、今は `0400`) ごとの
  .mrb を持てる形にする。端末は自分の版の .mrb だけを入れ、合う版が無ければ .rb だけで入れる
- report/n6.md 2 章の案 A の「版を書いて両方で見る」は、この形の中でそのまま使う (焼き直しで端末の版が変わった後に残っている前の .mrb を使わないため)

## やること

1. **配る形** (fmruby-core tools/fmrb_sd_gems.rb の catalog): gem の .rb は今どおり `gems/NAME-VERSION/lib/...`。.mrb は
   `gems/NAME-VERSION/mrb/<版>/lib/...` (版は .mrb の先頭 8 バイトの RITE の後の 4 文字) に置く。G の行に持っている版の並び
   (例 `0400`、複数ならカンマ区切り) を足す。H の行は今どおりファイルごと (パスに mrb/<版>/ が入る)。古い一覧の読み手が知らない欄・パスで
   困らないことを確かめる (3.5.3 の読み手 tools/store_tsv_compat.rb と、develop の入れる側の前の版)
2. **入れる側** (main/ruby/default_app/common/fmrb_gems.rb、shell・ストア共通): 端末の版 (`RITE_VERSION` に当たる値) の .mrb があれば
   `mrb/<版>/lib/X.mrb` を `lib/X.mrb` に置いて gem.json に `mrb_rite` を書く。無ければ .mrb を入れず .rb だけ。mrb_root の決まりは今どおり
3. **require の索引** (lib/gems/picoruby-fmrb-const): gem.json の `mrb_rite` が端末の版と同じときだけ .mrb を使う (無い・違うなら .rb)。
   lib/ を直したら `rake clean`
4. **公式の一覧** (family-mruby-apps の作業木 family-mruby-apps の作業木 (wt/apps-gems)、ブランチ store/gems): instruction_n6.md のやること 1〜4 を、
   この形で行う (gems/ を置く、registry.rb と Rakefile の生成・照合、validate、README の gem の節と作り直しの手順)

## 確認

- `rake regress` (fmruby-core)、`rake` (apps。registry.tsv の差分は G・H の行の追加だけ)
- sim (Modern) で公式の一覧と同じ中身を配り、shell の `gem install sinatra` で入って `compare.rb --app wiki` 13/13。
  入った gem に .mrb と `mrb_rite` があること
- 版が合わない場合: 一覧の版を別の値に書き換えた写しで入れると .rb だけで入り、wiki が動く。入れた後に gem.json の mrb_rite を書き換えると、
  require が .rb を読む (どちらも写しで試し、元に戻す)
- 3.5.3 の読み手に新しい registry.tsv を読ませ、アプリの読みが前と同じ
- `rake regress:size` (内蔵 RAM ±0)

## 止まる条件

- 既存のアプリの行が変わる、古い読み手が新しい一覧で困る、ライセンスが配ってよいか分からない gem がある、範囲外の変更が要る。
  report/n6.md に節を足して返す

## 作業の決まり

- family-mruby-apps は作業木だけ (本体 checkout は別の作業中)。どちらのリポジトリも push しない (親)
- `rake clean_all` はしない。実機は使わない。コメントは ASCII だけ。PC 固有の値を書かない。コミットはファイル名を指定し、規約どおり
- report: fmruby-core の report/n6.md に節を足す (変えたこと、試験の結果、見立てと違った点、残件)
