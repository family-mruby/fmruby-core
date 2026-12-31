# P2b: 書き出すのは /app/usr だけ、create_app はフォルダに作る

> 状態: 完了 | 更新: 2026-12-31 | Shell の `create_app` が `/app/usr/<名前>/` にアプリを作り、スタジオの書き出しは `/app/usr` のアプリだけを扱う。`create_app`、Editor での編集、書き出し、`file://` での起動までが、ブラウザ版 (Chromium、ヘッドレス) で通った

指示書は [instruction_p2b.md](../instruction_p2b.md)。直す前は `56b53643`。[p2.md](p2.md) の `/home` に関する記述は、この段で変わった。

## 1. 作った物

| 場所 | 中身 |
|---|---|
| `main/ruby/default_app/shell/shell_commands.rb` | `create_app` が `/app/usr/<名前>/<名前>.app.rb` と `.app.toml` を作る。ヘルプと使い方の表示 |
| `wasm/web/apphtml.js`・`index.html` | 一覧と「Also」を `/app/usr` だけにした。`/home` のアプリがあるときの知らせ。How to use it の 1 項目 |
| `edge/html/export.mjs`・`export_test.mjs` | `mayHoldKeys` から `/home` の設定ファイルのパスを外した |
| サイトの checkout の 10 ページ (英語・日本語 5 組) | `hello_world`・`shell`・`app_toml`・`remote_desktop`・`serial_files` の例をフォルダの形にした。未コミット |

テンプレート (`/usr/share/template/`) には場所を書いた所がなく、変えていない。

## 2. 決めたこと

- **`create_app` が断る条件は 3 つ**: `/app/usr/<名前>`、`/app/usr/<名前>.app.rb`、`/app/usr/<名前>.app.toml` のどれかがある。
- **テンプレートを読んでからフォルダを作る。** 書けなかったときは、2 つのファイルとフォルダを消す。`/app/usr` を作っていた場合、それは残る。
- **`/home` の中は、アプリのプログラムがあるかを名前で見るだけ** (`/home/lib` を除く)。中身は読まない。
- **`/home` のファイルの知らせには「Add」を付けない。** 入れないことと、アプリが読むファイルはアプリのフォルダに入れることを書く。
- **遠隔のツールの例は `mkdir` と `put` にした。** `push` は、大きさが同じファイルを送らないので、直して送り直す手順に向かない。
- サイトの `hello_world` に、3.9.0 までは `/app/usr/` に直接置いていたことと、その形のアプリも動くことを書いた。

## 3. 確認の結果

ブラウザ版は `rake wasm:dist`、ひな形は `rake edge:png` で作り直した。どちらの wasm にも、新しいヘルプの文が入っていることを確認した。

| 項目 | 結果 |
|---|---|
| 1. `create_app my_clock` (Shell にキーで入力) | フォルダと 2 つのファイルができ、起動した。ランチャーの再読み込みの後、一覧に出た |
| 1. 2 回目、前の形の `.app.rb`・`.app.toml` がある名前 | 理由が出て、何も書かなかった。前のファイルは変わらない |
| 2 つ目のファイルを書けない (ページの側で失敗を起こした) | 理由が出て、フォルダは残らなかった |
| 前の形のアプリ | 起動し、書き出して `file://` でも動いた。ランチャーでは見ていない |
| 2. Editor で 1 行足して保存し、書き出して `file://` で開く | 足した行が動いた |
| 3. `/home` のアプリとファイル | 一覧、「Also」、書き出した HTML 3 個のどれにも入っていない。知らせが出た |
| 3. gem | `mustermann`・`tilt` のアプリに 4 個が入り、動いた |
| 4. `rake regress` | 通った (ホストの試験 62、描画 792) |
| 4. `rake edge:html_test` | 19 本とも通った |
| 4. `wording_check` | fmruby-core・サイトとも 0 件 |
| 4. サイトの `./build.sh` (中で `scripts/check_links.rb` を流す) | 通った |
| Retro・Modern の実機と sim、`rake regress:run` (VM プール) | 試していない |
| スマートフォンの幅 | P2 で確認した後、この段では見ていない |

## 4. 残件

- `../doc/release.md` は変えていない。要る変更は p2.md の 6 章のまま。
- サイトの変更は、`create_app` の変更が入るリリースに合わせて公開する。
- サイトの `hello_world` は、ランチャーの中を右クリックすると再スキャンすると書いている。ブラウザ版では、アイコンの上の右クリックで
  「Add to desktop」のメニューが出た。再読み込みは、題名の右のボタンでできる。この段では直していない。
- サイトの `getting_started/studio` に、書き出しのボタンの説明はまだない。
- コミットすると HEAD が変わるので、`rake edge:png` を流し直す (p2.md の 5 章)。

## 5. App Store のアプリ (2026-12-31 追加)

- App Store から入れたアプリは `/app/usr/<id>/` にあるので、そのまま書き出せる。
- **必要な別のアプリも自動で入れる。** `.app.toml` の `app_requires` をたどる (`export.mjs` の `appRequires`)。入れていなければ赤い欄に出す。
- **プログラムが読み込まない Ruby のファイルの `require` は、手がかりの扱いにした。** アプリのフォルダには PC 用の道具が入っていることがあり
  (`rd_engine` の `chunky_png`)、確かな物の欄に余計な知らせが出ていた。
- `rake edge:html` は `app_requires` のアプリの名前を表示する。入れはしない。

| 項目 (Chromium、ヘッドレス) | 結果 |
|---|---|
| 公開中の App Store から `swing_adventure` を入れて書き出す | HTML で始まった (5.99 MB) |
| `rpg_demo`・`star_well` (`rd_engine` が必要) | 必要なアプリが自動で入り、HTML で始まった |
| `area512_tour` (`area512_runner`)、`stackchan_remote` (`stackchan`) | 同じ |
| 必要なアプリを入れていないとき | 4 本とも赤い欄に出た |
| `rake edge:html_test` | 21 本とも通った |
| ほかの 38 本 | 試していない |

ネットワーク・センサー・マイクを使うアプリは、書き出せても HTML ではその機能を使えない。

## 6. 作者とライセンス (2026-12-31 ユーザ)

- `.app.toml` の `app_author` と `app_license` (App Store が読んでいる項目) を、書き出した HTML の Licenses に出す。どちらも任意で、
  書いていなければ何も出さない。`app_license` は、画面の下のアプリの名前の後にも出す。
- 一緒に入れたアプリ (`app_requires`) の分と、アプリのフォルダにある `LICENSE` などのファイルの全文も出す。
- Licenses は 1 件ずつ畳んで並べる。押すと本文が開く。OS の分 (GPL-3.0、ほかのソフトウェア、画像・フォント・音) も 3 件に分けた。
- **`app_license` が `MIT` で、`LICENSE` か `COPYING` がないアプリには、MIT の標準の本文を付ける。** Copyright の行は `app_author` から作り、
  年は書かない。素材の分のファイル (`LICENSE-StackChan.txt` など) は、別の件として並べる。ほかのライセンスは名前だけを出す。
- `create_app` のひな形に、`app_author` と `app_license` の 2 行をコメントで入れた。
- 確認 (Chromium、ヘッドレス): `shooter` で MIT の本文、`stackchan_remote` で 2 つのアプリの本文と `LICENSE-StackChan.txt`、
  `LICENSE` を置いた試験用のアプリでそのファイルの中身が出た。書いていないアプリでは OS の 3 件だけが出た。
  ひな形のまま書き出したアプリも始まった。`rake edge:html_test` は 22 本、`rake regress` はホスト 62 組と描画 792 件が通った。
