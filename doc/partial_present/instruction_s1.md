# S1 指示書: 変わった所だけを合成して出す形の調査

> 状態: 計画済 | 更新: 2026-12-24 | 計画は plan.md。調査だけで、コードは変えない

## 読むもの

- plan.md、doc/reference/display_frame_time.md、doc/modern_resolution/report/r0b.md (1・4 章)
- doc/reference/smoothness_investigation.md、doc/scroll_lab/plan.md (present の間合いの直し)、doc/fullscreen_hires/report/h1.md 6 章
- `main/drivers/display_local/display_local_task.cpp` の `render_frame` と、present・カーソル・sprite・viewport の道、
  `display_backend.h`・`display_backend_ppa.cpp`

## 分かっていること

- パネルへ出す frame buffer は 1 枚 (`board_display_panel_framebuffer`)。前後 2 面の入れ替えではないので、
  変わった所を 2 面にそろえる必要は無い。一方、走査中の面へ直接書くので、tear の出方が変わりうる。
- 合成先の fb も 1 枚。canvas は working と committed の 2 面を持つ。
- カーソルには、16x16 だけを拡大して出す道 (`present_patch`) が既にある。
- present の写しは描いた行だけになっている。canvas ごとの「中身のある所」の表 (ink) もある。

## 調べること

1. **変わった矩形をどこで求めるか。** 描いた行の記録・ink の表・sprite の動き・Window の移動と重なりの変化・
   viewport・カーソル・解像度の切り替え・遠隔の画面の写しのそれぞれで、変わった所が今のデータから分かるか。
   取りこぼすと絵が欠けるので、取りこぼしの起きない求め方か、分からないときに全面へ戻せるかを見る。
2. **部分の合成と部分の拡大の費用。** PPA の Blend と SRM の block の入出力の制約 (位置・大きさの揃え、キャッシュの
   行、回転のある Tab5)、固定の費用、矩形の数との関係。資料は ESP-IDF の公式の文書と、checkout にある IDF の
   ソースを見る (記憶で書かない)。
3. **tear。** 小さい矩形を走査中の面に直接書くときの見え方。今の全面の書き込みと比べてどうか。
4. **今の値。** 端末での計測は親が行う。どの場面で何を測れば見込みを確かめられるかを、手順で書く。

## 触ってよい範囲

- 書くのは `doc/partial_present/report/s1.md` だけ。ソース・設定・ほかの文書は変えない。
- ビルド・sim・ネイティブ版・実機は動かさない。試しの小さいプログラムは作業用の一時領域に置く。

## 止まる条件

- plan の見立てと食い違う事実が出て、調べる意味が変わるとき。

## 作業場所と後片付け

本体の checkout を読むだけ。一時ファイルは残さない。目安は 45 分。超えそうなら、そこまでを report に書いて返す。

## report に書くこと

plan の受け入れ条件 1〜3 の内容、見立てと違った点、撤回した仮説、確認していないこと、おすすめの案とその理由。
実測でない数字には「見込み」と書き、計算の元を示す。公開してはいけない値 (アドレス・端末の名前・手元のパス) を書かない。
