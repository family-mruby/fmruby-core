# Y4b の報告: Retro (NARYAv3) と P4-Nano (NARYAv4) の実機で前と後を比べた (2026-12-08)

> 状態: 完了 | 更新: 2026-12-08 | 2 台とも feature/picoruby-sync (67e285c1) で起動し、crash の印 0、内蔵 RAM は全段で +464 B (よい向き)。メソッドの多い台本は 13〜59% 速く、10 KB の JSON.parse は P4 で 28.4 秒 → 0.2 秒、S3 で 33.7 秒 → 0.3 秒。mruby の VM はコンパイル直後で 1 つあたり +23〜36 KB。regress:checkpoint BOARD=naryav4 は通過。rand・Random・shuffle は 2 台で動き、起動し直すと並びが変わる。Fiber は gembox に無いので Y5。判断の要るもの 3 つ (7 章)

指示は ../instruction_y4b.md。直前の段は y4a.md・y4c.md・y4d.md。

## 0. まとめ

| 項目 | NARYAv4 (P4-Nano) | NARYAv3 (Retro、S3) |
|---|---|---|
| 前のファーム | 3.4.0 の開発のビルド (入っていたもの。develop とファームは同じ) | 入っていたのは 3.2.0 の開発のビルド。develop (9c536917) の開発のビルドを先に焼いた |
| 後のファーム | feature/picoruby-sync 67e285c1 の開発のビルド | 同じ |
| 焼き方 | `rake flash:app_sync` (WiFi で storage の差分) | `rake flash:keep_home_serial` (WiFi の設定が無いので app_sync は使えない) |
| 起動 (regress:boot) | crash 0、起動 1 回、8.9 → 9.3 秒 | crash 0、起動 1 回、11.9 → 12.8 秒 |
| 内蔵 RAM (M1\|) | 全段で +452〜+472 B (最後の wifi_rd は +36 B) | 全段で +464 B (ble_ready は +988 B) |
| VM プール (コンパイル直後) | mruby の VM 1 つあたり +28〜36 KB | +23〜31 KB |
| 速さ (メソッドの多い台本) | so_lists -44%、bytes -10%、hash +2% | so_lists -59%、hash -13%、bytes -13% |
| JSON.parse (約 10 KB、日本語入り) | 28,446 ms → 203 ms | 33,679 ms → 335 ms |
| regress:checkpoint | BOARD=naryav4 WEB=0: standard・mruby・board とも ok (5.1 分) | 流せない (板の場面は WiFi の HTTP を使う。この S3 は WiFi の設定が無い) |
| rand・Random・shuffle | 動く。起動し直すと最初の値が変わる | 同じ |
| Task の時間の区切り | task_turns 10 歩 767 → 605 ms | 628 → 614 ms |
| Fiber | 前も後も `Fiber` が無い (NameError)。Y5 で gem を入れたら流す | 同じ |
| 止まる条件 | 当たらない (6 章の 1 で Services の +109 KB を調べ、回収されていないごみと分かった) | 当たらない |

## 1. 手順

- 2 台は USB ホスト PC のローカル (local) で、書き込み・シリアルの capture・シリアルのファイル転送を USB ホスト PC の上で
  動かした。`regress:boot` は WSL の口しか使えないので、その間だけ lend + attach した (5 章の 2)。
- 試験のアプリ 3 つを作った (flash/app/test、コミットした):
  - `board_tour.app.rb`: カーネルに `spawn` と `kill` を頼み、決まったアプリを順に動かす。デスクトップだけ 25 秒 →
    Kamon・MML・FlappyDemo を各 25 秒 → rand_check → task_turns → vm_methods_bench (残す)。周期のダンプ (10 秒ごと) が
    各アプリで 2 回出る。WiFi の無い S3 では `/etc/system_conf.toml` の `startup_app` にこれを入れて起動し直した
    (終わったら元の内容に戻した)。P4 は `/app/launch` で起動した。
  - `vm_methods_bench.app.rb`: 6 つの台本を 3 回ずつ流し、最良の値を出す。loop (整数の while、メソッド呼び出しなし)・
    fib(20)・so_lists (mruby の benchmark の bm_so_lists を 1000 要素 × 20 回)・hash (文字列の鍵 100 個を 2 万回引く)・
    bytes (JSON を読むような小さいメソッドを 1 バイトごとに呼ぶ読み手)・json_parse (アプリの中で作った 10,183 B の
    日本語入りの JSON。前の版で 5 秒を超えたら 1 回だけ)。
  - `rand_check.app.rb`: rand・Random・srand・shuffle・sample・RNG・Fiber の結果を 1 行ずつ出す。
- 速さは時間 (`Machine.board_millis`) で、同じ板の前後で比べた。

## 2. NARYAv4 (P4-Nano)

### 2.1 起動 (regress:boot FLASH=0)

基準 (test/regress/boot_baseline.json) が 2.1.0 の時代のもので、前も後も「基準と比べて FAIL」(psram が -55 KB ほか)。
基準は更新していない。前後は結果の json どうしで比べた。

| 項目 | 前 (3.4.0) | 後 (branch) | 差 |
|---|---:|---:|---:|
| crash の印・起動の回数 | 0・1 | 0・1 | |
| 起動の時間 | 8.9 s | 9.3 s | +0.4 |
| M1\|boot_start internal | 505,228 | 505,692 | +464 |
| M1\|spawn:Transfer internal | 285,088 | 285,552 | +464 |
| M1\|wifi_rd internal (最後) | 192,632 | 192,668 | +36 |
| IRAM free | 186,380 | 186,812 | +432 |
| stack の空き status_led (一番少ない) | 1,100 | 860 | -240 |
| stack の空き system_desktop (16 KB) | 6,436 | 3,980 | -2,456 |
| stack の空き Services (20 KB) | 7,012 | 5,272 | -1,740 |
| stack の空き Transfer (16 KB) | 7,012 | 4,972 | -2,040 |
| VM プール fmrb_kernel (used/peak) | 114,232 / 128,888 | 123,696 / 136,984 | +9,464 |
| system_desktop | 857,712 / 1,031,376 | 881,128 / 1,034,480 | +23,416 |
| Services | 417,984 / 501,328 | 527,072 / 532,432 | +109,088 (GC の後 440,608) |
| Transfer | 751,224 / 752,232 | 795,496 / 897,384 | +44,272 (GC の後 776,760) |

- 内蔵 RAM は y4a の静的な領域の減り (-456 B) がそのまま起動中の空きの増えに出た。
- stack の空きは C だけのタスク (hw_proxy・status_led・usb ほか) も含めて全部 -240 B 前後減った。VM のタスクはさらに
  1.7〜2.5 KB 減った (新しい VM の関数のフレーム)。どのタスクも 3 KB 以上残っている (status_led は 3 KB の stack で 860 B)。
  C だけのタスクの -240 B は branch の C の変更 (fmrb_app.c ほか) では説明できず、原因は追っていない (6 章の 3)。
- Services の +109 KB は 6 章の 1。

### 2.2 アプリの VM プール

コンパイル直後 (ログの「VM pool after compile」、used / peak)。GC の前の値なので実行中の値より揺れが小さい。

| アプリ | 前 | 後 | 差 |
|---|---|---|---|
| Board Tour | 317,688 / 350,464 | 347,040 / 380,992 | +29,352 / +30,528 |
| Kamon | 336,968 / 432,064 | 369,560 / 472,992 | +32,592 / +40,928 |
| MML | 335,032 / 408,912 | 366,888 / 435,696 | +31,856 / +26,784 |
| FlappyDemo | 363,320 / 498,272 | 399,272 / 520,488 | +35,952 / +22,216 |
| Rand Check | 330,552 / 365,352 | 360,104 / 395,832 | +29,552 / +30,480 |
| Task Turns | 316,832 / 344,432 | 345,168 / 375,200 | +28,336 / +30,768 |
| VM Methods Bench | 344,384 / 406,512 | 373,888 / 438,368 | +29,504 / +31,856 |

- どのアプリも約 +29 KB の上に、ソースの大きいものほど少し多い (Kamon +33 KB、FlappyDemo +36 KB)。y4a 1.2 の (a)
  (VM を開いた直後の増え) は sim (64 ビット、GC の頁 1024 個) で +54 KB だった。ESP32 (32 ビット、頁 128 個) では頁の
  段差が小さく、増えはメソッドの表・新しい gem・mrb_state (メソッドキャッシュ 64 件の +1,280 B を含む) の分と見ている。
- y4c の直し (アプリの本体の構文木を返す) が効いていて、Kamon・FlappyDemo の本体の分 (sim で 69・105 KB) は出ていない。
- 実行中 (周期のダンプ、GC の前) は Kamon 376,064 → 426,640、FlappyDemo 393,384 → 473,416 などで、差は 50〜80 KB と
  コンパイル直後より大きく出た。回収の時機で動く値なので、上の表を比べの値とする。

### 2.3 速さと JSON

`vm_methods_bench` の 3 回の最良 (ms)。

| 台本 | 前 | 後 | 差 |
|---|---:|---:|---:|
| loop (メソッドなし) | 630 | 571 | -9% |
| fib(20) | 107 | 108 | +1% |
| so_lists | 993 | 560 | -44% |
| hash | 291 | 298 | +2% |
| bytes (JSON 風の読み手) | 657 | 589 | -10% |
| json_parse (10,183 B) | 28,446 | 203 (3 回: 227・203・247) | 140 分の 1 |

- y4a 5.2 のホストの測定 (キャッシュなしの新しい mruby は so_lists で遅い、64 件で古い版より速い) と同じ向き。
  キャッシュ 64 件を入れた後の実機で、どの台本も前より遅くなっていない (hash・fib は揺れの幅)。
- JSON は計画の見込み (ホストで 45.5 ms → 1.5 ms) と同じ桁の改善。前の 28 秒は文字の番号で読む古い json.rb の 2 乗の遅さ。

## 3. NARYAv3 (Retro、S3)

### 3.1 前のファーム

入っていたのは 3.2.0 の開発のビルド (12 月 6 日) で、WiFi の設定 (wifi.toml) が無かった。指示に従い、develop (9c536917。
3.4.0 とファームは同じで、差は文書と道具だけ) の開発のビルドを作り、`rake flash:keep_home_serial` で焼いて前の値とした。
develop の木は fmruby-core を家の作業の場所の tmp/ に写して develop に切り替えたもの (5 章の 4)。

### 3.2 起動 (regress:boot FLASH=0)

基準は P4 と同じく古く、前も後も「基準と比べて FAIL」。

| 項目 | 前 (develop) | 後 (branch) | 差 |
|---|---:|---:|---:|
| crash の印・起動の回数 | 0・1 | 0・1 | |
| 起動の時間 | 11.9 s | 12.8 s | +0.9 |
| M1\|boot_start internal | 319,828 | 320,292 | +464 |
| M1\|spawn:system_desktop internal | 177,272 | 177,736 | +464 |
| M1\|ble_ready internal | 136,376 | 137,364 | +988 |
| M1\|debugd internal (最後) | 230,912 | 231,376 | +464 |
| IRAM free | 142,528 | 143,000 | +472 |
| stack の空き status_led (一番少ない) | 1,140 | 900 | -240 |
| stack の空き system_desktop | 11,756 | 11,516 | -240 |
| VM プール fmrb_kernel (used/peak) | 110,232 / 118,960 | 110,616 / 120,048 | +384 |
| system_desktop (Spinel) | 327,464 / 347,336 | 327,464 / 347,336 | 0 |

- Retro のカーネル・デスクトップは Spinel なので、VM プールはほぼ変わらない。stack は全部のタスクで -240 B 前後
  (P4 と同じ現れ方)。

### 3.3 アプリの VM プール

コンパイル直後 (used / peak)。Board Tour は Retro の小さいアプリの区画 (USER_APP、512,000 B)、ほかは大きい区画 (1 MB)。

| アプリ | 前 | 後 | 差 |
|---|---|---|---|
| Board Tour (512,000 の区画) | 316,688 / 349,400 | 341,176 / 375,128 | +24,488 / +25,728 |
| Kamon | 335,960 / 431,056 | 363,696 / 467,128 | +27,736 / +36,072 |
| MML | 334,024 / 407,904 | 361,024 / 429,832 | +27,000 / +21,928 |
| FlappyDemo | 362,320 / 497,240 | 393,408 / 514,624 | +31,088 / +17,384 |
| Rand Check | 329,552 / 364,336 | 354,240 / 389,968 | +24,688 / +25,632 |
| Task Turns | 315,832 / 343,432 | 339,304 / 369,336 | +23,472 / +25,904 |
| VM Methods Bench | 343,384 / 405,496 | 368,024 / 432,504 | +24,640 / +27,008 |

- 512,000 B の区画の Board Tour は、実行中 (ダンプ) が 339,680 (66%) → 375,320 (73%)。小さいアプリでも区画の 7 割を
  超える (7 章の 1)。

### 3.4 速さと JSON

| 台本 | 前 | 後 | 差 |
|---|---:|---:|---:|
| loop | 800 | 628 | -22% |
| fib(20) | 140 | 128 | -9% |
| so_lists | 1,223 | 507 | -59% |
| hash | 277 | 241 | -13% |
| bytes | 862 | 747 | -13% |
| json_parse (10,183 B) | 33,679 | 335 (3 回: 406・335・343) | 100 分の 1 |

## 4. rand・時間の区切り・Fiber・checkpoint

### 4.1 rand・Random・shuffle (rand_check)

| 式 | 前 (2 台とも) | 後 P4 | 後 S3 |
|---|---|---|---|
| `rand` | Integer (例 3657538399) | Float 0.5906… | Float 0.7055… |
| `rand(10)` | Integer | 8 | 5 |
| `rand(1..6)` | TypeError | 5 | 4 |
| `srand(42)` の後の `rand(1000)` 2 回 (2 度) | `srand` が無い | [595, 38] と [595, 38] | 同じ |
| `Random.new(7).rand(100)` 2 つ | `Random` が無い | [0, 0] | [0, 0] |
| `Random.rand` | 同上 | Float | Float |
| `shuffle`・`shuffle(random: Random.new(3))`・`sample`・`sample(2)` | 無い | 動く | 動く (P4 と同じ並び) |
| `RNG.random_int` | Integer | Integer | Integer |
| 起動し直した後の最初の `rand` 2 つ | | 0.5906・0.8952 → 0.8211・0.7582 | 0.7055・0.9178 → 0.0096・0.7263 |

- 起動し直すと既定の並びが変わる (y4d の、端末の乱数で種を与える直しが ESP32 で効いている)。
- `srand(42)` の後の値 595 は y4d のブラウザ版 (32 ビット) と同じ。2 台の 32 ビットの端末で同じ並び。
- `Random.new(7).rand(100)` が 0 なのは不具合ではない。mruby-random の 32 ビットの PCG (掛け数 0xf13283ad) をホストで
  写して計算すると、種 7 の最初の値は 3,250,917,200 で、100 で割った余りが 0 (種 3 も 0)。
- rand_check の shuffle・sample は `srand(42)` の後に引くので、起動し直しても同じ並び (正しい)。

### 4.2 時間の区切り (task_turns)

Task (1 歩ごとに `Task.pass`) が、メインループが 120 ms ずつ番を持つ間に 10 歩を進める。

| | 前 | 後 |
|---|---:|---:|
| P4 | 767 ms | 605 ms |
| S3 | 628 ms | 614 ms |

ESP32 は tick のタスク (自給でない) で、新しい vm.c でも Task が番を得る。checkpoint の turns の場面 (ネイティブ版) も
10 歩 1,200 ms で ok。

### 4.3 Fiber

前も後も `Fiber` が無い (NameError)。Family mruby の gembox に mruby-fiber が無いため。doc/reference/mruby_task_fiber.md の
3 つの再現は実機では流せない。**Y5 で mruby-fiber を入れたら実機で流す**。ホストでは y4a 4 章のとおり 3 つとも直っている。

### 4.4 regress:checkpoint

`rake regress:checkpoint BOARD=naryav4 WEB=0` (BOARD_IP と BOARD_LOG を与えた。5 章の 2): standard・mruby のネイティブ版の
場面と、板の場面 (board self・in・out・window・calls・requires・no answer) がすべて ok。5.1 分。

- board self: a 3->4、image 25,403 B。in: image 24,929 B (2,670 ms)。out: 板から A へ戻る。calls は `missing linux_settings`、
  板の platform は esp32。
- 名前の数は `4860 names alike` (y4d と同じ)。

Retro は流していない: 板の場面は開発の遠隔操作 (HTTP) で動かすが、この S3 には WiFi の設定が無い。WiFi の設定を板に
書くのは利用者の /home を変えることになるので、しなかった。

## 5. 踏んだこと

1. **S3 は前のファームが 3.2.0 で WiFi の設定が無かった**。app_sync (WiFi) が使えないので 2 回とも `keep_home_serial`
   (全体の書き込み) にした。/home は 2 回とも控えて戻した (~/asterism_keys/devices/ の下に 2 つ、消していない)。全体の
   書き込みで `/etc/system_conf.toml` は像の既定に戻る。最初の書き込みの前の S3 の system_conf.toml は控えていない
   (keep_home_serial は /home だけを控える)。最初の書き込みの後の内容は 2 回目の後と同じで、試験のために `startup_app`
   を書き換えた後は元に戻した。
2. **regress:boot は USB ホスト PC のローカルの板を使えない** (WSL の口を VID:PID で探す)。測る間だけ lend + attach し、
   PORT= を与えた。regress:checkpoint の板の場面も MCP の capture の file を読む作りで、ローカルの板の capture には
   `BOARD_LOG=` に、USB ホスト PC の current.log を 1 秒ごとに rsync (`--inplace`) で写した file を与えた。道具は直していない
   (6 章の 4)。
3. **ローカルの esp32p4 が 2 台 (Tab5 と P4-Nano) あると、MCP の flash はどちらを選ぶか決まらない**。P4-Nano には
   rake を `BUSID=` 付きで使い (`FMRB_HW_TARGET=NARYAv4 BUSID=<P4-Nano> HOST=<IP> rake flash:app_sync`)、Tab5 には触れていない。
4. **develop のビルド**: 本体の checkout を切り替えずに、fmruby-core を家の作業の場所の tmp/ に rsync で写し (build と tmp を
   除き 4.4 GB)、写しの submodule を消してから develop に切り替えた。写しの vendor/picoruby-ti は branch の pin (Prism 2) の
   ままで、develop の pin (5c5a04cf) に戻すまで checkpoint の表の組み立てが prism の頭で止まった。写しの rake は家の
   作業の場所の `tools/` (シリアルの capture の台本) も使うので、それも写した。写しは終わった後に消した。
5. 板のログを `--tail` で読んで「done」を待つと、前の回の行に当たって早く抜ける。起動の印 (Compile time) より後を切り出して
   読んだ。
6. S3 を lend + attach から local に戻した後、シリアルのファイル転送が 11 回続けて答えなかった (ログは流れていた)。
   ポートの電源を入れ直すと通った (「シリアルの不調はまず電源の入れ直し」のとおり)。
7. Retro のデスクトップ (Spinel) の VM プールは、アプリを開くたびに 346 KB → 546 KB と増え続ける (前も後も同じ。
   閉じたアプリの分が戻らないのか、回収の時機かは見ていない)。追従とは関係しない。

## 6. 見立てと違った点

1. **P4 の Services の VM プールが +109 KB** (417,984 → 527,072)。`/sys/gc` で回収させると 440,608 (+22,624、ほかの VM と
   同じ程度) になったので、漏れではなく回収されていないごみ。Services はサービスの台本を `require` で読み、`require` は
   毎回 `Sandbox` を作ってコンパイルする。Sandbox はコンパイルの文脈 (Prism 2 の構文木の arena) を、Sandbox の
   オブジェクトが GC で掃除されるまで持つ (picoruby-sandbox の sandbox.c、`close` は文脈を返さない)。y4c が直した
   アプリの本体と同じ形が、require (と Shell の run・irb) に残っている。GC が回るまでは VM プールに残る。
2. 実行中の VM プール (周期のダンプ) の差は、コンパイル直後の差 (+23〜36 KB) より大きく出る (50〜80 KB)。上と同じく
   回収の時機の分を含む。比べるならコンパイル直後か、`/sys/gc` の後の値。
3. stack の空きが C だけのタスクも含めて一様に -240 B 前後。branch で変えた C (fmrb_app.c・picoruby-esp32 の CMake) は
   それらのタスクを通らない。追っていない。一番少ない status_led は 860 B (P4) / 900 B (S3) 残る。
4. 道具の穴 (5 章の 2・3) は今回は手で回した。直すなら regress:boot と checkpoint_board に USB ホスト PC のローカルの板を
   読む口 (`fmrb_remote_usb.rb` の capture と log) を足す形になる。

## 7. 判断の要るもの

| # | 何を | 推奨 | 理由 |
|---|---|---|---|
| 1 | Retro の小さいアプリの区画 (512,000 B) で、mruby の VM が開いた直後に 2/3 を使う (+24 KB で 62% → 67%、実行中は 73%) | 今は受け入れ、Y5 で gem を足す前に、区画の大きさか VM の基礎の減らし方を決める | 「7 割を超えると回収器が空回り」の決まりに近い。Y5 の gem で更に増える |
| 2 | require・Shell の Sandbox がコンパイルの文脈を GC まで持つ (6 章の 1) | 直す (Sandbox#close か、load_file の後に文脈を返す。上流の picoruby-sandbox の上書きになる) | Services で GC までに約 80 KB が残る。y4c と同じ種類の直しで、動きは変わらない |
| 3 | regress:boot の基準 (2.1.0 の時代のもの) | 追従を develop に入れた後に P4・Retro とも calibrate で取り直す | 今は前も後も基準と比べて FAIL になり、道具の合否が使えない |

## 8. 残件

- Fiber の実機の確認 (Y5 で mruby-fiber を入れた後。4.3)。
- Retro の regress:checkpoint (WiFi のある Retro で。4.4)。
- 7 章の 3 つ。
- 道具: regress:boot・checkpoint_board から USB ホスト PC のローカルの板を使えるようにする (6 章の 4)。
- リリースのノートに足すもの: ESP32 でメソッドの多いコードが 1〜6 割速くなる、JSON.parse が約 100 倍速い。

## 9. 後片付けと板の状態

- P4-Nano: feature/picoruby-sync (67e285c1) の開発のビルド (app_sync で storage も新しい)。/home はそのまま。試験のアプリは
  `tests clean` で消した (`/app/test` ごと)。capture を止め、lend して、ポートの電源を切った。
- S3: feature/picoruby-sync の開発のビルド (keep_home_serial、/home は書き戻した)。試験のアプリ 8 つと /app/test を消し、
  `/etc/system_conf.toml` は書き換える前の内容に戻した。capture を止め、lend して、ポートの電源を切った。
- WROVER (graphics-audio) は焼いていない。Tab5 には触れていない。
- 本体の build/ は NARYAv3 の branch のビルド。develop の写し (tmp/ の下) は消した。

## 親の検収 (2026-12-08)

- コミット 2 つ (試験のアプリ 3 つと report)。実在の値なし。2 台とも USB ホスト PC に返り、ポートの電源が切れていることを確かめた。
- 7 章の判断: 2 (require・Shell の Sandbox がコンパイルの文脈を GC まで持つ) は利用者から見た動きを変えない直しなので親の判断で
  進める (Y4e)。1 (Retro の小さい区画 512 KB が 73%) はユーザに聞く。3 (regress:boot の基準) は develop に取り込んだ後に
  2 台とも取り直す。
- Headless の 2 機種の /home の空き (y4d で約 200 KB) は、ユーザの決定で窓を開くアプリを像から外し、約 680 KB に戻した
  (c5ef01bf、doc/reference/flash_layout.md 6 章)。
