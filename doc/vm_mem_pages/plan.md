# アプリの VM のメモリを 1 MB のページで配り、走っている途中でも足す

> 状態: 進行中 | 更新: 2026-12-19 | P1・P2・P3 済 (sim、Modern はビルドまで)。 Modern のアプリのプール (1 MB / 2 MB の決め打ち) を、PSRAM の 1 MB のページを配る簡単な割り当てに置き換え、足りなくなったら途中でもページを足す

## 目的

Modern (P4) は PSRAM が 32 MB あるのに、ユーザのアプリの VM は 1 MB (large_memory で 2 MB) で頭打ちになる。
本物の rack や Sinatra (fmruby-web の R0 の目安で 32 ビットに直して 2.5〜3.5 MB、読み込みの途中はその上) のような
大きめの Ruby が、端末で動かない。プールの大きさを決め打ちから「要るだけ」に変える (2026-12-19、ユーザ
「全部で 32 MB あるのだから」「メモリプールの簡易 malloc アルゴリズムを作る感じ」「途中で足すのも最初から考えたい」)。

## 今の仕組み (2026-12-19 に読んだもの)

- components/fmrb_common/include/fmrb_mem_config.h: アプリ 1 本に 1 プール。Modern は普通 1 MB・大きい方 2 MB、
  sim は 1.5 MB・3 MB (64 ビットで 2 倍)、Retro は 532 KB・1 MB (すべて静的)
- components/fmrb_mem/fmrb_mempool.c: 初めの 3 つ (大きい方は 1 つ) は静的、残りは最初に要ったときに PSRAM から取り、
  返さずに持ち続ける (返すと PSRAM が細切れになるため)
- main/app/fmrb_app.c の pick_user_pool: アプリを起こすときにプールを選ぶ。`.app.toml` の large_memory で大きい方
- プールの中の割り当ては VM の種類で 2 通り
  - **estalloc** (picoruby-machine の割り当て。1 つの連続の領域だけを扱う、24 ビットの番地で 16 MB まで):
    mruby の VM (lib/upstream/patch/picoruby-machine/src/mruby/alloc.c の allocf) と Spinel のアプリ
    (main/app/fmrb_app_spawner.c、閾値をプールの 1/32 から決める)
  - **TLSF** (components/fmrb_mem/fmrb_alloc.c のハンドル): Lua・BASIC・MicroPython・WASM。TLSF は
    `tlsf_add_pool` で後から離れた塊を足せる (今は使っていない)
- プールの大きさを見ている所: boot.c、fmrb_app.c、fmrb_app_task.c、fmrb_app_spawner.c、fmrb_app_checkpoint.c
  (pool_peak、large の判定)、fmrb_app_pool.c (10 秒ごとの表示)、fmrb_lua.c、fmrb_mp.c、editor_core.c、tmpfs

## 方針

1. **ページの割り当て**: 起動時に PSRAM から 1 つの領域 (アリーナ) を取り、1 MB のページに区切る。ページごとに
   使用中かを 1 ビットで持つ (16 ページなら 16 ビット。内蔵 RAM はほぼ使わない)。
   - アプリを起こすとき: 続いて空いている N ページを前から探して渡す (first-fit)
   - アプリが終わったとき: そのアプリのページを全部返す (PSRAM には返さない。アリーナの中で使い回すので細切れにならない)
2. **途中で足す**: VM が足りなくなったら、空いているページを 1 つ取って足す。隣のページでなくてよい
   - TLSF の VM: `tlsf_add_pool` で足す
   - estalloc の VM: estalloc は 1 つの領域しか扱えない。次のどちらかを P1 で決める
     - (a) ページごとに estalloc を 1 つ作り、その上に「どの estalloc から取るか・番地からどのページの物か」を引く薄い層を置く
       (free と realloc はページの表から持ち主を引く。ページをまたぐ realloc は取り直して写す)。estalloc の中は変えない
     - (b) estalloc に「離れた領域を足す」機能を入れる (lib/upstream/patch の estalloc の patch に足す)
   - 1 回の割り当ては 1 ページ (1 MB 弱) に収まる必要がある。それを超える 1 つの割り当て (巨大な文字列・配列) は、
     起動時の連続の N ページの中でだけ取れる
   - いつ足すか: 割り当てが失敗したとき、すぐ足すと GC をせずに増え続ける。「GC をしてもなお足りないとき」に足す
     (mruby の allocf は失敗すると GC してもう一度呼ぶ。その 2 度目で足す、など)。仕組みは P2 で決める
3. **上限**: アプリ 1 本のページの上限と、アリーナ全体の大きさを決める。1 本が PSRAM を食い尽くして他が起きられない、
   を防ぐ
4. **対象**: Modern と sim (と、同じ仕組みを使うならネイティブ版・ブラウザ版)。**Retro (S3) は今のまま** (PSRAM 8 MB で、
   静的なプールで足りている)
5. **内蔵 RAM を増やさない**。ページの表・アプリごとのページの一覧は PSRAM か、数語で済む静的な変数に置く

## 決定 (2026-12-19)

- **estalloc は (b)**: estalloc に離れた領域を足す機能を入れる (lib/upstream/patch の estalloc.c、+71/-9 行。呼ぶ側は変えない)。
  (a) は割り当てが 12〜17% 遅く、断る回数も多かった (report/p1.md 5 章)
- **Modern の取り方** (ユーザ): 「細切れに備えて、最初に取るページ数を増やしつつ、それでも足りない場合は動的に取る」。
  起動時に今の静的なプール (5 MB) より多めの連続したページを取り、足りなくなったらページを 1 枚ずつ PSRAM から取って持ち続ける。
  (b) でページが離れていてもよいので、後から取ったページも普通・大きい方・途中で足す分のどれにも使える。起動時のページ数は P2 で
  PSRAM の残りを測って案を出す
- **P2 の既定** (ユーザ、2026-12-19): アプリ 1 本の上限 6 ページ (Modern 6 MB)、Modern の起動時のアリーナ 9 ページ (9 MB)、
  PSRAM を最後に 2 MB 残す。Spinel の途中で足す仕組みは入れたまま、ユーザの Spinel のアプリができたときに確かめる
- sim は P1 でページに置き換え済み (1.5 MB のページ、9 ページ)

## スコープ

- 段:
  - **P1**: ページの割り当てを作り、Modern と sim のアプリのプールをそれに置き換える。起動時に渡すページ数は
    今と同じ (普通 1 ページ・large_memory は 2 ページ。sim は 64 ビットの分を足す)。**動きは今と同じ**。
    estalloc の (a)/(b) を試して決める
  - **P2**: estalloc の VM (mruby・Spinel) で、途中でページを足す。GC との順番、表示 (10 秒ごとの fmrb_app:、ps)、
    checkpoint の pool_peak などを、ページの合計で見るように直す
  - **P3**: TLSF の VM (Lua・BASIC・MicroPython・WASM) で、途中でページを足す (済、report/p3.md。
    Lua は緊急の GC の後、MicroPython は split heap で GC の後。WASM の linear memory は 1 ページまで)
  - **P4**: 上限の決め、regress:run の基準、文書 (reference と、.app.toml の書き方)。sim で 6 MB ほど使う Ruby
    (本物の rack・Sinatra を読むもの、fmruby-web の R5 とつなぐ) が動くことを確かめる
- 対象外: Retro の静的なプール、システムのプール (SYSTEM・KERNEL・SYSTEM_APP など)、エディタの文書・tmpfs の領域、
  走っている途中でページを返すこと (空いたページを外す。`tlsf_remove_pool` は中がすべて空いているときだけ使える)。要れば後で

## 受け入れ条件

- `rake regress` が通り、`regress:run` の各アプリの VM の量が今と同じ (P1)
- sim (Modern) で、1 ページを超えて使う Ruby のアプリが、途中でページを足しながら動き、終わったらページが戻る (P2)。
  ログにページを足した・返したことが出る
- Lua・MicroPython などでも同じ (P3)
- 内蔵 RAM が増えない (`regress:size`)。Retro の大きさとプールは変わらない
- 実機 (Tab5 か P4-Nano) で、大きめのアプリが動く (ユーザが戻ってから。2026-12-21 夜以降)

## P4 の決定 (2026-12-20 ユーザ)

- `.app.toml` に **上限だけ** `max_pages = N` で書ける。書かなければ今の既定 (6 ページ)。large_memory はそのまま (起動時 2 ページ)。
  既存のアプリは何も変わらない
- Web アプリ (`rack =`) のタスクのスタックの既定は変えない (Sinatra を使うなら toml に `task_stack_kb = 40` を書く。doc/rack_server)

## 未確定事項

- アリーナの大きさ (例: 16 MB。tmpfs 8 MB・エディタの文書 1 MB・システムの分・画面などを引いた残りから)
- ページの大きさ (1 MB で決め打ちか、ビルドの設定にするか)
- estalloc の (a)/(b) (P1 で試して決める)
- ブラウザ版・ネイティブ版も同じ仕組みにするか (メモリが限りでないので、今は各スロットに大きい方を持てる)
