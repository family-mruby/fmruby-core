# system_desktop.app.rb を受け持ちごとに分ける

> 状態: 完了 | 更新: 2026-12-19 | system_desktop.app.rb (2,867 行) と launcher.rb (2,227 行) を、クラス・module を開き直す形で分けた (D1・D2)

## 目的

fmruby-core/CLAUDE.md の決まり「1 ファイルが 1,500 行を超えたら分けるかどうかを計画に上げる」に当たる。
system_desktop.app.rb は 2,867 行 (S3 で丸い枠の描き方が約 90 行増えた)。ユーザが分けると決めた (2026-12-19)。

## 方針

- **動きを変えない整理** (refactor)。描画の記録・sim の画面・VM の量が前と同じであること
- 既に system_desktop/ の下に受け持ちごとのファイル (launcher.rb・file_manager.rb・config_dialog.rb など) があり、
  ビルドがまとめて *_combined.rb を作る。同じ形で増やす (置き方・読み込みの順はビルドの決まりに従う)
- 分け方は読んで決める (重なりを数える道具では決めない)。例: 丸い枠と合成の領域 (draw_panel_frame・round_panel_regions・
  point_on_other_panel? など)、メニューバーとメニュー、通知、起動とアプリの起こし方、入力の振り分け
- Spinel のデスクトップ (Retro・Modern の標準) と mruby のデスクトップ (ネイティブ版) の両方で同じに動くこと。
  Spinel は ivar の並びが親子で食い違うと黙って壊れる (doc/spinel_aot/reports/editor_ivar_layout_bug.md)。
  ivar を足さない・消さない・順を変えない
- 分けた後の system_desktop.app.rb は 1,500 行を目安に下回る

## 決定: 分けたファイルはクラスを開き直す (2026-12-19 ユーザ)

D1 で既存の mixin と同じ形 (module + include) で分けると、Spinel の生成物が増えた。
Spinel は module ごとに、その module の method が触る ivar 1 つにつき file-scope の slot を出し、
module ごとの scan・inspect の code も出すためで、sim の .o で text +17 KB・bss +1.4 KB だった
(report/d1.md)。そこで、本体から分けた部分は module にせず、ファイルの中で
`class SystemDesktopApp < FmrbApp` を開き直す形にする。費用はほぼ 0。

- 分けたファイルは本体より前に連結されるので、Spinel の構造体で SystemDesktopApp 自身の field の順が変わる。
  上の「ivar の順を変えない」は、**FmrbApp から受け継ぐ先頭・field の集合と型・構造体の大きさを変えない**
  に緩める。SystemDesktopApp には子のクラスが無いので、親子の食い違い
  (editor_ivar_layout_bug.md) の道筋は無い
- 開き直すファイルは本体より先に読まれるので、そこで定義する定数は本体の定数を使えない
  (本体の定数から計算するものは本体に残す)。method の中からは本体の定数を素の名前で呼べる

## 受け入れ条件

- `rake regress` が通り、描画の記録の基準が変わらない
- `rake regress:run` が通り、デスクトップの VM が KB 単位で増えない (refactor で KB を増やさない決まり)
- `rake regress:screens` が通る (sim の Retro・Modern・ネイティブ版・ブラウザ版が上がり、エディタが 1 打鍵できる)
- 分けた後の各ファイルの行数と受け持ちを report に書く

## 対象外

- launcher.rb (2,227 行) も 1,500 行を超えている。D1 では分けず、D2 で LauncherMixin を開き直す形で 6 ファイルに分けた (ユーザ決定、report/d2.md)
