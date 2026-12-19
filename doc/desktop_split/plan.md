# system_desktop.app.rb を受け持ちごとに分ける

> 状態: 進行中 | 更新: 2026-12-19 | 2,867 行の system_desktop.app.rb を、動きを変えずに system_desktop/ の下のファイルへ分ける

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

## 受け入れ条件

- `rake regress` が通り、描画の記録の基準が変わらない
- `rake regress:run` が通り、デスクトップの VM が KB 単位で増えない (refactor で KB を増やさない決まり)
- `rake regress:screens` が通る (sim の Retro・Modern・ネイティブ版・ブラウザ版が上がり、エディタが 1 打鍵できる)
- 分けた後の各ファイルの行数と受け持ちを report に書く

## 対象外

- launcher.rb (2,227 行) も 1,500 行を超えている。今回は分けない。分けるかの判断材料 (受け持ちの見立て) だけ report に書く
