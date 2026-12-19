# L1 の指示書: PSRAM を使うときに取る (plan.md の方針 1〜3)

## 前提

- 内訳と場所は doc/reference/psram_budget.md。対象は Modern (P4) だが、共有のコードは sim・ネイティブ版・ブラウザ版・Retro (S3) も通る。どれも壊さない
- 作業場所は fmruby-core の本体 checkout (develop)。コミットはファイル名を指定して、作業ごとに分ける (規約は fmruby-core/CLAUDE.md)。push しない
- 実機 (シリアル・flash・WiFi) は使わない。実機の確認は親がする

## やること

1. **Window の canvas** (main/drivers/display_local/display_local_task.cpp の canvas_alloc、590 行あたり): 画面の大きさでなく、
   求められた大きさで作業用と確定用の 2 面を取る。大きくなる経路 (UPDATE_WINDOW、全画面への切り替え、hires の切り替え、
   ウィンドウのリサイズ) をすべて洗い出し、今ある canvas_grow で取り直すことを確かめる。古いコメント (426x240) も直す。
   desktop の 2 枚は画面の大きさのままでよい
2. **JPEG のバッファ** (rd_encoder_jpeg.c、rd_http.c:551 の起動時の init): 最初のクライアントが画面を取りに来たときに取る。
   取ったら持ち続けてよい
3. **/tmp とエディタの文書** (components/fmrb_mem/fmrb_mempool.c の g_mempool_tmpfs・g_mempool_editor_doc、fmrb_mem_config.h):
   静的な配列をやめ、最初に使うとき (/tmp は最初のファイルを作るとき、エディタは文書を開くとき) に PSRAM の heap から取る。
   Retro (S3) は今のままでよい (512 KB の /tmp と、エディタの領域の扱いが Modern と同じでよければ同じにしてよい)。
   取れなかったときは、今の「容量が足りない」と同じ失敗の形で返す (/tmp は書き込みの失敗、エディタは今の開けないときの表示)

## 確認

- `rake regress` と `rake regress:screens` (画面に触るため) を流し、落ちたものだけ見る
- sim の Modern で: 小さな Window のアプリを開いて閉じる、全画面に切り替えられるアプリ (エディタの全画面ほか) で切り替える、
  hires のアプリ (fullscreen_hires) を開く。ログの Canvas alloc の大きさと、画面が崩れていないことを見る
- `FMRB_HW_TARGET=NARYAv4 FMRB_IMU=1 rake build:esp32` が通ること (焼かない)。前のビルドと選択が同じなので clean_all は要らない

## 止まる条件

- 利用者から見た動きが変わる直し方を選ぶ必要が出たとき (例: 取れないときにアプリを開けなくする、/tmp の容量を変える)
- 見立てと違う事実 (canvas_grow が無い経路がある、JPEG の初期化を遅らせると壊れる仕組みがある など)
- 範囲外の変更が要ると分かったとき
- 止まったら report に状況を書いて返す

## report (doc/psram_lazy/report/l1.md)

- 変えたこと、Window の大きさごとの確保の量 (前と後)、見立てと違った点、残件
- 終わったら build/ は残してよい (本体 checkout のため)
