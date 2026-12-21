# D1 の指示書: P4 の表示の消去を PPA、present の写しを DMA に

## 前提

- plan.md の「決まったこと」と D1、report/p0.md の消去と写しの数と、on_update の上乗せの原因の節。
  P0 の一時的な計装の差分は、親が場所を渡す (測りに使ってよい、コミットしない)
- P4 では、アプリと表示 (display_local) が同じコア 1 で動く。表示の消去 (426x240 で 3.9 ms) と present の写し (6.7 ms) の
  CPU の時間が、そのままアプリを止めている

## やること

1. 全体の消去 (fill / clear) を PPA の塗りにする (P4 の display_local)。待つ間は CPU を手放す (セマフォ・割り込みで待つ)
2. present の写しを DMA (2D-DMA か async memcpy、P0 で測った形) にし、終わるまで CPU を手放す。写しの終わる前に
   次のこまの描画が描く先を壊さないこと (ダブルバッファの約束を読み、守る)
3. 部分の消去 (矩形の塗り) にも効くなら、大きい矩形だけ PPA に (小さい矩形は CPU の方が速い。境を測って決める)
4. ほかの機種 (Tab5・CoreP4X・Linux・wasm・Retro) は変えない。P4 の中で使えないときは今の CPU の道

## 受け入れ条件

- P4-Nano で、P0 の試験のアプリ (line_batch_probe) の on_update の上乗せが 1〜2 ms 程度になる (P0 は約 11 ms)。
  426x240 と 640x360 の両方で、消去と写しの CPU の時間を P0 の表と並べて report に
- 画面が壊れない: 描画の記録 (`rake regress`)、P4-Nano で `regress:boot` と、実機の画面の取り込み (tab5_screenshot、
  board "naryav4") でデスクトップ・エディタ・動きのあるゲーム 1 本がちらつき・欠けなく出る
- 内蔵 RAM を増やさない (`regress:boot` の基準のまま)

## 止まる条件

- 見た目が変わる・ちらつく直し方しか無いと分かったとき
- 表示のダブルバッファの約束を変える必要が出たとき (ほかの機種に及ぶなら)

## 作業の決まり

- 本体 checkout の develop。build/ は今 NARYAv4 用。push しない。並んで別のサブが worktree で StopWatch (ESP32-S3) を
  作っている。その worktree と StopWatch の USB のポートには触らない
- 実機は P4-Nano (busid と IP は親が渡す)。焼くのは rake の CLI と app_sync。/home は残す。終わったら電源を切る
- コメントは ASCII、PC 固有の値をコミットと文書に書かない。コミットはファイル名を指定し、規約どおり
- report/d1.md (経過・数・撤回した仮説・残件)
