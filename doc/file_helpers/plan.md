# File.read・File.write・File.foreach などを足す

> 状態: 進行中 | 更新: 2026-12-09 | F1 済 (8 メソッド、本体 54 か所を置き換え、内蔵 RAM 0・VM +264〜400 B、report/f1.md)。develop に取り込み済み (2026-12-09)、出すのは次のリリース

## 目的

File・IO は自前のまま持つと決めた (doc/picoruby_sync/plan.md 末尾、2026-12-09)。その代わり、アプリでよく使うのに
無いメソッドを自前の File に足す。AI やアプリを書く人が書く普通の Ruby (`File.read`・`File.write`・`File.foreach`) が
そのまま動くようにし、本体の `File.open(path, "r") { |f| f.read }` のような決まり文句も短くする。

## 足すもの

| メソッド | 動き (CRuby に合わせる) |
|---|---|
| `File.read(path)` | 全部読んで String を返す。無ければ今の `File.open` と同じ例外 |
| `File.binread(path)` | `File.read` と同じ (Family mruby の文字列はバイトのまま) |
| `File.write(path, data)` | 書いて (作り直して) 書いたバイト数を返す |
| `File.readlines(path)` | 行の配列 (改行を含む。CRuby の既定と同じ) |
| `File.foreach(path) { \|line\| }` | 1 行ずつ渡す。ブロックが無いときは Enumerator (mruby-enumerator が入った 3.5.0 から) |
| `File#each_line { \|line\| }`・`File#readlines`・`File#gets` | 開いた File から行で読む |

- 自前の File の Ruby のコード (lib/gems/picoruby-fmrb-filesystem/mrblib/file.rb) で、今ある `File.open`・`read`・`write`・`close` の
  上に書く。C は足さない。
- 行で読むものも、中で一度全部読む。小さな設定・セーブのファイル向け (大きなファイルを少ないメモリで 1 行ずつ読む用途は対象外)。
- 型の定義 (sig/fmrb_file.rbs、sig/io.rbs) にも足す。

## 置き換え

- fmruby-core の中の mruby のコード (flash/ のアプリ、main/ruby/default_app、lib/gems の mrblib) で、
  `File.open(..., "r") { |f| f.read }` (35 か所) と `File.open(..., "w") { |f| f.write(x) }` (19 か所) の形を置き換える
  (2026-12-09 の数え)。動きが同じになる所だけ (戻り値の使い方・例外の扱い・`::File` の書き方に注意)。
- Spinel のコード (カーネル・エディタ) は対象外 (Spinel は mruby の File を使わない)。
- family-mruby-apps のアプリ (6 か所) は置き換えない。新しいメソッドを使うと app_min_os を上げる必要があり、
  古いファームの端末で動かなくなるため。手引き (app-guide) には、次のリリースから使えると書く (リリースのとき)。

## 受け入れ条件

- 足したメソッドが sim (Retro・Modern) とネイティブ版・ブラウザ版で CRuby と同じ答えを返す (試験のアプリ、または host の試験)。
- 置き換えた所の動きが変わらない: `rake regress`、`rake regress:screens`、置き換えたアプリを使う場面 (転送・Asterism・
  設定の読み書き) が通る。
- 内蔵 RAM が増えない (`regress:size FIRMWARE_ONLY=1`)。VM プールの増えが小さい (`regress:run`)。

## 範囲外

- File・IO を mruby-io に寄せること (しないと決めた)。
- `Dir.glob` (要るようになったら File.fnmatch だけを写す形で)。
