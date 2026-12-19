# P4-Nano (NARYAv4) の PSRAM 32 MiB の内訳

> 2026-12-19 調べ。下の表は doc/psram_lazy の前の値。後: /tmp・エディタの文書は使うときに heap から、JPEG は最初の接続で、Window は大きさの分だけ。起動直後の free 12.6 → 15.8 MB。コードの定数と実機のブートログ (M1 行・Canvas alloc の行) の突き合わせ。/tmp 2 MB にした後のファーム

## 前提

- XIP は切れている (CONFIG_SPIRAM_XIP_FROM_PSRAM 無し)。flash の text/rodata は PSRAM に載らない
- malloc は PSRAM に流れない (SPIRAM_USE_CAPS_ALLOC)。PSRAM の heap を使うのは MALLOC_CAP_SPIRAM を明示した確保と PSRAM に置くタスクスタックだけ。
  NimBLE (INTERNAL) と esp_hosted (mempool off) は PSRAM を使わない
- 起動時の M1 の段の名前と、実際に確保したものはずれる (描画の側が非同期で確保するため)。
  「ble_nimble_port の -1.97 MB」は desktop の canvas、「spawn:GPIO Viewer の -700 KB」はリモートデスクトップの JPEG、「spawn:MML の -920 KB」は GPIO Viewer の Window の canvas

## 内訳 (合計 32 MiB = 33,554,432)

| 項目 | バイト | 場所 |
|---|---|---|
| 静的: アプリのページの領域 (1 MB x 9) | 9,437,184 | components/fmrb_mem/fmrb_mempool.c、fmrb_mem_config.h |
| 静的: /tmp | 2,097,152 | 同上 |
| 静的: system_app (desktop の VM) | 1,048,576 | 同上 |
| 静的: editor_doc (エディタの文書) | 1,048,576 | 同上 |
| 静的: overlay・system・kernel 各 500 KB | 1,536,000 | 同上。kernel の最大は 132 KB |
| 静的: log・clipboard ほか小物 | 572,456 | |
| HDMI の走査バッファ 1280x720 RGB888 | 2,764,800 | main/drivers/display_local/board/naryav4/lgfx_naryav4.hpp (640x360 を 2 倍) |
| 画面の framebuffer 640x360 RGB565 | 460,800 | display_local_task.cpp (INIT_DISPLAY) |
| desktop の canvas 2 枚 (前面・背景) | 約 1,846,080 | display_local_task.cpp の canvas_alloc。1 枚 = 作業用 + 確定用の 2 面 |
| リモートデスクトップの JPEG | 691,200 | rd_encoder_jpeg.c、rd_http.c (起動時に確保) |
| アプリの Window の canvas | 1 枚 921,600 | canvas_alloc。Window の大きさにかかわらず画面の大きさで 2 面 |
| 小物 (littlefs・host_task・kanji ほか) | 約 150,000 | |
| **残り (起動後の空き)** | 約 9.8 MB (/tmp 8 MB のとき 5.6 MB → 2 MB で 12.6 MB の測りから、Window の無い状態) | |

## heap に入る量

起動ログ `esp_psram: Adding pool of 17396K` = 32 MiB - 静的 15,739,944。取りこぼしは無い
(3.6.0 の起動ログの 15361K は、そのビルドの静的 (/tmp 8 MB ほか) が大きかったため)。

## 削る候補

1. Window の canvas を Window の大きさで取る (拡大の canvas_grow はある)。小さな Window 1 枚で約 0.7 MB
2. ページの領域 9 MB を減らし、足りない分は途中で取る (仕組みはある)
3. JPEG を最初のクライアントが来るまで取らない。0.69 MB
4. /tmp・エディタの文書を使うときに取る。最大 3 MB
5. HDMI の走査バッファ。LT8912B は RGB888 だけ、720p 未満は 2 倍の整数倍にならず危険度が高い。最大約 1.7 MB
