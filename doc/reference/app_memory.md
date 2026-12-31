# アプリのメモリ (VM プール)

> 状態: 完了 | 更新: 2026-12-21 | mruby アプリの VM プールの大きさ (機種別)、Retro 以外のページ (起動時・途中で足す・上限・`.app.toml` の `max_pages`・ブラウザ版とネイティブ版だけの `unlimited_memory`)、`large_memory`・`task_stack_kb` との関係、何が尽きると NoMemoryError になるか (総量ではなく一続きの空き)、ログでの見方、コンパイルの山の実測 (麻雀の卓)

この文書は mruby で動くユーザアプリの VM プールを扱う。GC の観測と調整は
[gc_monitoring.md](gc_monitoring.md)、内蔵 RAM (タスクのスタックなど) は
[internal_ram_budget.md](internal_ram_budget.md)。経緯と測った手順は
[ruby_asterism/report/mj5.md](../ruby_asterism/report/mj5.md) 15 章。

## 1. プールの大きさ

アプリは 1 つずつ専用のプール (estalloc。TLSF 型の割り当て器) を持つ。
mruby のヒープ、コンパイラ、`require` したファイルの中身はすべてここから取る。
表の大きさは**起動したときの大きさ**。Retro では足りなくなっても伸びない。
Modern・sim・ブラウザ版・ネイティブ版では走っている途中にページを足して
伸びる (2 章)。

| 構成 | 通常 | `large_memory = 1` | 置き場所 |
|---|---|---|---|
| Retro (S3、NARYAv3) | 532 KB (544,768 B) | 1 MB | PSRAM |
| Headless (S3、StickS3・AtomS3R) | 500 KB | 1 MB | PSRAM |
| Modern (P4: Tab5, NARYAv4) | 1 MB | 2 MB | PSRAM |
| Linux sim (64 ビット) | 1.5 MB | 3 MB | ホストのメモリ |
| ネイティブ版 (64 ビット) | 1.5 MB | 3 MB | ホストのメモリ (malloc) |
| ブラウザ版 (wasm、32 ビット) | 1 MB | 2 MB | wasm のメモリ (malloc) |

- 定義は `components/fmrb_common/include/fmrb_mem_config.h`。
- Retro の通常のプールは 2026-12-09 に 500 KB から 32 KB 広げた。mruby の gem (enum-ext・hash-ext・data・struct・
  fiber・enumerator ほか) を入れて VM が開いた直後に 7.7 KB 増え、Board Tour の実行中が 7 割を超えたため
  (doc/picoruby_sync/report/y5.md・y5b.md)。S3 のプールは全部静的なので、PSRAM のヒープの空きが 32 KB 減るだけで、
  同時に動くアプリの数と大きい方は変わらない。
- プールは起動のときに空いているものを渡し、アプリの枠が空くまで持たせる
  (枠の番号とは結び付けない。`main/app/fmrb_app.c` の `pick_user_pool`)。
- **S3 の端末 (NARYAv3・StickS3・AtomS3R)**: 通常 1 つと `large_memory` 用
  2 つ、すべて静的 (PSRAM 約 2.5 MB)。`large_memory = 1` のアプリは空いている
  大きい方を取る。それ以外は通常のプールを取り、ふさがっていれば空いている
  大きい方を取る。**同時に動くユーザアプリは 3 つまで**。3 つとも使われて
  いると「No free app slot」で断られる (ログは `No free app memory pool`)。
  通常のプールが空いていても大きい方が 2 つともふさがっていれば、
  `large_memory = 1` のアプリは断られる (ログは `No free LARGE memory pool`)。
  Asterism を使う間は転送のアプリ (`large_memory = 1`) が大きい方を 1 つ持つ
  (2026-11-07、doc/checkpoint/report/s3_board.md)。
- **Modern と sim**: プールはページの並びで、起動のときに空いているページを
  渡し、アプリが終わると返す (2 章)。大きい方 (`large_memory = 1`) は 2 つ。
  受け取り・送信・リモートシェルのどれかが有効な端末は転送のアプリが起動から
  大きい方を 1 つ持つので、もう 1 つを麻雀などが使う。3 本目はログに
  `No free LARGE memory pool` を出して起動を断られる。
- **ブラウザ版・ネイティブ版**: Modern と同じページ (2 章)。アプリの枠は 28 で、
  枠ごとに大きい方を持てる (`FMRB_PLATFORM_HOSTED`)。ページの置き場と予備は
  ホストのメモリに合わせる (2 章の終わり)。2026-12-21 (doc/rack_server N11a) まで
  はページではなく、枠ごとの決め打ちのプール (1.5 MB / 3 MB) だった。
- `large_memory = 1` を使っているアプリ: shooter, raycaster, rpg_demo,
  othello, picoruby, picorabbit, smf_player, json_probe, midi_bench, mahjong、
  転送のアプリ (transfer)。
- Linux sim とネイティブ版は 64 ビットなので、同じスクリプトがおよそ 1.5 倍の
  場所を取る (オブジェクトの頭とポインタが倍)。プールも 1.5 倍なので、**sim は
  Modern 実機とほぼ同じ厳しさになる**。ブラウザ版は 32 ビットで、プールも
  Modern と同じ (前はプールが 1.5 倍あり、実機より緩かった)。

## 2. ページ (途中で伸びる。Retro 以外)

Modern (P4)・sim・ブラウザ版・ネイティブ版は、アプリのプールを PSRAM (ほかは
ホストのメモリ) の**ページ**で配る (doc/vm_mem_pages)。ページは Modern と
ブラウザ版 1 MB、sim とネイティブ版 1.5 MB (64 ビットの分。ページの数が
どれでも同じ意味になる)。ブラウザ版・ネイティブ版で違う所は、この章の終わり。

- **起動時**: 起動のときに PSRAM から 1 つの領域 (アリーナ、9 ページ。通常の
  プールの数 + 大きい方の数 x 2) を取ってページに区切る。アプリを起こすとき、
  通常は 1 ページ、`large_memory = 1` は**続いた 2 ページ**を渡す。
  アリーナに続いた空きが無ければ PSRAM から足す
- **途中で足す**: VM が足りなくなったら空いているページを 1 枚足す。隣の
  ページでなくてよい。足すのは GC をしてもなお足りないとき
  - mruby: GC の後の 2 度目の失敗で足す (GC ができない間はすぐ)
  - Lua: 緊急の GC の後。MicroPython: GC の後 (split heap に足す)
  - BASIC・WASM: GC が無いのですぐ
- **1 回の割り当ては 1 ページまで**: 足したページは離れているので、1 つの
  割り当て (巨大な文字列・配列、`require` する大きなファイル、WASM の
  linear memory) はページ 1 枚に収まる大きさまで。それを超える 1 つの割り当ては
  起動時の続いたページの中でだけ取れる (`large_memory = 1` の 2 ページ)
- **ページの出どころ**: 空いているスロットがこの先起こすアプリの分
  (大きい方は 2 ページ) をアリーナに残せる間はアリーナから、残せなければ
  PSRAM から 1 枚取って持ち続ける (返さない。PSRAM を細切れにしないため)。
  ページの表は全部で 16 ページ (`FMRB_MEM_MAX_PAGES`) まで、**PSRAM を最後に
  2 MB 残す** (`FMRB_MEM_PSRAM_KEEP`)。どちらかに当たると足せない
- **上限**: アプリ 1 本が持てるのは既定で 6 ページ (Modern 6 MB、sim 9 MB。
  `FMRB_MEM_APP_MAX_PAGES`)。`.app.toml` の `max_pages` で変えられる (下)。
  上限に当たると、それまでと同じく NoMemoryError で終わる
- **閉じると返る**: アプリが終わる (kill を含む) と、そのアプリのページは全部
  アリーナに返り、次のアプリが使う
- ログ (`MEMPOOL:`):

  ```
  MEMPOOL: Pool 5 took pages 7-7 (1536 KB); 2 of 9 pages in use
  MEMPOOL: Pool 5 grew by page 6 (holds 6,7, 3072 KB); 3 of 9 pages in use
  MEMPOOL: Pages: took 9-9 from the heap (1536 KB at 0x...); the table has 10 pages
  MEMPOOL: Pool 5: at its limit of 3 pages
  MEMPOOL: Pool 5 gave back pages 5,6,7; 1 of 9 pages in use
  ```

  10 秒ごとの `fmrb_app:` の表の `Pages` の列と `Total` はページの合計。

### `.app.toml` の 3 つの鍵

| 鍵 | 何を決めるか | 既定 |
|---|---|---|
| `large_memory = 1` | 起動時に続いた 2 ページ (大きい方のプール、同時に 2 本まで)。1 ページを超える 1 つの割り当てが要るアプリに (Retro・ブラウザ版・ネイティブ版では大きい方のプールそのもの、1 章) | 0 (1 ページ) |
| `max_pages = N` | 途中で伸びてよいページの数の上限 (起動時のページを含む)。1〜16 に丸め、起動時のページ数 (1、`large_memory` なら 2) より小さければ起動時の数にする。丸めたらログ (`max_pages=.. clamped to ..`) | 6 |
| `task_stack_kb` | タスクの C スタック (内蔵 RAM。ページとは別)。`[16, 64]` に丸める。Sinatra を使う Web アプリは 40 (doc/rack_server) | 16 |

| `unlimited_memory = 1` | ブラウザ版・ネイティブ版だけ。ページの上限を無くす (`true` も可。`max_pages` より強い)。全体の予備 (下) かページの表の終わりに当たると NoMemoryError。ESP32 と sim は読むだけ (ログに `unlimited_memory ignored` が 1 行出る) で、上限は既定のまま | 0 |

- `max_pages` を 6 より大きくすると 1 本で多く使えるが、ほかのアプリと PSRAM を
  分け合う。PSRAM を 2 MB 残す決まりと 16 ページの表の大きさは超えない
- Retro は `max_pages` を読むだけで何もしない (ログに `max_pages=.. ignored` が
  1 行出る)
- `unlimited_memory` は、ブラウザ・ネイティブ専用のアプリのためのもの。ESP32 の
  端末で動かすアプリには書かない (書いても既定の 6 ページで止まる)
- checkpoint の像の `.app.toml` には、起動時に `max_pages` があればそれを、
  `unlimited_memory` ならそれを書く

### ブラウザ版・ネイティブ版 (doc/rack_server N11a)

| | ブラウザ版 | ネイティブ版 |
|---|---|---|
| ページ | 1 MB | 1.5 MB |
| 置き場 (アリーナ) | 9 ページ (9 MB) を最初のアプリの起動のときに wasm のヒープから | 9 ページ (13.5 MB) を同じく malloc から |
| 足すページ | malloc から 1 枚ずつ (持ち続ける) | 同じ |
| ページの表 | 1,024 ページ (1 GB) | 1,024 ページ (1.5 GB) |
| 全体の予備 | wasm のメモリの最大 (1 GB) から 128 MB を残す。「まだ伸ばせる分 + ヒープの空き」で見る | 空いているメモリ (`/proc/meminfo` の MemAvailable) から、全体の 1/8 (最大 512 MB) を残す |

- 既定の上限 (6 ページ)・`max_pages`・`large_memory` の意味は Modern と同じ
- アプリの枠が 28 あり枠ごとに大きい方を持てるので、置き場はすべてのプールの
  分ではなく Modern と同じ 9 ページ。起動の分を残す決まりで、途中で足すページは
  ほぼヒープから取る
- 予備か表に当たると、ログに `Pages: the host has .. KB to spare, ..` か
  `Pages: .. more would pass the limit of 1024` が出て、アプリは NoMemoryError に
  なる。wasm はメモリが尽きるとページごと落ちるので、上限無しのアプリもここで止める

スレッドなしの wasm (`edge/`。起動する PNG・書き出した HTML) は、ブラウザ版と同じページの作りで、
wasm のメモリの最大が 100 MB、全体の予備が 16 MB。メモリの配置の実測と図は
[freertos_fiber.html](freertos_fiber.html)。

## 3. 何が尽きると NoMemoryError になるか

**割り当てが失敗するのは、空きの合計が足りないときではなく、頼んだ大きさの
一続きの空きが 1 つも無いとき**である。

- アプリの起動では、まず本体の `.app.rb` をプールの中でコンパイルする。
  その山 (一時に使う最大量) はソースの大きさの十数倍から二十数倍になる
  (4 章)。山がプールの端近くまで届くと、コンパイルのあとに残るのは、
  生き残った命令列のあいだの細かい隙間だけになる。
- そのあと `require` が次のファイルを丸ごと読む。ファイルの大きさの一続きの
  ブロックが要る。空きの合計が 900 KB あっても、一番大きい隙間が
  ファイルより小さければ失敗する。
- 本体のファイルにコメントを足しても山はほとんど増えない (命令列にならない)。
  メソッドを足すと増える。「コメントなら動くのにメソッドだと落ちる」はこれ。
- `File#read` は 2026-10-16 から、読んだ中身を直接 String に入れる。前は
  一時バッファと String の 2 つを同時に取っていて、同じ大きさの一続きの
  ブロックが 2 つ要った。

## 4. 実測 (麻雀の卓、2026-10-16)

本体 `mahjong.app.rb` 57,156 B (require するファイル 31,836 B + 23,733 B +
8,871 B)。数字は 5 章のログ行から採った。

| 本体 | 32 ビット (ブラウザ版の core) の山 | 64 ビット (Linux sim) の山 |
|---|---|---|
| 57,156 B (今) | 986,312 B | 1,457,936 B |
| 59,013 B (+1.9 KB、落ちた形) | 1,011,224 B | 1,493,296 B |
| 59,218 B (+2 KB) | 1,035,232 B | 1,526,944 B |
| 61,280 B (+4 KB) | 1,085,696 B | 1.5 MB を超える (コンパイルで尽きる) |
| 65,404 B (+8 KB) | 1,183,344 B | 1,736,184 B |

- 山は本体 1 B あたり 32 ビットで約 24 B、64 ビットで約 33 B 増える
  (メソッドを足したとき)。VM の起動分を含めた全体ではソースの 17 倍
  (32 ビット) と 25 倍 (64 ビット)。
- 今の形で Modern の通常プール (1 MB) に入れると、山は 94% になる。
  sim の通常プール (1.5 MB) では 93%。どちらも、あと 2 KB で起動できなくなる
  所にいた。
- 落ちた形の sim の様子: コンパイル直後の使用 573 KB、空き 999 KB、一番大きい
  空き 57.5 KB。`mahjong_xl.rb` の 31,837 B を 1 つ取ると一番大きい空きが
  29.9 KB になり、2 つ目 (前の `File#read` の String) が取れずに
  NoMemoryError になった。
- 動いている間の使用は 64 ビットで 0.81-0.83 MB (sim の `FmrbApp.ps`)。
  山はコンパイルのときで、そのあとは越えない。

麻雀の卓は `large_memory = 1` にした。山は Modern 実機で 2 MB の 47%
(本体 57 KB)、64 KB の上限 (6 章) まで増やしても 58%。

## 5. ログでの見方

アプリを起動するたびに、コンパイルのあとに 1 行出る:

```
fmrb_app: [Mahjong] VM pool after compile: total=1572864 used=567064 free=1005064 largest_free=93240 peak=1457936 frag=535
```

- `peak` は VM を作ってからの最大の使用量 (ブロックの頭を含む)。起動直後は
  コンパイルの山そのもの。
- `largest_free` は一番大きい一続きの空き。これがこの先の大きな割り当て
  (`require`、大きな String や Array) の上限になる。

NoMemoryError で終わったときは、その時点の様子と、失敗した割り当ての
大きさを出す:

```
fmrb_app: [Mahjong] VM pool at NoMemoryError: total=1572864 used=626856 free=945272 largest_free=29872 peak=1493296 frag=357 failed_request=31837 fails=2
```

- `failed_request` が `largest_free` より大きく、`free` は十分ある、なら
  断片化。`free` 自体が小さいなら満杯。
- `fails=2` は mruby が GC をかけて 1 回やり直した分を含む。
- コンパイルの途中で尽きたときは `VM pool at compile failure` の行と、
  画面に「Out of memory while compiling. Set large_memory = 1」が出る。

デバッグモードの 10 秒ごとの表 (`--- VM Pools ---`) にも `Peak` と
`Largest` の列がある。

これらの数は estalloc が割り当てと解放のたびに数えている
(`lib/upstream/patch/picoruby-mruby/lib/estalloc/estalloc.c` の `used_now` / `peak` /
`last_fail`。プールの頭に 16 B。一番大きい空きは聞かれたときにプールを
歩いて数える)。

## 6. ほかの上限

- **本体の `.app.rb` は 64 KB まで** (`MAX_SCRIPT_FILE_SIZE`、
  `main/app/fmrb_app.c`)。読んだソースは SYSTEM プール (500 KB、ドライバ類と
  共有) に置かれ、アプリが終わるまで持たれる。`require` するファイルに
  この上限は無い (アプリのプールに読む)。麻雀の卓の本体はあと 8.4 KB で
  ここに当たる。大きくなるアプリは、プールより先にこちらに当たるので、
  メソッドを `require` するファイルに分ける。
- タスクの C スタックは `task_stack_kb` (既定 16、`[16, 64]` に丸める)。
  内蔵 RAM から取るので、プールとは別の話 (internal_ram_budget.md)。
  増やす前に、減らし方は [stack_saving.md](stack_saving.md)。

## 7. アプリを書く人へ

- 起動で NoMemoryError になったら、まず 5 章の 2 行を見る。
- 本体が大きいアプリ (目安: 32 ビットで山が通常プールの 7 割を超える。
  Modern なら本体 40 KB 前後から) は `large_memory = 1`。ただし同時に 2 本
  (Modern・sim・S3。転送のアプリが動いている端末では、そのうち 1 つを
  転送のアプリが持つ)。
- 本体を増やすより、`require` するファイルに分ける方が山が低い
  (ファイルごとにコンパイルし、終わった分の一時領域は返る)。
- ブラウザ版だけで確認しない (1 章)。sim か実機でも起動する。
