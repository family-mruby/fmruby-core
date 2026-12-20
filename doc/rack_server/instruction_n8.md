# N8 の指示書: アプリの依存の gem を、アプリを入れるときに自動で入れる

## 前提

- plan.md「アプリの依存の決定」(2026-12-20 ユーザ): アプリが使う gem は、アプリを入れるときに自動で入れる。削除は連動させない
- report/n4.md 4 章の提案 (A の行の最後に gems の欄、.app.toml の `app_gems`、ストアが `FmrbGems.plan` で足りない物を入れる) を土台にする
- N6b (report/n6.md の最後の節) の後の形: 公式の一覧に gem が載り、.mrb は版ごと。family-mruby-apps の作業木
  family-mruby-apps の作業木 (wt/apps-gems) (ブランチ store/gems) は N6b のコミットの上で続ける
- アプリの依存 (app_requires・app_requires_min) の今の扱いは family-mruby-apps の README と tools/registry.rb、ストアの appstore.app.rb

## やること

1. **書き方** (family-mruby-apps): .app.toml に `app_gems = ["sinatra"]` (gem の名前の並び。依存の gem は一覧の needs から辿るので書かない)。
   tools/validate.rb は名前が一覧の gem にあるかを確かめる。tools/registry.rb は A の行の最後に欄を足し (古いストアは余った欄を読まない
   ことを 3.5.3 の読み手で確かめる)、registry.json に `"gems"` を足す。README の .app.toml の項目に 1 節
2. **ストア** (fmruby-core appstore): アプリを入れる・更新するとき、`app_gems` から足りない gem (needs を辿った全部) を、
   今の gem の入れ先の決まり (SD があれば SD、無ければ内蔵、空きを先に確かめる) で入れてからアプリを入れる。確かめの箱に
   「一緒に入る gem」を名前と大きさで出す。gem が入らなかったら (空き・網) アプリも入れずに理由を出す。入っている gem は入れ直さない
3. **起動時** (できる範囲で小さく。入れ先の決定: gem は SD 優先、抜けたら知らせる): SD を抜いて gem が見えないときは「SD が要る」を出す。 `app_gems` の gem が無いまま起動したアプリ (fs で置いた等) は、require の失敗のときに
   「gem install NAME」で入る旨をログと (窓のあるアプリなら) 画面に出す。仕組みが大きくなるなら案として report に書くだけ
4. **見本**: fmruby-core の flash/app/web/wiki の .app.toml に `app_gems = ["sinatra"]` を書く (内蔵のアプリは今は何もしないが、
   書き方の手本として)。公式の一覧に Web アプリの見本を足すかは足さない (ユーザが決める)

## 確認

- `rake regress` (fmruby-core)、`rake` (apps)
- sim (Modern) で: gem が入っていない状態から、`app_gems = ["sinatra"]` の試しのアプリ (作業木の写し、公式の一覧と同じ中身を手元の HTTP で配る) を
  ストアで入れると 9 本の gem とアプリが入り、起動して答える。2 本目の同じ gem を使うアプリは gem を入れ直さない。空きが足りない場合 (写しで
  大きな値にした gem) はアプリも入らず理由が出る。ストアの画面の新しい所は sim_screenshot で 1 枚ずつ見る
- 3.5.3 の読み手に新しい registry.tsv を読ませ、アプリの読みが前と同じ
- `rake regress:size` (内蔵 RAM ±0)

## 止まる条件

- 既存のアプリの行・入れ方が変わる、古いストアが新しい一覧で困る、範囲外の変更が要る、利用者から見た動きの選び方が要る
  (例: gem が入らないときにアプリだけ入れる、を選ぶ必要が出た)。report/n8.md に書いて返す

## 作業の決まり

- family-mruby-apps は作業木だけ (本体 checkout は別の作業中)。どちらも push しない (親)
- `rake clean_all` はしない。実機は使わない。コメントは ASCII、PC 固有の値を書かない。コミットはファイル名を指定し、規約どおり
- report: report/n8.md (変えたこと、試験の結果、見立てと違った点、残件)
