# P4 の指示書: .app.toml の max_pages と文書

## 前提

- plan.md (P4 の決定): `.app.toml` に `max_pages = N` (アプリ 1 本が途中で伸びてよいページの数の上限)。書かなければ今の既定 (6)。
  large_memory (起動時 2 ページ) はそのまま。既存のアプリの動きは変えない
- ページの仕組みは report/p1〜p3 (fmrb_mempage.c、fmrb_mempool.c、main/app/fmrb_app_grow.c)。PSRAM を 2 MB 残す決まりはそのまま効く
- toml の読み方は main/app/fmrb_app_spawner.c (task_stack_kb の読み方と丸め方が手本)

## やること

1. `max_pages` を読み、そのアプリのプールの上限にする。範囲は 1〜(アリーナと heap から取れる最大、今の MAX_PAGES) に丸め、丸めたらログに出す。
   起動時のページ数 (1 か、large_memory なら 2) より小さい値は起動時の数にする。ページで伸びないビルド (Retro・ネイティブ版・ブラウザ版の
   決め打ちのプール) では読むだけで何もしない (ログに 1 行)
2. 試験: sim の Modern で、page_grow (flash/app/test) の toml に `max_pages = 3` を付けた写し (試験用の名前で flash/app/test に置く) が、
   3 ページで止まって NoMemory 系で終わること、既定の page_grow は今までどおり 6 まで行くこと
3. 文書: doc/reference/app_memory.md に、Modern のページの仕組み (起動時・途中で足す・上限・PSRAM を残す決まり・閉じると返る) と
   `.app.toml` の `max_pages`・`large_memory`・`task_stack_kb` の関係を書く。.app.toml の項目の一覧がほかにあればそこにも 1 行。
   plan.md の状態行は親が直す

## 確認

- `rake regress`。`rake regress:size` (内蔵 RAM ±0)。`FMRB_HW_TARGET=NARYAv4 FMRB_IMU=1 rake build:esp32` (焼かない)
- regress:run の基準は更新しない (基準の Transfer の +616 B は前から。人が確かめてから)

## 止まる条件

- 既存のアプリの動きが変わる必要が出たとき、内蔵 RAM が増えるとき、範囲外の変更が要るとき。report (report/p4.md) に書いて返す

## 作業の決まり

- fmruby-core の本体 checkout (develop)。ファイル名を指定してコミット、規約どおり。push しない。`rake clean_all` はしない
- コメントは ASCII だけ。PC 固有の値を書かない。実機は使わない
- report (report/p4.md): 変えたこと、試験の結果、見立てと違った点、残件
