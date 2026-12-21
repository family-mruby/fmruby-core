# UI の統一の指示書: 丸めの半径を 1 つに、デスクトップのタブを同じ見た目に、自前のボタンを寄せる

## 前提 (ユーザ 2026-12-21)

- 角の丸め (instruction_round_corners.md、FmrbUI 全部で半径 2) の後に「統一感が出るか」と聞かれ、残りの 3 つ
  (1 半径を 1 つに、2 デスクトップのタブ、3 自前のボタンを寄せる) を「123 もやりたい」
- タブの見た目の基準は FmrbUI#tabs (report/tabs.md): 塗らず枠線だけ、選んだタブは背が高く上辺に強調色の帯、下の線が開いて中身と
  つながる、字が濃い、ほかは低く字が薄い。焦点の印は選んだタブの字の下の強調色の 1 px の線。上の 2 角を半径 2 で丸める
  (round_corners の段で入る)

## やること

1. **半径を 1 つに**: FmrbGfx#draw_button (lib/gems/picoruby-fmrb-app/mrblib/fmrb-gfx-common.rb、既定 3) の既定を FmrbUI と同じ定数の
   半径 2 にする。定数は 1 か所 (FmrbUI と FmrbGfx のどちらからも読める所) に。引数で半径を渡しているアプリは、理由が見えないものは
   既定に寄せる (窓の角 CORNER_R=4 は窓の形なので対象外)
2. **デスクトップのタブ**: Spinel のデスクトップの 2 つのタブ (config_dialog.rb の cfg_draw_tabs、ランチャーの launcher_tabs.rb /
   launcher_draw.rb) を FmrbUI#tabs と同じ見た目にする。Spinel では FmrbUI#tabs (遅れて読むまとまり、`#:spinel-strip`) が使えないので、
   描き方を写すか、描く所だけを両方から使える形 (mruby と Spinel の両方に入るファイル) に切り出す。キー操作・当たり判定・今の動きは
   変えない (設定のダイアログの「選んでいる行が無いときの下線」は焦点の印と同じ意味なので、印の形に揃える)
3. **自前のボタンを寄せる**: fmruby-core の中のアプリ (main/ruby/default_app、main/ruby/kernel/system_desktop、flash/app) で、
   ボタンを fill_rect/draw_rect で自分で描いている所を洗い出し、FmrbUI の部品か FmrbGfx#draw_button に置き換える。
   一覧 (場所・今の形・どうしたか) を report に。置き換えると動き (当たり・押した見た目・キー) が変わるものは、見た目だけ draw_button に
   寄せて動きは残す。ゲームの画面の中の飾り (ボタンに見えない物) と、family-mruby-apps のアプリは対象外
   (apps は別リポジトリ。気になる物があれば report に並べるだけ)

## 確認

- `ruby test/fmrb_ui/run.rb`、`rake regress` (記録の差が形だけかを確かめて基準を別コミットで)、まとめて `rake regress:screens` と
  `rake regress:run` (VM・速さ。描き方を切り出したなら Spinel 側の大きさも `rake regress:size`)
- 写し: Retro と Modern で設定のダイアログのタブ、ランチャーのタブ、置き換えたアプリの主な物を前後で (拡大も)

## 止まる条件

- 仕様 (動き) が変わる置き換えしか無いもの、内蔵 RAM が増える (regress:size)、VM プールが KB 単位で増えるアプリ、範囲外の変更

## 作業の決まり

- fmruby-core の本体 checkout (develop)。push しない。`rake clean_all` はしない。実機は使わない
- コメントは ASCII、PC 固有の値を書かない。コミットはまとまり (1・2・3) ごと、ファイル名を指定
- report: report/ui_unify.md
