# N6 の指示書: 公式の一覧 (family-mruby-apps) に gem を載せる

## 前提

- ユーザの指示 (2026-12-20): 「ストアに必要なものは公開してね」。gem を公式の一覧に載せ、main へ push するところまで (push は親)
- report/n4.md: 一覧 (registry.tsv) の G 行 (gem) と H 行 (その gem のファイル、gem.json が最後)。古いストアは知らない行を飛ばす
  (3.5.3 の読み手で確認済み)。tools/fmrb_sd_gems.rb の `catalog OUT --gems ... --mrb` が gems/NAME-VERSION/ の中身と行を作る。
  入れる側は main/ruby/default_app/common/fmrb_gems.rb (既定の取り先は family-mruby-apps の main の raw)
- report/n5.md: require は gem.json の lib_files と mrb_root で引く。.mrb は mrb_root が入れた先と同じときだけ使う
- report/n3.md: Sinatra を動かすのに要る 9 本 (sinatra・rack・rack-protection・rack-session・mustermann・tilt・erb・logger・ruby (の写し) ほか、
  実際の組は fmrb_sd_gems.rb の既定に従う)

## やること (作業木 family-mruby-apps の作業木 (wt/apps-gems)、ブランチ store/gems、origin/main から)

1. family-mruby-apps に `gems/NAME-VERSION/` を置く (fmrb_sd_gems.rb catalog が作る形そのまま。ライセンスのファイルも)。.mrb を入れるかは、
   N4 の実機の確認と同じ (`--mrb`) にする。.mrb は作った mrbc の版に縛られるので、版が合わない端末が .mrb を読んだときに .rb に戻れるかを
   コードで確かめ、戻れないなら止まって返す
2. tools/registry.rb (と Rakefile の生成・照合) が gems/ から G・H の行を registry.tsv の A の行の後に書き、registry.json に `"gems": [...]` を足す。
   既存のアプリの行は 1 バイトも変えない。tools/validate.rb で gem の形 (gem.json があり、H の sha256 が合う、ライセンスのファイルがある) を確かめる
3. README (公式の一覧の説明) に gem の節を短く。gem の作り直しの手順 (fmruby-core の fmrb_sd_gems.rb を使う) も
4. family-mruby-apps の `rake` (CI と同じ) を通す

## 確認

- `rake` (apps) が通る。registry.tsv の差分は G・H の行の追加だけ (A の行は同じ)
- sim (Modern、今の build-linux) で、/home/appstore_sources.txt を使わず**既定の取り先を作業木の中身に向けた状態**で shell の
  `gem install sinatra` が入り、`compare.rb --app wiki` が 13/13。向け方は、作業木を手元の HTTP で配り appstore_sources に書くのでよい
  (公式の一覧と同じ中身になっていれば足りる)。終わったら sources・入れた gem を消す
- 3.5.3 の読み手 (tools/store_tsv_compat.rb) に新しい registry.tsv を読ませ、アプリの読みが前と同じ

## 止まる条件

- .mrb の版が合わないときに .rb に戻れない、既存のアプリの行が変わる、ライセンスが配ってよいか分からない gem がある、範囲外の変更が要る。
  report (fmruby-core の doc/rack_server/report/n6.md) に書いて返す

## 作業の決まり

- family-mruby-apps は作業木だけを触る (本体 checkout は別の作業中なので触らない)。push しない
- fmruby-core は report と、要れば fmrb_sd_gems.rb の小さな直しだけ。`rake clean_all` はしない。実機は使わない
- コメントは ASCII だけ (公開リポジトリ)。PC 固有の値を書かない。コミットはファイル名を指定し、規約どおり
