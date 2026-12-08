# Y4a の報告: 実機を使わない測定と、判断の材料 (2026-12-08)

> 状態: 完了 | 更新: 2026-12-08 | develop (9c536917) と branch (691abbcd) を同じ条件で測った。VM の基礎は sim で +56 KB (ほぼ GC のページ 1 枚の段差)、アプリごとにさらに Prism 2 の構文木が残る (ソースの 4〜10 倍)。flash は全機種 +200〜213 KB で STICKS3・ATOMS3R の空きは 2.6〜2.9%。JSON.parse は 43 ms → 1 ms。Task の中の Fiber の 3 つの再現は直っている。regress:full は run (基準より増えた) と checkpoint の 1 場面 (再現せず) が落ちた。判断の要るもの 7 つ (8 章)

指示は ../instruction_y4a.md。直前の段は y3.md。

## 0. まとめ

| 項目 | 結果 |
|---|---|
| VM プール (1 章) | mruby の VM は開いた直後で +56 KB (sim、64 ビット)。うち約 41 KB は GC のヒープのページ 1 枚 (生きているオブジェクトが +234 個増え、1024 個のページの境を越えた)。さらに、アプリの本体の構文木 (Prism 2 の arena) がアプリの終わりまで残る。Kamon で約 69 KB、FlappyDemo で約 105 KB |
| flash (2 章) | app の像は全機種 +200〜213 KB。libmruby.a +176〜179 KB (コンパイラ +64 KB、mruby 本体 +84 KB、gem の mrblib +33 KB、新しい gem +8 KB)、libmain.a +24〜25 KB。内蔵 RAM は全機種 develop より 456〜464 B 少ない |
| STICKS3・ATOMS3R の区画の空き | develop 6.1%・6.4% → branch 2.6%・2.9% |
| 時間の区切りの自給 (3 章) | ネイティブ版は前と同じ (超過は最大 3〜4 ms)。ブラウザ版は最大 52 ms → 56〜58 ms (超過 2 ms → 6〜8 ms)。50 ms のタイムスライスに対して小さい |
| Task の中の Fiber (4 章) | 3 つの再現はどれも新しい mruby (f601369b9) で正しく動く。ASan でも不正な free は出ない |
| JSON.parse (5.4) | 約 10 KB (日本語入り): sim 43 ms → 1 ms、ネイティブ版 42 ms → 1 ms、ブラウザ版 74 ms → 2 ms |
| regress:full (6 章) | run (VM プールの増え、基準は更新していない) と checkpoint の 1 場面 (1 回だけの遅れ、流し直して ok) が落ちた。ほかは ok |
| 直したもの | なし (道具・本体とも)。基準 (size・run・screens) も更新していない |

## 1. アプリごとの VM プール

### 1.1 regress:run (develop と branch)

`rake regress:run` を両方で流した (Retro は NARYAv3、Modern は TAB5 の sim。数字は控えの前に GC をかけた後の使用量、B)。
develop は基準の幅に収まり ok、branch は基準より増えて FAIL (基準は更新していない)。

Modern:

| 場面 | アプリ | develop | branch | 差 |
|---|---|---:|---:|---:|
| idle | fmrb_kernel (Spinel) | 152,272 | 152,424 | +152 |
| idle | system_desktop (mruby) | 830,264 | 884,072 | +53,808 |
| idle | Services | 532,448 | 541,344 | +8,896 |
| running | Kamon | 507,944 | 631,472 | +123,528 |
| running | MML | 501,776 | 591,440 | +89,664 |
| running | StackChan Remote | 485,752 | 558,840 | +73,088 |
| running | Spinel Hello | 431,504 | 494,144 | +62,640 |
| running_langs | Lua・Python・TinyGo | 63,040・262,144・0 | 同じ | 0 |
| running_tools | FM-Editor (Spinel) | 220,400 | 220,400 | 0 |
| running_tools | FlappyDemo | 536,752 | 696,240 | +159,488 |
| running_transfer | Transfer | 754,160 | 815,192 | +61,032 |
| closed | system_desktop | 830,168 | 884,072 | +53,904 |

Retro は mruby のアプリが Modern と同じ数字 (Kamon +123,576、MML +89,664、StackChan +73,088、FlappyDemo +159,488、Transfer +60,968)。
Retro のデスクトップ・カーネル・エディタは Spinel で、差は 0〜400 B。

コンパイル直後 (ログの「VM pool after compile」、used / peak):

| アプリ | develop | branch | 差 |
|---|---|---|---|
| Kamon | 443,840 / 575,840 | 610,832 / 634,816 | +166,992 / +58,976 |
| MML | 442,160 / 546,304 | 575,272 / 591,720 | +133,112 / +45,416 |
| StackChan Remote | 432,320 / 516,888 | 549,144 / 569,072 | +116,824 / +52,184 |
| Spinel Hello | 421,288 / 444,648 | 486,560 / 503,304 | +65,272 / +58,656 |
| FlappyDemo | 475,040 / 669,416 | 678,160 / 701,088 | +203,120 / +31,672 |

develop はコンパイルの終わりに peak から 100 KB 前後を返していたが、branch はほとんど返さない (2 つ目の原因、1.3)。

### 1.2 約 94 KB の内訳

y2a の eval_free (mem_used 457 KB → 551 KB) の差は、次の 2 つの和だった。どちらも Spinel のプログラム (カーネル・エディタ・
Retro のデスクトップ) には無く、mruby の VM ごとに付く。

| 部分 | 大きさ (sim、64 ビット) | 中身 |
|---|---|---|
| (a) VM を開いた直後 | +56 KB (develop 411〜413 KB → branch 467〜469 KB) | 下の表 |
| (b) アプリの本体の構文木 | ソースの 4〜10 倍 (eval_free.app.rb で約 38 KB) | 1.3 |

測り方: fmrb_app.c の VM を作った直後に VM プールの使用量を 1 行出す行を一時的に足し (測った後に戻した)、
小さい試験のアプリを sim で起動した。さらに、gem の初期化の各 gem の後に完全な GC をかけて使用量を出す行を、
生成された gem_init.c に一時的に足して libmruby を作り直した (develop と branch の両方。測った後に元の gem_init.c で作り直した)。

(a) の内訳 (sim、Retro の構成、試験のアプリの VM):

| 内訳 | 差 | 根拠 |
|---|---:|---|
| GC のヒープのページ 1 枚 | 約 +41,000 | 生きているオブジェクトが 3,953 → 4,187 (+234: Proc +159、Env +60、クラス +11、特異クラス +11、iclass +4)。develop は 4 ページ目の空きが 143 個しか無く、branch は 5 ページ目を取った。sim の profile (MRB_BASELINE_PROFILE) はページが 1024 個 (約 41 KB) |
| mruby 本体の起動 (gem の前) | +712 | 88,104 → 88,816。mrb_state の増え (+568 B、sim) を含む |
| picoruby-json | +3,464 | 上流の新しい json.rb (メソッドが増えた) |
| picoruby-uri (新しい gem) | +1,952 | 前は net-http の中にあった分 (net-http は -1,920) |
| mruby-kernel-ext・mruby-task・mruby-binding・mruby-array-ext・mruby-dir ほか | 各 +100〜+1,100 | 新しい mruby のメソッドの増え |
| mruby-random (新しい gem) | +552 | |
| 合計 | +54,080 | 410,088 → 464,168 (gem の初期化の終わり) |

- 新しく入った gem (picoruby-random・mruby-random・mruby-random-urandom・picoruby-uri) は合わせて 3 KB に届かない。
- 生きているオブジェクトの増え (+234) そのものは数 KB の量で、+41 KB は 1024 個のページの段差。ESP32 は
  `MRB_HEAP_PAGE_SIZE=128` (32 ビットで 1 ページ数 KB) なので、同じ増えでも段差はずっと小さい見込み (実機で Y4b)。
- メソッドの数: クラス 224 → 235、モジュール 61 → 64、インスタンスメソッド 2,221 → 2,358、特異メソッド 904 → 968 (sim)。
  増えたのは JSON::State・Kernel・ENV・YAML・Addrinfo・Dir・Array・URI::Generic・Random ほか。

mrb_state の大きさ (ヘッダを同じ define でコンパイルして sizeof を数えた):

| 構成 | develop | branch | 差 |
|---|---:|---:|---:|
| ESP32 (32 ビット、CONSTRAINED、キャッシュなし) | 8,760 | 9,048 | +288 |
| sim (64 ビット、BASELINE、キャッシュ 256 件) | 25,136 | 25,704 | +568 |

### 1.3 アプリの本体の構文木が残る

- picoruby の mruby-compiler (Prism 2 の版) は、構文木を `c->node_arena` に作り、コンパイルの後も返さない。
  返すのは「同じ文脈で次に構文解析するとき」か `mrc_ccontext_free()` のとき (compile.c の `mrc_prism_release_tree` の注釈:
  定数の表が名前のバイトをこの arena に持つため)。
- fmrb_app.c はアプリの本体をコンパイルした文脈 (`ctx->mrc_cc`) をアプリの終わりまで持つ (上流の r2p2 と同じ順)。
  このため、本体の構文木がアプリの生きている間ずっと VM プールに残る。Prism 1 (develop) は木をコンパイルの後に返していた。
- 大きさ (running の差から (a) の 54 KB を引いた見積もり): Kamon (8,683 B) 約 69 KB、MML (8,541 B) 約 36 KB、
  StackChan Remote (4,037 B) 約 19 KB、FlappyDemo (15,524 B) 約 105 KB、Spinel Hello (805 B) 約 9 KB。ソースの 4〜10 倍。
- eval は毎回の文脈を作って捨てるので残らない (y2a の eval_free で増え 0)。
- 上流の mruby 自身の mruby-compiler (ホストで f601369b9 を作って測った) は、Kamon をコンパイルした後に残るのが 12 KB で、
  古い版 (f56d44ecc) と同じだった。残るのは picoruby の mruby-compiler の作りの分。
- 利用者から見える動きは変わらない直しになりうるが、定数の表が arena のバイトを指す所があるので、直し方は判断に回す (8 章 1)。

## 2. ファームの大きさ

`rake regress:size` で全機種を作った (設定は道具の固定のもの)。STICKS3・ATOMS3R は storage の像 (littlefs) が
この PC の git に入らないファイル (flash/app/usr・flash_local) で溢れて止まる (y2c 3.2 と同じ) ので、道具が残したビルドの木で
`idf.py app` を同じ引数で流し、道具の測り方 (esp_idf_size の json2) で読んだ。develop と branch で同じ手順。

| 端末 | DIRAM develop | branch | 差 | app の像 develop | branch | 差 | 区画の空き develop | branch |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| NARYAv3 | 121,547 | 121,083 | -464 | 7,102,384 | 7,303,760 | +201,376 | 1,286,224 (15.3%) | 1,084,848 (12.9%) |
| TAB5 | 129,688 | 129,232 | -456 | 7,231,568 | 7,444,912 | +213,344 | 1,091,504 (13.1%) | 878,160 (10.6%) |
| NARYAv4 | 125,162 | 124,706 | -456 | 7,210,592 | 7,423,904 | +213,312 | 1,112,480 (13.4%) | 899,168 (10.8%) |
| STICKS3 | 110,987 | 110,523 | -464 | 5,412,608 | 5,615,248 | +202,640 | 354,560 (6.1%) | 151,920 (2.6%) |
| ATOMS3R | 110,623 | 110,159 | -464 | 5,398,336 | 5,600,512 | +202,176 | 368,832 (6.4%) | 166,656 (2.9%) |

- S3 の IRAM は全機種 16,384 で変わらない。P4 の HP core RAM・LP RAM も変わらない。
- 部品ごと (flash、branch − develop): libmruby.a +176,453〜179,421、libmain.a +23,958〜25,121 (組み込みの Ruby のバイトコードを
  新しいコンパイラで作り直した分)。P4 は libesp_app_format.a +8,632 (像の並びの詰め物の分と見ている)。ほかは ±1 KB 未満。

libmruby の中の内訳 (STICKS3 の構成の libmruby の .o を gem ごとに足したもの。リンクの前なので合計は +189 KB):

| まとまり | 差 | 主なもの |
|---|---:|---|
| コンパイラ (mruby-compiler、Prism 2) | +63,772 | code +51,612、rodata +12,088 |
| mruby 本体 (VM の src・mrblib・mruby-* の gem) | +83,699 | picoruby-mruby (VM の src) +55,523、mruby-string-ext +8,744、mruby-dir +6,819、mruby-task +2,766 |
| picoruby と Family の gem (ほぼ mrblib のバイトコード) | +33,361 | picoruby-yaml +6,763、picoruby-socket +5,827、picoruby-machine +5,309、picoruby-json +3,002 |
| 新しい gem | +8,377 | picoruby-uri +4,054 (net-http は -2,505)、mruby-random +3,886、mruby-random-urandom +370、picoruby-random +67 |

## 3. 時間の区切りの自給 (Task が切り替わる間隔)

試験のアプリ (scratch、コミットしていない) で、同じ優先度の Task 2 つが回り続け、相手に番が移っていた時間 (2 ms より長い
空き) を 20 回測った。ループは 2 通り: light (slice_probe.app.rb と同じ。数命令ごとに C の関数とジャンプ) と heavy
(確かめる場所の間に整数の命令が約 100)。数字は 2 つの Task の片方 (min・med・max、ms) と、そのループが回った数。

| 構成 | tick | ループ | develop med / max | branch med / max | 回った数 (develop → branch) |
|---|---|---|---|---|---|
| sim | タスク (自給でない) | light | 100 / 101 | 100 / 100 | 13.0 M → 14.3 M |
| sim | | heavy | 100 / 101 | 100 / 100 | 6.07 M → 5.84 M |
| ネイティブ版 | 自給 (65536) | light | 50 / 54 | 50 / 53 | 12.3 M → 14.9 M |
| ネイティブ版 | | heavy | 50 / 52 | 51 / 53 | 5.68 M → 5.85 M |
| ブラウザ版 | 自給 (65536) | light | 50 / 52 (2 回目 50 / 53) | 51 / 56 | 2.24 M → 2.41 M |
| ブラウザ版 | | heavy | 50 / 52 (2 回目 51 / 52) | 53 / 58 | 1.58 M → 1.77 M |

- タイムスライスは 50 ms (`MRB_TICK_UNIT=5` × `MRB_TIMESLICE_TICK_COUNT=10`)。sim の 100 は、相手の Task とメインループの番を
  合わせた空き (slice_probe も同じ)。
- 自給の超過 (max − 50) は、ネイティブ版で develop 2〜4 ms・branch 3 ms、ブラウザ版で develop 2〜3 ms・branch 6〜8 ms。
  確かめる場所が命令より疎になった分、遅い機械 (ブラウザ版) で気づくのが数 ms 遅れる。50 ms に対して 1 割強。
- VM の速さはどの構成でも同じか branch が少し速い (回った数は実時間の比べで、目安)。
- ESP32 の既定は自給でない (tick のタスク) ので、この間隔の値は効かない。

## 4. Task の中の Fiber

doc/reference/mruby_task_fiber.md の 3 つを、mruby-checkpoint の build (vendor/mruby の f601369b9 に checkpoint の patch、
default の gembox + mruby-task。mruby-fiber・mruby-enumerator 入り) で流した。ASan の build は mruby-task の時計が仮想
(hal-task-virtual) なので、時間で切れる 2 は -O2 の build で見た。

| 再現 | 台本 | -O2 | ASan |
|---|---|---|---|
| 1. Task の中で `Fiber.current` と `Enumerator#next`、終わりに mrb_close | Task の中で `Fiber.current`、`[10,20,30].each` の `next` 2 回 | 値が正しく、Task は `:ok` で終わる | 不正な free の報告なし |
| 2. Fiber が動いている間にタイムスライスが尽きる | Task が resume した Fiber の中で 0.5 秒回り続け、別の Task が数える | Fiber の中で 41 回切り替わり (0.5 秒 / 12 ms)、Fiber も Task も最後まで進む | (仮想の時計なので対象外) |
| 3. Task の中で `Fiber#transfer` | Task の中で Fiber へ transfer し、Fiber から元へ transfer で戻る | 戻った後の残りが走り、Task は `:ok` で終わる | 報告なし |
| (追加) 2 つの Task がそれぞれ Enumerator を `next` で進め、間に `Task.pass` と `GC.start` | | 値が正しい | 報告なし |

3 つとも直っている。古い mruby (f56d44ecc) での再現は流し直していない (doc の記録のまま)。Family mruby のファームに
mruby-fiber・mruby-enumerator を入れるかは Y5 の判断 (計画どおり)。

## 5. 判断の材料

### 5.1 MRB_USE_REDUCTION

- 何が変わるか: Task の切り替えの基準が「時間 (50 ms)」から「数 (メソッドの呼び出しと取られたジャンプを 4000 回、
  `MRB_REDUCTION_BUDGET`、最大 32767)」になる。同じプログラムは毎回同じ所で切り替わる。tick は sleep などの待ちと、
  起こされた Task の割り込みにだけ使われる。C の関数は長くても 1 回と数える。GC の 1 歩はアロケーションの中でなく
  次の呼び出しかジャンプで取る。mrb_state は +8 B (ESP32)。
- ホストで測った (64 ビット、上流のまま、キャッシュなし): 4000 回の番は light で約 0.6 ms、heavy で約 0.37 ms
  (時間の基準では約 12 ms)。1 秒に 1,600〜2,700 回切り替わる。予算を最大の 32767 にしても数 ms。ESP32 は数十倍遅いので
  数十 ms になる見込みだが、コードの形で大きく動く。
- 入れるときに要る手当て: (1) 上流の `reduction_expire()` は `mrb->task.switching = TRUE` を直に立て、checkpoint の数え上げ
  (`task_request_switch`) を通らない (y2b の注意)、(2) Family の FreeRTOS の HAL (task_hal.c の上半分と自給) は時間で
  `switching` を立てるので、REDUCTION のときはそれを止める、(3) rake と CMake の両方に ABI の define、(4) sim で
  切り替えの間隔を測る。sim では入れて測っていない (上の 4 つが要るため)。

| 選択肢 | 良い所 | 悪い所 |
|---|---|---|
| **入れない (今のまま)** (推奨) | 何もしない。50 ms の時間の基準は全端末で同じ | 切り替わる所は実行ごとに違う |
| 入れる | 切り替わる所が決まる (checkpoint・再現に向く) | 上の 4 つの手当て。切り替えの間隔がコードと機械で 10 倍単位で動く。長い C の関数の間は切り替わらない (今と同じ) |

推奨の理由: 間隔が機械の速さで大きく変わり、Retro と Modern で操作の感じが変わる。決まった所で切り替わる利点が要る
場面 (checkpoint の再現の試験) が出たときに、ホストの試験の build だけで使う手もある。

### 5.2 メソッドキャッシュ

- 今の構成: ESP32 は `MRB_CONSTRAINED_BASELINE_PROFILE` でキャッシュなし。sim・ネイティブ版・ブラウザ版は
  `MRB_BASELINE_PROFILE` でキャッシュ 256 件 (前から)。**sim の速さは ESP32 の速さを表さない**。
- 増え: 64 件で mrb_state が ESP32 で +1,280 B (1 件 20 B)。VM ごと (VM プールの中、P4 は PSRAM)。
- 速さ (ホスト、64 ビット、同じ define、コアを 1 つに固定して 5 回の最良、ms)。WSL2 では性能カウンタが使えず、
  命令数は数えられなかったので時間で比べた:

| 台本 | 古い mruby キャッシュなし | 古い 64 件 | 新しい mruby キャッシュなし | 新しい 64 件 |
|---|---:|---:|---:|---:|
| bm_fib | 2,341 | 2,263 | 2,232 | 2,190 |
| bm_ao_render | 4,211 | 4,089 | 4,075 | 3,943 |
| bm_so_lists | 780 | 301 | 1,206 | 269 |
| bm_hash_access | 1,027 | 749 | 1,161 | 587 |
| bm_so_mandelbrot | 646 | 634 | 663 | 657 |
| JSON 風のバイトの読み (小さいメソッドが多い) | 75 | 55 | 91 | 53 |

- **キャッシュなしでは、新しい mruby は古い mruby よりメソッドの多い台本で遅い** (so_lists +55%、JSON 風 +21%、hash +13%)。
  64 件で古い版より速くなる。ESP32 は今キャッシュなしなので、追従でメソッド呼び出しの多いアプリが遅くなっている恐れが
  ある (実機で Y4b に確かめる)。

| 選択肢 | 良い所 | 悪い所 |
|---|---|---|
| **ESP32 も 64 件 (上流のマイコン向けの既定)** (推奨) | メソッドの多いコードで 2〜4 倍。上流の pico2 の測定 (64 件で 10〜12%) とも合う。上書き (mrbgem.rake の profile) が上流の形に近づく | VM ごとに +1,280 B (PSRAM・VM プール)。ABI の define を rake と CMake の両方で変える |
| キャッシュなしのまま | 何もしない | 新しい mruby のキャッシュなしの遅さを受け入れる |

推奨の理由: 1 VM あたり 1.3 KB で、Y4a の VM の増え (1 章) に比べて小さい。Y4b で実機の速さ (命令数ではなく時間になる) を
前後で測ってから入れる。

### 5.3 引数なしの rand

- 一覧: fmruby-core の flash/ (git に入っているもの全部と、この PC の flash/app/usr) と family-mruby-apps の apps/ (main と
  今のブランチ) で、**引数なしの `rand` を使っている所は無い**。`rand` は全部 `rand(Integer)` (stackchan・flappy・lottery・
  dungeon_tale)。どちらの意味でも Integer が返る。`Random`・`srand`・`shuffle`・`sample` も使われていない
  (flash/app/game/rpg_demo の generate_*.rb はホストの CRuby で流す道具)。
- 違い:

| | picoruby-rng (今の Kernel#rand) | mruby-random (CRuby の意味) |
|---|---|---|
| `rand` | Integer (乱数の生の値) | Float [0, 1) |
| `rand(0)` | Integer (生の値) | Float |
| `rand(10)` | `random_int % 10` | 一様な Integer |
| `rand(2.5)` | Float (`random_int % 2.5`) | Integer (CRuby の Kernel#rand と同じ) |
| `rand(-3)` | 0 か負の数 | 0〜2 |
| 種 (`srand`・`Random.new(seed)`) | 無い | ある |
| `Random`・`Array#shuffle`・`sample` | 無い | ある (今の branch でも、net の gem を入れる機種には入っている) |

- 今の branch の状態: net の gem を入れる機種 (sim・ネイティブ版・ESP32) では mruby-random が入り、`Random` と `shuffle` が
  ある (sim で確認)。`Kernel#rand` だけ picoruby-rng の意味。ブラウザ版は net の gem を入れないので mruby-random が無い。
  **機種で `Random` の有無が違う**。

| 選択肢 | 良い所 | 悪い所 |
|---|---|---|
| **mruby-random (CRuby の意味) に揃え、ブラウザ版にも入れる** (推奨) | CRuby と同じ。種を固定できる (試験・ゲームの再現)。全機種で `Random` と `shuffle` が同じにある | picoruby-rng の Kernel#rand の写し (build config の依存の足し) を外す作業。ブラウザ版の flash が数 KB 増える |
| picoruby-rng の意味のまま (今) | 何もしない | CRuby と違う。機種で `Random` の有無が違うまま |

推奨の理由: 引数なしの `rand` を使う所が無いので、意味を変えても今のアプリは影響を受けない。

### 5.4 JSON.parse

日本語を含む 9,792 バイト (9,478 文字) の JSON (family-mruby-apps の registry.json) を、アプリの中で 5 回 parse した (ms)。

| 構成 | develop | branch |
|---|---|---|
| sim | 42〜45 | 0〜1 |
| ネイティブ版 | 41〜44 | 1 |
| ブラウザ版 | 72〜76 | 1〜2 |

計画の見込み (ホストで 45.5 ms → 1.5 ms) のとおり。P4 の実機の前後は Y4b。

### 5.5 flash の増えと区画の空き

2 章の表のとおり、全機種で +200〜213 KB。NARYAv3・TAB5・NARYAv4 は 10〜13% 空いている。STICKS3・ATOMS3R は 5.5 MB の
区画で 2.6〜2.9% (約 150〜170 KB) しか空いていない。Y5 で gem を足すと、この 2 機種から先に溢れる。

| 選択肢 | 良い所 | 悪い所 |
|---|---|---|
| **今は受け入れ、Y5 の前に 2 機種の扱いを決める** (推奨) | 追従そのものは出せる | 2 機種は Y5 の gem を入れられないかもしれない |
| 2 機種の区画を広げる (doc/flash_layout の計画: storage を減らす) | Y5 の gem も入る | 区画が変わると /home の控えと書き直しが要る |
| 2 機種だけ gem を減らす (mini の構成) | 区画はそのまま | 機種で使えるものが違う |
| libmruby を削る (例: mruby-string-ext・mruby-dir の使わないメソッド、syntax-highlight を外す) | 全機種で効く | 上書きが増える。効果は数十 KB |

### 5.6 自給の間隔 (65536)

3 章のとおり、ネイティブ版の超過は前と同じ、ブラウザ版は 2〜3 ms → 6〜8 ms。どちらも 50 ms の 1〜2 割。

| 選択肢 | 良い所 | 悪い所 |
|---|---|---|
| **65536 のまま** (推奨) | 何もしない。超過は小さい | ブラウザ版で切り替えが数 ms 遅れる |
| 16384 などに下げる | ブラウザ版の超過が前と同じくらいに戻る見込み | 自給の呼び出し (sim で 1 回約 780 ns) が 4 倍。測り直しが要る |

## 6. regress:full (branch)

`rake regress:full` を branch (691abbcd) で 1 回流した (46.4 分)。落ちたのは regress:run と regress:checkpoint。

| 部分 | 結果 |
|---|---|
| regress (host・描画の記録) | ok (host 44/44、312/312) |
| spinel | ok (6 プログラム) |
| size (NARYAv3・TAB5) | ok (内蔵 RAM は基準より -464。flash は基準より +359〜369 KB、落とさない項目) |
| run | FAILED: VM プールが基準より増えた (1 章の増えそのもの。Modern のデスクトップ +53.8 KB、Kamon +123.5 KB ほか)。基準は更新していない |
| screens | ok (35/35: modern 9・retro 9・web 5・native 7・native-keys 5) |
| live | ok (17/17) |
| wl | ok |
| checkpoint SIM=1 | FAILED: standard の構成の「move no answer」だけ。`--hold 1500` で止めたアプリが 2,791 ms 止まっていた (許す幅は 1,500〜2,500 ms)。mruby の構成の同じ場面は 1,514 ms で ok。`rake regress:checkpoint ONLY=standard SIM=1` を流し直すと全部 ok (1,518 ms、sim の場面も含めて 10.6 分)。1 回だけの遅れで、再現しなかった |
| transfer:quick・transfer:install | ok (7/7) |

- checkpoint の遅れは、ネイティブ版の A のカーネルが 1.5 秒で続けさせる所が 1.3 秒遅れたもの。同じ時に流していた
  ほかの処理は無い。もう一度出るようなら、自給の tick (3 章) と保留の時計の関係を見る。
- regress:full の後、build-linux/ は Retro の sim、ネイティブ版とブラウザ版は木と合っている (起動の道具の印で確認)。

## 7. 見立てと違った点・踏んだこと

- VM の増え (y2a の 94 KB) は、新しい gem や mrb_state の分ではなかった。大きいのは GC のページの段差 (sim だけの見え方) と、
  Prism 2 の構文木がアプリの終わりまで残ること。
- 新しい mruby はキャッシュなしだとメソッドの探しが古い版より遅い (5.2)。ESP32 だけがキャッシュなしなので、sim では見えない。
- 試験のアプリで、Task のブロックの中からアプリのメソッドを呼ぶと、Task の中では self がアプリでなく黙って止まった
  (例外は Task の中で消える)。`app = self` で受けて呼んだ。
- STICKS3・ATOMS3R の regress:size は、この PC では storage の像で止まる (y2c 3.2)。道具には「像を作らずにファームだけ測る」
  口が無い。足すかは判断 (8 章 7)。
- develop への切り替え: picoruby の submodule の作業ツリーにある setup の写し (上書き) は `git stash` で退避して
  `git submodule update`、戻るときは develop の写しを stash して branch の stash を戻した。Prism の submodule に残った
  Prism 1 の生成物 (32 ファイル) は tmp/ に移した (y2a 7 章の罠)。develop の写しの stash (picoruby と入れ子 3 つ) と、
  develop のビルド (tmp/y4a_aside/) は消さずに残してある。

## 8. ユーザに決めてもらうこと

| # | 何を | 推奨 | 理由 (詳しくは) |
|---|---|---|---|
| 1 | アプリの本体の構文木 (Prism 2 の arena) を、コンパイルの後に返すように直すか | 直す (Y4b か Y5 の前)。定数の表が arena のバイトを指す所を確かめてから | アプリごとにソースの 4〜10 倍が残る。VM の増えで一番大きい (1.3) |
| 2 | ESP32 のメソッドキャッシュ | 64 件を入れる (Y4b で実機の前後を測ってから) | 新しい mruby はキャッシュなしで遅い。1 VM +1.3 KB (5.2) |
| 3 | 引数なしの `rand` | mruby-random (CRuby の意味) に揃え、ブラウザ版にも入れる | 使っている所が無い。機種で `Random` の有無が違う (5.3) |
| 4 | `MRB_USE_REDUCTION` | 入れない | 間隔が機械で大きく変わる。手当てが 4 つ要る (5.1) |
| 5 | flash の +200 KB と STICKS3・ATOMS3R の空き (2.6〜2.9%) | 今は受け入れ、Y5 の前に 2 機種の扱いを決める | 5.5 |
| 6 | 自給の間隔 65536 | このまま | 超過は 50 ms の 1〜2 割 (5.6) |
| 7 | regress:size に「storage の像を作らずにファームだけ測る」口を足すか | 足す (この PC の flash/app/usr があると mini の 2 機種が測れない) | 7 章 |

## 親の検収 (2026-12-08)

- コミットは report だけ。個人の値なし。本体の checkout は feature/picoruby-sync、pin は y4a.md の 8 章のとおり。
- regress:full の checkpoint の 1 回の遅れ (move no answer 2,791 ms) は、ONLY=standard SIM=1 の流し直しで通っている (サブ)。
  Y4c の確認でもう一度流す。
- 判断のうち、利用者から見た動きを変えない 1 (構文木の arena を返す)・6 (自給の間隔はそのまま)・7 (regress:size の口) は
  親の判断で進める (1 と 7 は Y4c)。2〜5 はユーザに聞く。
- 残っている一時物: picoruby の submodule の git stash 1 つ (develop の setup の写し)、tmp/y4a_aside (794 MB、develop の
  ビルドと Prism 1 の生成物)。追従を develop に取り込んだ後に片付ける。
