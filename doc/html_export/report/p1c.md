# P1c: 後から入れた gem を HTML に入れ、足りない物を知らせる

> 状態: 完了 | 更新: 2026-12-31 | `rake edge:html` に `GEMS=<フォルダ>` を渡すと、アプリが使う gem を要る gem ごと HTML に入れる。`mustermann`・`tilt`・`sinatra` の `require` が Chromium (ヘッドレス) で通った。足りない gem・ファイルと、C のライブラリの gem を書き出すときに知らせる。Chromium 以外では試していない

指示書は [instruction_p1c.md](../instruction_p1c.md)。直す前は `1cfabbdd`。

## 1. 使い方

```
rake edge:html APP=<アプリ> GEMS=<端末の /home/lib/ruby/gems と同じ形のフォルダ> [GEM=名前,名前] [OUT=] ...
```

`GEM=` は、`require` から分からない gem を足すときに使う。知らせがあっても HTML は作る。ひな形は `rake edge:png` で作り直した物が要る
(前のひな形には、組み込みの名前の一覧がない。使うとエラーで止まる)。

## 2. 作った物

| 場所 | 中身 |
|---|---|
| `edge/html/export.mjs` | `machineContents` (ひな形の OS が持つ `require` の名前とファイル)、`findNeeds` (要る gem と、足りない物)。`exportApp` に `gems`。どれも Node.js にも DOM にも依らない |
| `edge/html/make.mjs` | `--gems=`・`--gem=` と、結果・知らせの表示 |
| `edge/png/build.rb` | 組み込みの `require` の名前の一覧 (`features.json`、圧縮して 0.6 KB) をひな形に入れる |
| `edge/png/page.js` | gem を保存の対象から外す。Licenses に gem の名前とライセンスの全文 |
| `edge/html/export_test.mjs` | 試験を 8 本足した (計 16 本) |
| `rakelib/edge.rake` | `GEMS=`・`GEM=` |

## 3. 決めたこと

- **組み込みの名前の一覧は、ビルドから作る。** 端末の `require` が見る表 (`picogem_init.c`) を `build.rb` が読む。
  最初の gem を読むときに `picoruby-cruby-compat` が足す 2 つ (`ipaddr`・`zlib`) は、その gem のソースから拾う。
  端末で 131 個の名前を `require` し、通らなかった 27 個が `findNeeds` の答えと一致した。
- **`require` の探し方は端末に合わせる。** 組み込み、`/lib`、gem の順。gem は名前ごとに一番新しいバージョンだけを、名前の順に見る。
- **gem の中は、実際に読まれるファイルからたどる。** gem の全部のファイルを見ると、使わない gem まで入るため。
  ただし `require(path)` のように名前を実行中に作る gem は、その gem の全部のファイルを見る。
  最初はこれがなく、`mustermann` が使う `forwardable` (gem `ruby`) が抜けて `LoadError` になった。
  その代わり、`tilt` を使うと `erb` と `ruby` も入る (使わない場合も。HTML で約 0.25 MB)。
- **`.mrb` は、`mrb_root` が `/home/lib/ruby/gems` の gem の分だけ入れる。** それ以外の場所用の `.mrb` と、ストアの配布の形にある `mrb/` は
  端末が読まないので入れない。バイトコードのバージョンは端末が調べ、合わなければ `.rb` を使う。
- **C のライブラリの gem は入れない。** アプリの `require` は `LoadError` になる。
- **gem の中の足りない `require` は、2 つに分けて知らせる。** gem を読むと必ず通る物は、アプリの `require` と同じ欄に出す。
  条件付きの物と、使わないかもしれないファイルの物は、名前だけを 1 行にまとめる。
- **ファイルの知らせは、`/home` の物を別の欄にする。** アプリが自分で作る物が多いため。`/tmp` は起動のときに空なので出さない。
- **gem はいつも HTML に入っている物を使う。** アプリや利用者が gem のファイルを変えても、開き直すと戻る。
  gem の上のフォルダ (`/home/lib` など) も、ほかに中身がなければ保存しない。

## 4. 確認の結果

Chromium (ヘッドレス、`file://`) で、1 回以上動かした。gem は `tools/fmrb_sd_gems.rb install` で作った物 (`.rb` だけ、`.mrb` 付き) と、ストアの配布の形。

| 項目 | 結果 |
|---|---|
| `mustermann` と `tilt` を使うアプリに `GEMS=` だけを渡す | 2 つとも動いた (3 種類の置き場とも)。入った gem は `mustermann`・`ruby`・`tilt`・`erb`。`rack`・`sinatra` などは入らない |
| 同じアプリに `GEMS=` を渡さない | 知らせに出て、開くと `LoadError` |
| `require "sinatra"` | 9 個の gem が全部入り、通った。ルートを 1 つ直接呼ぶと 200 が返った。サーバとしては試していない |
| `.mrb` 付きの gem | `tilt.mrb` が読まれた |
| 足りない gem (`nokogiri`)・足りないファイル・C のライブラリの gem (`quirc`) | それぞれの欄に、ファイル名と行番号付きで出た |
| gem が IndexedDB に入らない | 入ったのはアプリのファイルだけ |
| gem のバージョンを変えた HTML、gem のない HTML、元の HTML を順に開く | 古い gem は残らず、起動の回数は 1 → 6 と続いた |
| 利用者が `/home/lib/ruby` に置いたファイル | gem のある HTML とない HTML の両方で残った |
| 書いてから 50 ms 後に読み直す (sinatra 入り) | 10/10 残った |
| Licenses | gem 4 個の名前と、ライセンスのファイル 7 つの全文、その後に OS の分が出た |
| gem なしの HTML (Shooter、試験のアプリ) | 始まった。ページのエラーなし |
| 元の PNG | デスクトップが起動し、`/home` のファイルが読み直した後も残った |
| `rake edge:html_test` | 16 本とも通った |
| Firefox・Edge・Safari・スマートフォン、人の操作 | 試していない |
| `rake edge:worker:test`・`rake regress` | 流していない (Worker が使うファイルと共通のソースは変えていない) |

| 大きさと時間 | `.rb` だけ | `.mrb` 付き |
|---|---|---|
| gem なしの HTML | 5.52 MB | |
| `mustermann` と `tilt` の HTML | 6.06 MB | 6.41 MB |
| `sinatra` の HTML | 6.78 MB | 7.66 MB |
| `require "sinatra"` (アプリの中の時計、開発の PC、1 本ずつ各 3 回) | 154〜175 ms | 112〜119 ms |

ブラウザを 4 つ並行で動かしたときは、`require "sinatra"` に 206〜281 ms かかった。`/home` の一覧を作る時間 (3 秒ごとに 1 回) は、gem 4 個で 0.3 ms、sinatra の 9 個 (`.mrb` 付き) で 2.4 ms。

### 余計な知らせの数

指示書は 5 本ほどだったが、道具で数えられるので全部で数えた。

| 対象 | 本数 | 知らせなし | 知らせの数 |
|---|---|---|---|
| 同梱のアプリ (`/app/test`・`/app/usr` を除く) | 56 | 46 | 23 |
| ストアのアプリ | 44 | 25 | 58 |

同梱の 23 件のうち、動かない原因になるのは `net/http` の 1 件 (Weather)。残りの 22 件は余計で、`/home` の欄が 10 件、
Tour 3 本が自分で作るファイルの名前が 9 件、SD カードのフォルダが 2 件、なくてもよい曲のファイルが 1 件。
ストアの 58 件は 1 件ずつは分けていない。役に立つ物 (`rpg_demo` と `star_well` に要る別のアプリ `rd_engine`、`nova_front` の `asterism`) と、
余計な物 (アプリのフォルダに入っている開発用の道具の `require`、説明や別のフォルダのファイルの名前) の両方がある。

## 5. 残件

- コードを読むだけなので、実行中に作る名前 (`require "#{dir}/x"` など) の不足は知らせに出ない。
- `tilt` を使うアプリでは、使わないテンプレートの gem の名前が 1 行に 39 個ほど並ぶ。
- gem は圧縮せずに base64 で入れている。圧縮すれば小さくなるが、測っていない。
- SD カードと本体の両方に gem がある端末では、置き場を 1 つだけ渡す。2 つを合わせることはしていない。
- 別のアプリのフォルダ (`rd_engine` など) は、知らせるだけで、一緒に入れる方法はない。
- スタジオの画面 (P2) では、`/home` の欄のファイルが利用者の `/home` にあるかを調べれば、余計な知らせを減らせる。
- コミットの後に `rake edge:png` を流し直す。画面の Source は、作ったときの HEAD を指す。

## 6. ユーザが決めること

- C のライブラリの gem を入れないままでよいか。入れると `require` は通り、使ったところでエラーになる。
- `rd_engine` のような、別のアプリに頼るアプリを書き出せるようにするか。
