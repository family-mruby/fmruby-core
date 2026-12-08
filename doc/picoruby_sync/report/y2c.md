# Y2c の報告: ブラウザ版と ESP32 のビルドを通す (2026-12-08)

> 状態: 完了 | 更新: 2026-12-08 | ブラウザ版が上がりエディタに打てる。regress:checkpoint (ブラウザ版の場面込み)・regress・regress:screens が通る。ESP32 の 5 機種のファームがビルドでき checkpoint の表が作れる。内蔵 RAM が libmruby で約 7 KB 増えた (原因は `$!`、5 章。直し方は親の判断)

指示は ../instruction_y2c.md。直前の段は y2a.md・y2b.md、棚卸しは y1.md・y1_b.md・y1_c.md。

## 0. まとめ

| 項目 | 結果 |
|---|---|
| ブラウザ版のビルド (`rake wasm:mruby`・`wasm:web`) | 手を入れずに通った。hosted.cmake の 2 つの道は Y2b で入っていた。wasm.rake の `emar d ... allocf.o` は消すものが無くなっていたので外した (1 章) |
| ブラウザ版の起動 | `web_up` で上がる。Shell に打てる、エディタを開いて 2 行打てる (構文の色付けも出る)、mruby のアプリ (task_turns) が起動する |
| `rake regress:checkpoint` (WEB=0 なし) | standard・mruby・web (standard) とも ok (4.7 分)。2 章 |
| ESP32 のビルド | NARYAv3・TAB5・NARYAv4 は `rake build:esp32` が通る。ATOMS3R・STICKS3 はファームが通り、storage の像だけが手元の git に入らないファイルで溢れた (3.2)。直したのは CMake に picoruby-random の esp32 の port を足しただけ |
| checkpoint の表 | 5 機種とも `rake build:esp32` の中で作られた (3.3)。表は tmp/ に作られ git には入らない |
| `rake regress` | host 44/44、描画の記録 312/312 |
| `rake regress:screens` | 35/35 (modern 9・retro 9・web 5・native 7・native-keys 5、9.7 分) |
| 流していないもの | regress:size・regress:run (指示どおり)。実機は使っていない |

親に判断してほしいこと:

1. **内蔵 RAM が libmruby で約 7 KB 増えた** (S3 で +7220 B、P4 で +7464〜7696 B)。新しい mruby-compiler が rescue と
   ensure のたびに `$!` を読み書きし、`$!` は C の名前の付いた presym を持たないので、それを含む irep のシンボルのリストが
   const にならず .data (内蔵 RAM) に置かれる。直し方の案と、上書きが増えることは 5 章。止まる条件 (リンクが通らない)
   には当たらないので、手を入れずに記録だけした。
2. ATOMS3R・STICKS3 の app の区画の空きが 3% (約 150 KB) まで減った (3.1)。

## 1. ブラウザ版

- `rake wasm:mruby`・`rake wasm:web` は手を入れずに通った。y2a の残件の hosted.cmake (dir_hal_features.h と Prism の
  生成ヘッダの道) は Y2b でネイティブ版のために足したものがブラウザ版にも効いていた。
- **wasm.rake の `emar d ... allocf.o` を外した**。上流の picoruby-mruby の mrbgem.rake は `PICORB_ALLOC_ESTALLOC` の
  とき allocf.c を libmruby に入れない (family_mruby_wasm.rb はこれを定義する)。作った libmruby.a に allocf.o は無く、
  `emar d` は何も消さずに通っていた。注釈ごと外し、理由を注釈に残した。
- 自給の tick の vm.c (MRB_TASK_TICK_SELF_SUPPLY) はブラウザ版とネイティブ版が既定で使う。ブラウザ版で Shell・
  エディタ・mruby のアプリが動き、regress:checkpoint の turns (ネイティブ版、自給) が 10 歩を 1.2 秒で進めた。
- web_up の後、エディタを開いて `x = "ab"` と `x.` を打った。文字は入り、文字列に色が付いた。補完の一覧は出して
  いない (補完を出す操作をしていない)。

## 2. regress:checkpoint

`rake regress:checkpoint` (ブラウザ版の場面込み、SIM なし): ok (4.7 分)。

- standard: turns 10 歩 1202 ms、restart・wait・refused・file refused・window・self・self refused・shell・move・
  move refused・move no answer・window move・window theme・widget ground・language・requires・machine と、Asterism の
  move・shell・requires・not allowed・no answer・late・given up まで全部 ok (118 秒)。
- mruby: 同じく全部 ok (119 秒)。
- web (standard): web move (ネイティブ版 → ブラウザ版 → 戻す、どちらも次の 1 歩から続く、運ぶ 42 ms・30 ms)、
  web calls (`missing` に linux_settings)、web requires (止める前に断る)、web late (A で続き、ブラウザ版の写しは
  止まる) が ok (23 秒)。
- イメージの大きさ: カウンタ 24929 B、Window 34075 B。

1 回目は落ちた: 流している途中に components/picoruby-esp32/CMakeLists.txt を直したので、ネイティブ版の起動の道具が
「ビルドより新しいソースがある」と断った (道具の正しい動き)。直さずにもう一度流して通った。

## 3. ESP32

### 3.1 機種ごとの結果と大きさ

どれも開発のビルド (`rake clean_all` の後に `FMRB_HW_TARGET=<機種> rake build:esp32`)。大きさは build/ の map を
`python -m esp_idf_size` (idf.py size と同じ) で読んだもの。build:esp32 のログには要約が出ないので、ビルドの後に
同じイメージの中で読んだ (regress:size は流していない)。

| 機種 | ビルド | D/IRAM (静的) | app の bin | app の区画の空き |
|---|---|---|---|---|
| NARYAv3 (S3) | 通る | 128771 B (.data 30108・.bss 14200・.text 84463)、IRAM 16384 (100%) | 0x6f7e00 (7306752) | 0x108200 (13%) |
| TAB5 (P4) | 通る | 137368 B (.data 22212・.bss 29724・.text 85432) | 0x71a750 (7448400) | 0xd58b0 (11%) |
| NARYAv4 (P4-Nano) | 通る | 132842 B (.data 22148・.bss 25172・.text 85522) | 0x715540 (7427392) | 0xdaac0 (11%) |
| ATOMS3R (S3) | ファームは通る、storage の像が溢れる (3.2) | 117831 B (.data 29960・.bss 19304・.text 68567)、IRAM 16384 (100%) | 0x5580a0 (5603488) | 0x27f60 (3%) |
| STICKS3 (S3) | 同上 | 118611 B (.data 30392・.bss 19312・.text 68907)、IRAM 16384 (100%) | 0x55baf0 (5618416) | 0x24510 (3%) |

フラッシュ (Used Flash): NARYAv3 7175592 (.text 4617800・.rodata 2557536)、TAB5 7339946 (4396146・2942740)、
NARYAv4 7316808 (4375672・2940084)、ATOMS3R 5488372 (3237804・2250312)、STICKS3 5502524 (3242564・2259704)。

test/regress/size_baseline.json との差 (参考。基準は版を上げる前の別のコミットで、NARYAv3・TAB5 は 4452d6c5、
ATOMS3R・STICKS3 は 4e7e7e61、NARYAv4 は 6f7b5848。追従と関係のない develop の変化も入るので、正しい比べ方は
Y4 の regress:size):

| 機種 | D/IRAM | app の bin | libmruby.a の DIRAM | libmruby.a のフラッシュ |
|---|---|---|---|---|
| NARYAv3 | +7224 | +362416 | +7220 | +271183 (Data +166867・Code +104316) |
| TAB5 | +7672 | +372736 | +7696 | +274116 |
| NARYAv4 | +7646 | (基準が古い) | +7464 | +673002 (基準が古い) |
| ATOMS3R | +3668 | +594848 | +7180 | +112307 |
| STICKS3 | +4084 | +595008 | +7588 | +112540 |

- どの機種でも内蔵 RAM の増えは libmruby.a の分 (約 7.2〜7.7 KB) で、ほぼ全部が 5 章の `$!` (ATOMS3R・STICKS3 の
  全体の差が小さいのは、基準の後に libmain.a の DIRAM が別に 4 KB 減っているため)。
- ATOMS3R・STICKS3 の app の区画は 5.5 MB で、空きが 3% (約 150〜160 KB)。libmruby のフラッシュの増え (約 112 KB) が
  効いている。Y5 で gem を足すとこの 2 機種から溢れる。
- ESP32 の内蔵 RAM が足りずにリンクが止まることは無かった。

### 3.2 ATOMS3R・STICKS3 の storage の像 (追従と関係なし)

`rake build:esp32` は storage の像 (littlefs、2.5 MB) を作る所で `LFS_ERR_NOSPC` で止まった。像に入るのは flash/ と
flash_local/ の作業ツリーの中身で、この PC には git に入らないもの (.gitignore の flash/app/usr に AREA512 の
アプリが 11 個・約 670 KB、flash_local/ が約 460 KB、build/storage_root は全部で 3.1 MB) がある。追従はこれらに
触れていない。利用者のファイルなので消さず、ファームだけを `idf.py app` (同じコンテナ・同じ引数で、対象だけ app)
で作って確かめた。git に入っている分だけなら 2.0 MB ほどで収まる見込み (数えただけで作ってはいない)。

### 3.3 checkpoint の表

`rake build:esp32` の中で `checkpoint:table` が機種ごとに作る (tmp/ckpt_table/<機種>/、git に入らない)。
lib/upstream/family_mruby_ckpt_table.rb は手を入れずに通った。

| 機種 | 名前 | snapshot | mrblib の irep | 基準がプールに取る大きさ (ホスト) |
|---|---|---|---|---|
| NARYAv3 | 4912 | 1407 | 2042 | 116168 B (作る間はさらに 30360 B) |
| TAB5 | 4952 | 1415 | 2076 | 117640 B (同 30416 B) |
| NARYAv4 | 4952 | 1415 | 2076 | (TAB5 と同じ構成の表) |
| ATOMS3R | 4831 | 1398 | 2032 | |
| STICKS3 | 4855 | 1404 | 2050 | |

### 3.4 y1・y2a の残件

| 残件 | 結果 |
|---|---|
| CMake が src/machine.c を別にコンパイルしている件 | シンボルは二重にならない。CMake の側は `PICORB_VM_MRUBY` も `PICORB_ALLOC_ESTALLOC` も持たないので、その object には `debug_printf` だけが入る。libmruby の machine.o (alloc.c と mruby/machine.c を含む) が先に `debug_printf` を出すので、CMake の object はリンクで引かれない (map で確認: `debug_printf` は libmruby.a(machine.o))。今は無害な重複。リンクの順が変わると二重定義になりうるので、Y4 で CMake の側から外すか決める (ソースはどちらにしても libmruby で組まれる) |
| picoruby-random の esp32 の port | `components/picoruby-esp32/CMakeLists.txt` の PICORUBY_SRCS に `picoruby-random/ports/esp32/random.c` を足した。`mrb_hal_urandom` (libmruby の random.o) → `picorb_random_bytes` (libpicoruby-esp32.a の random.c.obj) がつながることを map で確認 |
| 新しい sleep の API | Family の ports/esp32/machine.c の `Machine_sleep_timer`・`Machine_sleep_gpio` は上流の esp32 の版と同じ (違いは `delay_ms` の `pdMS_TO_TICKS` と `Machine_get_config_int` の Family の 2 つだけ)。include/machine.h の宣言と型が合い、5 機種でコンパイルとリンクが通る |
| tick と新しい vm.c の確かめの場所 | 4 章 |

## 4. FreeRTOS の tick と新しい vm.c の確かめの場所 (コードを読んだ結果)

ESP32 の既定は自給でない (`FMRB_TASK_SELF_TICK` が空)。mruby-task の freertos の task_hal.c の上半分
(`mruby_tick_task`、別の FreeRTOS タスク) が `MRB_TICK_UNIT` ごとに VM ごとの数を進め、タイムスライスが尽きると
`switch_requests_async` を増やしてから `mrb->task.switching = TRUE` を立てる。VM はこれを確かめの場所で読む。

- `switching` は mruby.h で `volatile mrb_bool`。確かめの場所 (`RETURN_IF_TASK_STOPPED`) は毎回これを読み直すので、
  別のコアが立てた値を取りこぼすことはない (遅れるだけ)。下半分 (`mrb_tick` の適用) は VM のスレッドで行う形の
  ままで、変わっていない。
- 前は命令ごとに読んでいたのが、取られた飛び・メソッドとブロックの入口・C 関数の戻り・`mrb_vm_exec` の入口だけに
  なった。Ruby のコードが時間を使い続けるには必ずこのどれかを通る (ループは後ろへの飛びかブロックの入口を通る。
  飛びの無い直線の命令列は irep の長さで上が決まる) ので、タイムスライスの切れ目に気づくのが遅れる幅は
  「確かめの場所の間の命令の数」までで、ESP32 でもマイクロ秒の桁と見込む。
- 長い C の関数 (大きな配列の sort など) の間は前も今も切り替わらない。C の境を越えた所では切り替えない判定
  (`mrb_task_across_c_boundary`) は Y2b で見たとおり。
- 読んで分かった不安 (Y4 で実機で確かめるもの):
  1. 自給 (`FMRB_TASK_SELF_TICK=1`) を ESP32 で使うときは、`MRB_TASK_SELF_TICK_INTERVAL` (65536) の意味が
     「命令の数」から「確かめの場所の数」に変わり、呼び出しが前より間遠になる (y2a の 2 章)。ESP32 は既定で
     自給を使わないので、既定の構成には響かない。
  2. Xtensa の 2 コアで `volatile` だけの受け渡しは、見えるまでの遅れはあっても失われはしない。前の vm.c と同じ前提。
  3. regress:checkpoint の turns (Task が `Task.pass` で 10 歩を進める) はネイティブ版の自給で通っている。上半分の
     タスクがいる ESP32 では Y4 の regress:boot と regress:checkpoint BOARD= で見る。

## 5. 内蔵 RAM の増え: `$!` のシンボルのリスト (見立てと違った点)

y1 は内蔵 RAM の変化を Y4 で測るとしていた。ESP32 のビルドの size-components で libmruby.a の DIRAM だけが
約 7 KB 増えていたので、--files で中身を見た。

- 増えたのは gem の gem_init.o (mrblib の irep を C にしたもの) の .data で、全部の gem で 7712 B (S3)。
- 中身は irep のシンボルのリスト (`*_syms_N`)。mruby-compiler の cdump.c は、シンボルを C の名前 (`MRB_SYM(...)`・`MRB_IVSYM(...)`・
  `MRB_OPSYM(...)` など、presym の番号を引く macro) で書けるときは表を `const` (フラッシュ) にし、書けないシンボルが
  1 つでもあると表を書き換えられる配列にして、起動のときに `mrb_intern_lit` で埋める。書き換えられる配列は .data に
  置かれ、ESP32 では内蔵 RAM に載る。
- 新しい mruby-compiler (mruby 7ecfbf628c6a からの同期) の codegen.c は、**rescue と ensure のたびに `$!` を
  保存・設定・復元する** (例外の cause のため)。`$!` は presym には入っているが、C の名前の macro が無い
  (presym.rb は `$` + 識別子なら `MRB_GVSYM__名前`、演算子なら `MRB_OPSYM__名前` を作るが、`$!` はどちらにも当たらない)。
  このため rescue・ensure を持つ irep のシンボルのリストが全部 const でなくなった。
- 数えた結果 (NARYAv3 の生成物): 書き換えられるシンボルのリストは全部で 7732 B、そのうち `$!` を含むものが 7456 B、
  **`$!` だけが理由で const でないものが 7032 B**。`mrb_intern_lit(mrb, "$!")` が 123 か所。ほかの理由
  (`$stdout`・`$LOAD_PATH` など識別子の gvar。cdump.c に gvar の枝が無い) は前からあり、約 300 B。
- 実行のときの irep (アプリの .rb をその場でコンパイルするもの) は VM のヒープなので関係ない。

直し方の案 (どれも利用者から見た動きは変わらない。上書きが増えるので親の判断を待つ):

- (a) `$!` に C の名前を与える: presym.rb (`OPERATORS` に `"$!"` と名前を足す)、include/mruby/presym/scanning.h
  (その名前の scanning の macro)、cdump.c (演算子の表に `$!`) の 3 つ。cdump.c は既に上書きしているので、増える
  写しは mruby 本体の 2 ファイル。約 7 KB が戻る。
- (b) (a) に加えて、cdump.c に `$` + 識別子の gvar の枝 (`MRB_GVSYM(name)`) を足す。さらに約 300 B 戻る。cdump.c の
  上書きの中だけで済む。
- (c) 上流 (mruby・picoruby の mruby-compiler) に出す。上流でも `mrbc -B` の出力は同じく書き換えられる配列になる
  (組み込みで .data が内蔵 RAM に載る機種で効く)。
- (d) 手を入れずに受け入れる。

## 6. regress:screens

`rake regress:screens`: 35 passed / 0 failed (modern 9/9、retro 9/9、web 5/5、native 7/7、native-keys 5/5。9.7 分)。
sim (Retro・Modern)・ブラウザ版・ネイティブ版が上がり、エディタの 1 打鍵とアプリの開け閉めが通る。最後に
`rake regress` (host 44/44、描画の記録 312/312) も流した。

## 7. 撤回した仮説・踏んだ罠

- 「ESP32 で picoruby-random の port が無いとリンクで止まる」(y1_c) は確かめていない。リンクの前に足したので、
  足さなかった場合は見ていない。
- 「src/machine.c を CMake と libmruby の両方で組むとシンボルが二重になる」(y1_b の心配) は起きなかった。3.4 の理由。
- regress:checkpoint を流している間に CMakeLists.txt を直すと、ネイティブ版の起動の道具が古いビルドとして断る。
  検証を流している間は木を変えない。
- build:esp32 のログには idf.py の size の要約は出ない (出るのは bin の大きさと区画の空きだけ)。大きさは
  `python -m esp_idf_size build/fmruby-core.map` を同じイメージで流して読む。

## 8. 残件

Y4:
- 5 章の `$!` の直し方 (親・ユーザの判断)。regress:size で同じコミットの基準と比べ直す。
- ATOMS3R・STICKS3 の app の区画の空き (3%)。Y5 で gem を足す前に見る。
- CMake の src/machine.c (3.4)。
- 実機: regress:boot (Retro・P4)、regress:checkpoint BOARD=naryav4、自給の間隔、`Kernel#rand` の揃え方、
  `MRB_USE_REDUCTION`、P4 の JSON.parse の前後 (y2a・y2b の残件のまま)。
- tick と確かめの場所 (4 章の 3 つ) を実機で。

その他:
- ATOMS3R・STICKS3 の storage の像は、この PC の git に入らないファイルで溢れる (3.2)。リリースの像の作り方
  (git に入っている分だけ) では起きない見込みだが、手元で `rake build:esp32` を通すには flash/app/usr と
  flash_local/ の中身の置き方を利用者が決める。

## 9. コミット

fmruby-core (feature/picoruby-sync):

1. `build(wasm): drop the allocf.o removal from libmruby`
2. `build(esp32): compile picoruby-random's esp32 port`
3. `docs(picoruby_sync): report on the browser build and every ESP32 board` (この文書)

mruby-checkpoint にはコミットしていない (表の作り方も gem も変えずに通った)。

## 親の検収 (2026-12-08)

- 差分: CMake の 1 行 (picoruby-random の esp32 の port) と wasm.rake の allocf.o の削除をやめたことだけ。範囲の外の変更なし、個人の値なし。
- 親が `rake regress` を流し直した: 通過。
- 内蔵 RAM の約 7 KB 増 (`$!`) は、ユーザの決まり (内蔵 RAM は増やさない) に従い Y3 で (a)+(b) の形で戻す。利用者から見た動きは変わらない。上流に出すか (c) は戻した後にユーザに聞く。
