# P1c の指示書: 後から入れた gem の取り込みと、足りない物の知らせ

> 更新: 2026-12-31 | アプリが `require` する gem を、要る gem ごと HTML に入れる。入っていない物があれば書き出すときに知らせる

## 1. 分かっていること

- gem は `/home/lib/ruby/gems/NAME-VERSION/` に置けば、HTML に入る OS で `require` できる (`picoruby-fmrb-const` の
  `__require_more_paths`)。`mustermann`・`tilt`・`erb`・`ruby` を `exportApp` の `files` に足した HTML を Chromium で開き、2 つとも動いた。
  4 つで HTML は 0.52 MB 大きくなった。
- 要る gem の名前は、それぞれの `gem.json` の `needs` にある。同じ名前が複数あれば新しいバージョンを使う (`main/ruby/default_app/common/fmrb_gems.rb`)。
- `gem.json` の `mrb_root`・`mrb_rite` が合えば `.mrb` を使い、合わなければ `.rb` を使う。
- C のライブラリを含む gem (`native/CPU.fnl`) は、この wasm では動かない。

## 2. 作る物

1. **`export.mjs` に、Node.js にも DOM にも依らない関数を足す。** 後でスタジオの画面が同じ物を使う。
   - アプリの Ruby のファイルから、文字列で書かれた `require` を拾い、入れてある gem のどれに当たるかを `lib/` のファイル名で決める。
     gem の中の `require` もたどり、`needs` と合わせて全部を集める。gem の名前と `require` の名前は同じとは限らない
     (`rack-protection` と `rack/protection`)。
   - 次を分けて返す: 取り込む gem、見つからない `require` (OS に組み込みの物は除く)、動かない gem (C のライブラリ)。
     組み込みの名前の一覧は、手で写さず、ビルドから作るか、判定できない物として知らせる。どちらにしたかを report に書く。
   - アプリの中の文字列から、ファイルのパスらしい物 (拡張子が画像・音・データの物、`/` で始まる物) を拾い、入れるファイルにも
     OS のファイルにもない物を知らせる。手がかりであって、完全な検査ではないことを表示にも書く。
2. **`make.mjs` と `rake edge:html`**: gem の置き場を `GEMS=<フォルダ>` で渡す (端末の `/home/lib/ruby/gems` と同じ形)。
   要る gem を自動で入れる。`GEM=名前,名前` で足せる。結果と知らせを表示する。知らせがあっても HTML は作る。
3. **ページ (`page.js`)**: 取り込んだ gem は `/home` に置くが、変わらないので保存の対象から外す。今のままだと、`/home` が変わるたびに
   gem も IndexedDB に書く。アプリの新しい HTML で gem が変わったときに、古い物が残らないようにする。
4. gem のライセンスのファイルは、gem のフォルダごと入れるので残る。画面の下の Licenses から、入れた gem の名前と
   ライセンスの全文も読めるようにする。

## 3. 範囲と決まり

- 触ってよいのは `edge/`・`rakelib/edge.rake`・`doc/html_export/`・`doc/README.md` (索引)。OS の側 (`main/`・`lib/`・`hosted/`) は変えない。
- **コミット・push・公開はしない。** スタジオの画面は作らない。
- 音を鳴らさない。自分が起動したブラウザだけを止め、一時ファイルは消す。確認はヘッドレスの Chromium でよい。
- コードのコメントは英語で ASCII、文書は常体で事実を淡々と書く。`ruby ../tools/wording_check.rb .` を 0 件にする。
- 共通のソースを変えないので `rake regress` は流さない。

## 4. 受け入れ条件

1. `require "mustermann"`・`require "tilt"` を使うアプリが、`GEMS=` を渡すだけで動く。要る gem も入り、要らない gem は入らない。
2. `require "sinatra"` を書いたアプリで、要る gem が全部入り、`require` が通る (サーバとしては使えない。通信がないため)。
   `require` にかかる時間と HTML の大きさを測る。
3. 足りない gem、足りないファイル、C のライブラリの gem が、それぞれ知らせに出る。組み込みのライブラリだけを使う既存のアプリ 5 本ほどで、
   余計な知らせがいくつ出るかを数えて report に書く。
4. gem は IndexedDB に入らない。アプリのセーブデータは今までどおり残る。gem なしの HTML と元の PNG の動きが変わらない。
5. `rake edge:html_test` に試験を足し、通る。

## 5. 止まる条件

利用者から見た動きを選ぶ必要が出たとき、OS の側の変更が要るとき。状況を `report/p1c.md` に書いて返す。

## 6. 報告

`report/p1c.md` に、作った物、決めたこと、確認の結果の表 (悪い結果も同じ表に)、残件を書く。plan.md を更新する。
