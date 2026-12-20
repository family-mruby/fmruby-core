# N11b の指示書: ブラウザ版で gem を入れ、Web アプリを同じブラウザで開く

## 前提

- plan.md「N7 の後の決定」(ユーザ): ブラウザ版でも Modern と同じように gem を入れ、Web アプリ (Sinatra) まで狙う。fmruby-web の擬似サーバの
  仕組みを借り、ブラウザ版で作ったページを同じブラウザで開けるところまで
- N11a の後 (ブラウザ版の VM がページで伸びる)
- 今のブラウザ版は gem を読めない扱い (main/ruby/default_app/common/fmrb_gems.rb の `supported?` が wasm を外す)。ブラウザ版のビルドに
  picoruby-cruby-compat と、N3 で足した遅延の gem 群が入っていない (lib/upstream の family_mruby_*.rb と、ブラウザ版のビルドの設定を比べる)
- fmruby-web: report/r1.md〜r3.md に、本物の rack を Service Worker の擬似サーバで動かす形 (env の組み立て、prefix、マウント)。Rack の層は
  fmruby-core の lib/gems/picoruby-fmrb-rack と共有を目指す (plan.md の未確定事項)
- ブラウザ版の保存は /home (ブラウザの保存領域)。SD は無い

## やること

1. ブラウザ版のビルドに compat と遅延の gem 群を入れ、`FmrbGems.supported?` をブラウザ版でも真に。入れる先は /home の gem の置き場
   (SD が無いので内蔵の扱い)。ストアの「Modern only」の断りはブラウザ版では出なくなる。shell の `gem install`、ストアのアプリの依存の自動インストールが通る
2. Web アプリ: ブラウザ版で `rack =` のアプリを起動すると、同じブラウザの別のタブ (か窓の中) で開ける。fmruby-web の擬似サーバの形を読み、
   ブラウザ版の Family mruby の Service Worker に合う形を決めて report に (写しを作らない置き方を優先)。要求は VM の Rack アプリへ渡し、答えを返す
3. 文書: ブラウザ版で gem と Web アプリが使えることを、利用者向けの説明に
4. **親が実機で見つけた不具合** (2026-12-21、P4-Nano): Web アプリの `config.ru` をパスで直に起動すると (遠隔操作の /app/launch や
   ファイラから開いた形)、.app.toml の `rack =` を通らず、ふつうのスクリプトとして既定の 16 KB のスタックで読まれ、`require "sinatra"` の
   途中で Stack protection fault になって**端末ごと再起動**した。.ru を開いたときは隣の .app.toml (`rack = "config.ru"`) を探して Web アプリとして
   起動するのが自然な直し (見つからなければ、アプリの誤りとして断る)。直し方が利用者から見た動きを選ぶものになるなら止まって返す。
   sim で再現してから直す (sim では端末ごとは落ちない見込みなので、どう見えるかも report に)

## 確認

- `rake regress`、`rake regress:screens`
- ブラウザ版 (web_up) で: shell の `gem install sinatra` が公式の一覧から入る (または手元の HTTP の写し)。wiki のアプリを起動し、開いたページで
  `test/rack_server/compare.rb` と同じ要求 (取れる範囲) が CRuby と同じ答え。再読み込みしても gem が残る
- fmruby-web の `rake test:rack`・`test:gems` (compat を共有しているため)

## 止まる条件

- Service Worker の範囲 (オリジン・公開の配置) で、ブラウザ版の公開の形を変える必要が出たとき、範囲外の大きな変更、利用者から見た動きの選び方。
  report/n11b.md に書いて返す

## 作業の決まり

- fmruby-core の本体 checkout (develop)。fmruby-web は読むだけ (変える必要が出たら止まって返す)。push しない。`rake clean_all` はしない。実機は使わない
- コメントは ASCII、PC 固有の値を書かない。コミットはファイル名を指定し、規約どおり
- 見つけた不具合は直し、別のコミットにして report に書く
- report: report/n11b.md
