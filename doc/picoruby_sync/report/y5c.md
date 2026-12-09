# Y5c の報告: gem を入れた版を Retro と P4-Nano の実機で確かめた (2026-12-09)

> 状態: 完了 | 更新: 2026-12-09 | feature/picoruby-sync の先頭 (38c88ed2) を NARYAv3 (keep_home_serial) と NARYAv4 (app_sync) に焼いた。2 台とも crash の印 0、内蔵 RAM は y4b と同じ (差は ±数十 B)。y5b の 42 項目の gem の確かめと Task の中の Fiber の 3 つの再現は 2 台とも全部 ok。Retro の 532 KB の区画で Board Tour は開いた直後 59.1%・コンパイル直後 60.5%・実行中 67.1%、巡回の終わり 69.9% (y5 の rec は 512,000 B の区画で 62.9%・64.4%・71.4%・74.5%)。PSRAM のヒープの空きはアプリ 3 つで 1,253,616 B (y5 より -32,768、区画を広げた分だけ)。regress:checkpoint BOARD=naryav4 はネイティブ版の場面と板の場面とも ok (板の場面はログの写しの遅れで 1 回落ち、写し方を変えて流し直した)。速さと JSON.parse は P4 で y4b と同じ、Retro は bytes・json_parse が y5 の rec と同じく遅い側

指示は ../instruction_y5c.md。直前の段は y5b.md (入れた gem と 42 項目)、測り方は y5.md 4 章・y4b.md・y4f.md。

## 0. まとめ

| 項目 | NARYAv3 (Retro、S3) | NARYAv4 (P4-Nano) |
|---|---|---|
| 前のファーム | y5 の最後の版 (feature/picoruby-sync、gem なし) | y4b の版 (67e285c1) |
| 焼いた版 | 38c88ed2 の開発のビルド | 同じ |
| 焼き方 | MCP の flash (keep_home、serial) = `flash:keep_home_serial`。/home は控えて戻した。測った後に道具を外した版を app だけ焼いた | `FMRB_HW_TARGET=NARYAv4 BUSID= HOST= rake flash:app_sync` (WiFi で storage の差分 5 ファイル) |
| 起動 | crash の印 0、起動 1 回。内蔵 RAM は y4b と同じ (2.1) | crash の印 0、起動 1 回。内蔵 RAM は y4b と同じ (3.1) |
| gem の確かめ (42 項目) | 42/42 ok | 42/42 ok |
| Task の中の Fiber (3 つ) | 3/3 ok | 3/3 ok |
| regress:checkpoint | 流せない (WiFi の設定が無い。y4b と同じ) | ok (standard・mruby・板の場面。4 章) |
| 532 KB の区画 (Board Tour) | 開いた直後 321,704 (59.1%)、コンパイル直後 329,648 (60.5%)、実行中 365,616 (67.1%)、巡回の終わり 381,056 (69.9%) | (P4 は普通の区画が 1 MB。対象外) |
| PSRAM のヒープの空き (アプリ 3 つ) | 1,253,616 (y5 1,286,384、-32,768) | — |
| 速さ・JSON (y4b の後の版と比べ) | loop・fib・so_lists・hash は同じ。bytes 747 → 861、json_parse 335 → 400 ms (y5 の rec の 859・408 と同じ) | 同じ (json_parse 203 → 206 ms) |
| 止まる条件 | 当たらない (区画は最大 69.95%) | 当たらない |

## 1. 手順

- 2 台は USB ホスト PC のローカル (local) で、書き込み・シリアルの capture・シリアルのファイル転送をそちらで動かした。
  WSL に usbip-client が無いので lend + attach はできず、`fmrb_remote_usb.rb` の `status`・`list` も同じ理由で動かない
  (`local`・`lend`・`power`・`capture`・`run`・`fetch-log` は動く)。sudo は要らなかった。
- S3 は `local` にした直後にシリアルの口が出ず (15 秒で諦めた)、ポートの電源を入れ直すと通った。
- **regress:boot は流せない** (WSL の口を VID:PID で探す。y4b は lend + attach で流した)。代わりに、USB ホスト PC の capture の
  ログを道具と同じ読み手 (tools/regress/boot_log.rb の `BootLog.parse`・`compare`) に通し、y4b の後の版の結果
  (tmp/regress/boot の json) と比べた。一時的な台本 (コミットしていない) で、最後のブートから 3 回目の周期のダンプまでを切り出した。
  capture のログには到着時刻が無いので、起動の時間は出ない。
- 試験のアプリ (コミットしていない): board_tour (y5 と同じく task_turns の後に y5c_gems・y5c_fiber を足した写し)、
  rand_check・task_turns・vm_methods_bench (flash/app/test のもの)、y5c_gems (y5b 6.5 の 42 項目の写し、行の印を `Y5C`)、
  y5c_fiber (y5 5 章の 3 つの再現の写し、印を `Y5CF`)。S3 にはシリアルのファイル転送で `/app/test` に置き、
  `/etc/system_conf.toml` の `startup_app` を board_tour にして起動し直した。P4 には WiFi で置き、`/app/launch` で
  board_tour を起動した。
- Retro の「開いた直後」は、y5 と同じく fmrb_app.c の VM を開いた所に一時的に 1 行 (`log_pool_usage(ctx, "Y5C after open")`)
  を足した版で測った。測った後に行を消して作り直し、その版を app だけ焼いた (焼いた像に `Y5C` の文字列が無いことを確かめた)。

## 2. NARYAv3 (Retro、S3)

### 2.1 起動 (y4b の後の版との比べ)

最後に焼いた版 (道具なし) の起動 (MCP の flash の後のブート)。基準 (2.1.0 の時代) とは比べていない。

| 項目 | y4b の後 | 今回 | 差 |
|---|---:|---:|---:|
| crash の印・起動の回数 | 0・1 | 0・1 | |
| M1\|boot_start internal | 320,292 | 320,292 | 0 |
| M1\|spawn:system_desktop internal | 177,736 | 177,728 | -8 |
| M1\|ble_ready internal | 137,364 | 136,828 | -536 |
| M1\|debugd internal (最後) | 231,376 | 231,368 | -8 |
| M1\| の psram (全段) | boot_start 1,364,276 | 1,331,508 | -32,768 |
| IRAM free | 143,000 | 142,988 | -12 |
| PSRAM free (起動後のダンプ) | 1,310,456 | 1,277,688 | -32,768 |
| stack の空き status_led (一番少ない) | 900 | 916 | +16 |
| stack の空き system_desktop | 11,516 | 11,508 | -8 |
| VM プール fmrb_kernel (used/peak) | 110,616 / 120,048 | 110,456 / 120,048 | -160 |
| system_desktop (Spinel) | 327,464 / 347,336 | 327,464 / 347,336 | 0 |

- psram の -32,768 は区画を 512,000 → 544,768 B に広げた分 (S3 の区画は静的なので、起動の最初から減る)。y5b 4.2 の見込みどおり。
- ble_ready の -536 は y4b・y4f・y5 の起動でも 131,472〜137,364 と揺れている値で、揺れの中。
- keep_home の後の 1 回目の起動では M1\|debugd が 212,252 (-19,124) と出た。同じ版の 2 回目 (道具入り、Board Tour の起動) と
  最後の版の起動では 231,376・231,368 で、周期のダンプの IRAM free (142,992) も変わらなかった。BLE の広告の始まりと
  デスクトップの初期化が、スナップショットを撮る時点に重なった順番の違いと見ている (ログの行の並びがほかの起動と違う)。

### 2.2 532 KB の区画 (Board Tour)

y5 4 章と同じ測り方 (「実行中」は周期のダンプ、GC の前)。区画は 544,768 B。y5 の rec は 512,000 B の区画の値。

| 時点 | y5 の rec (512,000 B) | 今回 (544,768 B) | 今回の区画で見た y5 の rec |
|---|---:|---:|---:|
| 開いた直後 | 321,872 (62.9%) | 321,704 (59.1%) | 59.1% |
| コンパイル直後 (used) | 329,816 (64.4%) | 329,648 (60.5%) | 60.5% |
| コンパイル直後 (peak) | 364,176 | 364,016 | |
| 実行中 (デスクトップだけの間) | 365,816 (71.4%) | 365,568〜365,616 (67.1%) | 67.2% |
| 実行中 (task_turns の後) | 375,488 (73.3%) | 375,288 (68.9%) | 68.9% |
| 実行中 (巡回の終わり) | 381,224 (74.5%) | 381,056 (69.9%) | 70.0% |

- 使用量は y5 の rec とほぼ同じで、どの時点も -168〜-200 B (core-ext から 7 メソッドを外した分と見ている)。率が下がったのは区画を
  広げた分。y5b 4.1 の見込み (実行中 67.2%、巡回の終わり 70.0%) どおり。
- 一番多いのは巡回の終わり (vm_methods_bench が動いている間) の 381,056 B = 69.95%。7 割の線のすぐ下で、止まる条件には
  当たらない。巡回の終わりは回収の時機で動く値 (y4b 6 章の 2) なので、1 回の巡回で 7 割を少し超えることはありうる。
- ほかのアプリ (大きい区画 1 MB、コンパイル直後の used、y5 の rec → 今回): Kamon 352,928 → 352,760、MML 350,512 → 350,344、
  FlappyDemo 383,040 → 382,872、Task Turns 327,728 → 327,560、VM Methods Bench 357,336 → 357,168 (どれも -168)。
  VM を開いた直後は、どのアプリも 321,704 で同じ。
- VM を閉じるのは 15〜35 ms (y5c_gems 18、y5c_fiber 18)。巡回の間の crash の印 0、起動し直しなし。

### 2.3 PSRAM のヒープの空き

| 時点 | y5 (rec・all・base とも) | 今回 | 差 |
|---|---:|---:|---:|
| 起動直後 (M1\|boot_start psram) | 1,364,276 | 1,331,508 | -32,768 |
| デスクトップ + Board Tour (ダンプ) | 1,298,420 | 1,265,652 | -32,768 |
| アプリ 3 つ (デスクトップ + Board Tour + 大きい区画のアプリ、ダンプと M1\|spawn の psram) | 1,286,384 | 1,253,616 | -32,768 |

- 減ったのは区画を広げた 32 KB だけ。大きい区画のアプリを開くたびに減る量 (12,036 B) は同じ。
- y5b 4.2 の表の「アプリ 3 つを開いた最小 1,213,672 B」は、y5 の実機のログ (rec・all・base) に見当たらない値だった。
  ログの値 (1,286,384) と比べると、今回の 1,253,616 は y5b の見込み (約 1,181,000) より 72 KB 多い。

### 2.4 速さと JSON

vm_methods_bench の 3 回の最良 (ms)。

| 台本 | y4b の後 | y4f の後 | y5 の rec | 今回 |
|---|---:|---:|---:|---:|
| loop | 628 | 628 | 627 | 628 |
| fib(20) | 128 | 128 | 129 | 129 |
| so_lists | 507 | 507 | 506 | 506 |
| hash | 241 | 242 | 242 | 241 |
| bytes | 747 | 710 | 859 | 861 |
| json_parse (10,183 B) | 335 | 321 | 408 | 400 (3 回: 418・400・410) |

- メソッドの少ない 4 つは同じ。bytes と json_parse は y5 の rec と同じ値で、gem を入れる前 (y4b・y4f) より 1〜2 割遅い。
  y5 4 章では版ごとに ±15% 動き (all の方が rec より速い)、64 件のメソッドキャッシュの当たり方がシンボルの番号の並びで変わると
  見ていた。今回 rec と同じ並びの版で同じ値が出たので、揺れではなく版で決まる値と見られる (確かめていない。5 章)。
- json_parse は 3.4.0 の 33,679 ms に対して 400 ms で、約 84 分の 1 は保っている。

## 3. NARYAv4 (P4-Nano)

### 3.1 起動 (y4b の後の版との比べ)

app_sync の後、storage の差分を送り終えてから capture をリセット付きで開き直した起動。

| 項目 | y4b の後 | 今回 | 差 |
|---|---:|---:|---:|
| crash の印・起動の回数 | 0・1 | 0・1 | |
| M1\|boot_start internal | 505,692 | 505,692 | 0 |
| M1\|spawn:Transfer internal | 285,552 | 285,560 | +8 |
| M1\|wifi_rd internal (最後) | 192,668 | 192,660 | -8 |
| IRAM free | 186,812 | 186,792 | -20 |
| stack の空き status_led (一番少ない) | 860 | 860 | 0 |
| stack の空き system_desktop・Services・Transfer | 3,980・5,272・4,972 | 3,984・5,280・4,972 | |
| VM プール fmrb_kernel (used/peak) | 123,696 / 136,984 | 111,136 / 137,032 | (used は回収の時機) |
| system_desktop (used/peak) | 881,128 / 1,034,480 | 881,408 / 1,051,424 | +280 / +16,944 |
| Services | 527,072 / 532,432 | 459,792 / 526,744 | -67,280 (y4e の直し) |
| Transfer | 795,496 / 897,384 | 793,680 / 892,624 | -1,816 |

- 内蔵 RAM は全段で ±数十 B (y5b の regress:size で DIRAM が y5 の rec と同じだったことと合う)。
- Services の -67 KB は Y4e (require の Sandbox がコンパイルの文脈を早く返す直し) の分。
- 焼いた直後の起動 (storage の差分を送っている間) では、3 回目のダンプの IRAM free が 182,148 (-4,664) だった。続くダンプは
  168,740〜185,364 と動いており、WiFi で 98 万 B を受け取っている間の一時的な分。開き直した後は上の値。
- 開き直した後の 3 回目のダンプで、system_desktop の行が used 1,482,328・free 1,381,104 (足すと区画 1,572,864 を超える) と
  出た。前後のダンプは 881,408 前後で、次からも 881,776〜882,136。周期のダンプが VM の統計を読む間に動いた読み違いと
  見ている (落ちていない。追っていない。5 章)。

### 3.2 gem・Fiber・VM プール

Board Tour (`/app/launch` で起動、P4 の普通の区画は 1 MB)。コンパイル直後の used (y4b の後 → 今回):
Board Tour 347,040 → 335,608、Kamon 369,560 → 358,760、MML 366,888 → 356,280、FlappyDemo 399,272 → 388,936、
Rand Check 360,104 → 349,040、Task Turns 345,168 → 333,568、VM Methods Bench 373,888 → 363,200 (どれも -10.3〜-11.6 KB。
y4f のメソッドの表を縮める直しの -19 KB と、gem の +7.7 KB 前後)。crash の印 0、VM を閉じるのは 17〜48 ms。

### 3.3 速さと JSON

| 台本 | y4b の後 | 今回 |
|---|---:|---:|
| loop | 571 | 573 |
| fib(20) | 108 | 107 |
| so_lists | 560 | 532 |
| hash | 298 | 307 |
| bytes | 589 | 582 |
| json_parse (10,183 B) | 203 | 206 (3 回: 276・206・208) |

P4 では bytes・json_parse も y4b と同じ (Retro の 2.4 の遅さは出ていない)。

## 4. gem・Fiber・checkpoint

### 4.1 gem の確かめ (42 項目)

y5b 6.5 の 42 項目 (eval 4・enum-ext 8・hash-ext 5・object-ext 3・numeric-ext 6・compar-ext 1・data と struct 2・catch 1・
enumerator と lazy 4・Regexp が無いこと 1・ブロックなしで Enumerator 4・Task の中の Fiber 3) を、試験のアプリ y5c_gems で
1 回ずつ流した。**2 台とも 42/42 ok**。`eval` のエラーに元のファイル名と行 (`y5file.rb:12`) が出ること、`Dir.foreach("/app")` の
ブロックなしも実機で通った。

### 4.2 Task の中の Fiber (doc/reference/mruby_task_fiber.md の 3 つの再現)

| 再現 | NARYAv3 | NARYAv4 |
|---|---|---|
| 1. `Fiber.current` と `Enumerator#next` (アプリの本体と新しい Task)、終わりに VM を閉じる | ok (next 10,20 / 1,2,3、閉じるのに 18 ms) | ok (閉じるのに 23 ms) |
| 2. Fiber が動いている間にタイムスライスが尽きる | ok (Fiber の中にいる間に相手の Task が 3,929 回進んだ。Fiber も最後まで) | ok (3,330 回) |
| 3. Task の中で `Fiber#transfer` で出て戻る | ok (残りが走る) | ok |

y5 の Retro の値 (2. で 3,941・3,961 回) と同じ程度。P4 での確かめは今回が初めて。

### 4.3 regress:checkpoint BOARD=naryav4

`rake regress:checkpoint BOARD=naryav4 WEB=0` (BOARD_IP と BOARD_LOG を与えた。y4b と同じ)。

- 1 回目 (4.7 分): standard・mruby のネイティブ版の場面は全部 ok (5083 names alike は y5b と同じ)。板の場面は
  「board out: no image there」で落ちた。板のログでは `checkpoint written` が出ていて (像 25,009 B、2 ms で書いた)、
  ネイティブ版の側でも元に戻っていた。BOARD_LOG に、USB ホスト PC の capture のログを 1 秒ごとに rsync で写したファイル
  (ssh を含めて 1 回 2 秒ほど) を与えたため、道具が板の行を読んだ時点でその行がまだ写っていなかった。
- 2 回目 (BOARD_ONLY=1、0.7 分): BOARD_LOG を `ssh <USB ホスト PC> tail -F` で流し込むファイルにして、板の場面だけを流し直し、
  全部 ok: self (像 25,403 B)、in (24,929 B、2,670 ms)、out (25,009 B、A へ戻る)、window、calls (`missing linux_settings`、
  platform esp32)、requires (止まる前に断る)、no answer。
- Retro は流していない (WiFi の設定が無い。y4b 4.4 と同じ)。

## 5. 残件・見立て

- **Retro の bytes・json_parse が gem を入れる前より 1〜2 割遅い** (2.4)。P4 では出ていない。y5 の見立て (メソッドキャッシュの
  当たり方がシンボルの番号の並びで変わる) が当たっているなら、キャッシュの索引の作り方の問題で、gem の中身の問題ではない。
  確かめるなら Retro で台本ごとにキャッシュの当たり外れを数える。
- **regress:boot と checkpoint の板の場面が、USB ホスト PC のローカルの板を直接読めない** (y4b 6 章の 4 と同じ)。今回は
  boot を読み手に通す台本、checkpoint は `tail -F` の写しで回した。道具に `fmrb_remote_usb.rb` の capture を読む口を足せば
  手で回さずに済む。rsync の写しでは checkpoint の板の場面が落ちうる (4.3)。
- WSL の usbip-client が無いので `fmrb_remote_usb.rb status`・`list` が動かない (setup_wsl.sh は sudo が要る)。今回はローカルで
  足りた。
- P4 の周期のダンプで、system_desktop の行が一度だけ辻褄の合わない値になった (3.1)。統計を読む間に動いた読み違いと見ている。
- y5b 4.2 の PSRAM の表の 1,213,672 B は y5 のログに無い値だった (2.3)。y5b を直すなら 1,286,384 B に。
- Retro の巡回の終わり (69.95%) は 7 割の線のすぐ下。アプリを足すなどで巡回が重くなれば超える。

## 6. 後片付けと板の状態

- NARYAv3: 38c88ed2 の開発のビルド (道具なし、app だけ焼き直した)。storage は keep_home_serial で同じ版のもの、/home は
  書き戻した (5 ファイルを送り直し、94 は同じ)。控えは ~/asterism_keys/devices/ の下 (消していない)。`/app/test` の試験の
  アプリ 12 ファイルとディレクトリを消し、`/etc/system_conf.toml` を書き換える前の内容に戻した (MD5 で確認)。最後の起動で
  crash の印 0。capture を止め、lend して、ポートの電源を切った。USB ホスト PC の作業の場所に置いた試験のアプリと設定の
  写しは消した。
- NARYAv4: 38c88ed2 の開発のビルド (app_sync で storage も新しい。古い像の残り 5 ファイル (/cache/app の 598 B) は消していない)。
  /home はそのまま。Board Tour・VM Methods Bench を止め、`/app/test` を消した (checkpoint の道具が置いたものは道具が戻した)。
  capture を止め、lend して、ポートの電源を切った。
- Tab5 には触れていない (USB ホスト PC のローカルのまま)。WROVER は焼いていない。
- 木: fmrb_app.c の一時的な行は消した (`git status` で差なし)。本体の build/ は NARYAv4 のビルド。

## 親の検収 (2026-12-09)

- コミットは report と索引だけ。実在の値なし。2 台とも電源が切れている。
- Retro の bytes・json_parse が y4b より 1〜2 割遅いのは、y5 の rec と同じ値なので gem を足したことに伴う見込み。develop (JSON.parse 33.7 秒) と比べれば十分速い。原因の確かめは残件として、取り込みの判断の材料としてユーザに伝える。
