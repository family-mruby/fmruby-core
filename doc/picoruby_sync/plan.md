# 上流の picoruby・mruby に追従する

> 状態: 進行中 | 更新: 2026-12-10 | Y1〜Y6 済、3.5.0 で公開 (2026-12-09)。Y7 (3.5.1): Prism 2 でアプリのコンパイルがスタックを溢れさせた件を直して公開。一連で得た知見は「追従で得た知見」の章。残件 (低優先度) は末尾

## 目的

手元の picoruby (と、その中の mruby) を上流の master に追従させ、上流で入った直しと機能を
Family mruby に取り込む。あわせて、アプリから使える gem の構成を上流の標準に寄せる。

## 今の状態 (2026-12-08 に調べた)

| もの | 手元 | 上流 | 差 |
|---|---|---|---|
| picoruby | `c932f70b` (2026-07-11) | master `5041715` | 718 コミット |
| mruby (picoruby-mruby/lib/mruby) | `f56d44ecc` (2026-07-11) | `f601369` (2026-12-03、上流の picoruby が使う版) | 2574 コミット |
| mruby-compiler | 手元の pin | `27a47f9` (2026-12-03) | case/in の直し `a2c72afb` を含む |

- 上流のリリースのタグは 4.0.5 (2026-09-29) が最新。下に挙げる手当ての多くは 10-11 月なので、タグでは足りない。
- 前回の追従は c14aa4400 → c932f70b (2026-07-12〜16、doc/archive/work_picoruby_merge)。

### Family mruby が上流のファイルを上書きしている所

`lib/upstream/patch` (50 ファイル) と `lib/upstream/replace/picoruby-machine` (21 ファイル)、計 71。
`rakelib/setup.rake` の setup タスクが写す。

| まとまり | ファイル | 中身 |
|---|---|---|
| mruby 本体 | src/vm.c・gc.c・numeric.c・string.c、include/mruby.h | checkpoint の安全点と GC の根 ("fmrb: checkpoint")、時間の区切りの自給 ("fmrb: self-supplied timeslice")、取り込んだ直し ("fmrb: backport") |
| mruby-task | src/task.c・task_queue.c・gc.c、include/task.h、ports/freertos・posix の task_hal.c、hal-posix-task | checkpoint の切り替えの数・安全点、FreeRTOS の tick、直し (印つきの箇所が task.c だけで 12) |
| picoruby-mruby | mrbgem.rake、include/hal.h、src/alloc.c・file_ext.c、lib/estalloc/estalloc.c、mruby-dir・mruby-io | 複数 VM の estalloc、ファイル |
| コンパイラ | codegen.c・compile.c・ccontext.c・cdump.c・prism_xallocator.h | case/in の直し、NULL の確認、タスクごとの prism の確保、mrblib の表を flash へ |
| picoruby の gem | eval・json・require・sandbox・yaml・env・gpio・i2c・socket (7)・net-http・net-websocket・mbedtls、lib/picoruby/build.rb | 直し・ESP32 向け・ビルドの速さ |
| 丸ごと置き換え | picoruby-machine | Family mruby の HAL |

### ほかの pin (mruby の中身に依存するもの)

- `MRUBY_CHECKPOINT_PIN` (mruby-checkpoint): VM の構造体の並びと安全点に依存する。checkpoint の表 (`family_mruby_ckpt_table.rb`) も作り直しになる見込み。
- `PICORUBY_TI_PIN` (型の情報)、`PICORUBY_ASTERISM_ZENOH_PIN`・`ASTERISM_PIN`。
- Spinel (vendor/spinel): カーネル・エディタ・Spinel のアプリが mruby の C API を呼ぶ。API の変化を受ける。

## 追従で得られるもの

1. **JSON が速くなる**。上流の `json.rb` は、文字の番号でなくバイトの位置 (`getbyte`・`byteslice`) で読む形に
   書き直された (2026-09〜11)。同じホストの VM で、日本語を含む 9792 バイトの registry.json の `JSON.parse` が
   45.5 ms → 1.5 ms。手元の版は UTF-8 の文字の番号で読むので、長さの 2 乗で遅くなる
   (P4 で 2858 バイトに 7.6 秒、doc/app-distribution/report/p5_perf.md)。上流はさらに picoruby-aot で
   C にする指定 (`spec.aot = true`、pico2 で 4 倍)。
2. **Task の中で Fiber が使える**。上流の mruby-task が Task の中の Fiber を手当てした
   (`task_abandon_fibers`・`task_release_fiber`、README の「Relationship with Fiber」)。
   doc/reference/mruby_task_fiber.md の 3 つの壊れ方の元。`mruby-enumerator`・`mruby-enum-lazy` も入れられる。
3. **mruby 本体の 5 か月分の直し**。いま 1 つずつ写している "fmrb: backport" の多くが要らなくなる。
   コンパイラの codegen.c の写し (case/in) は、上流の mruby-compiler が `a2c72afb` を含むので外せる。
4. **上流の標準の gem** (11 月に足されたもの): `picoruby-regexp`、`mruby-encoding`、`picoruby-random`、Enumerator。
5. **上流に PR を出しやすくなる**。手元が上流と近ければ、見つけた不具合を上流で再現する手間が減る。
6. **picoruby-aot** (Spinel を型の判定に使い、gem の Ruby を mruby の C の関数にする)。Family mruby の Spinel の
   使い方と比べる材料になる (取り入れるかは範囲外、Y5 で調べるだけ)。

## 方針

- 前回 (work_picoruby_merge) の進め方を使う。正は lib/upstream と setup タスクで、submodule の作業ツリーは
  最後に新しい pin のきれいな状態に戻す。上書きは 1 ファイルずつ状態を付けて追う。
- 上書きは**減らす方向**で作り直す。上流で直った "fmrb: backport" は捨て、残すのは
  checkpoint・時間の区切りの自給・ESP32 と Family mruby の HAL だけを目指す。
- 版を上げる作業 (Y2-Y4) の間は、ほかの本体の作業を止めるか、別のブランチで進める。
  実装はサブに任せ、親が検収する (fmrb-dev-flow 4 章)。sim・実機は 1 組なので、検証を伴うサブは並べない。
- gem の構成 (Y5) は、版を上げた後に 1 つずつ足して測る。足すたびに、アプリごとの VM プール
  (`regress:run`) とファームの大きさ (`regress:size`) の増え方を表にし、入れるものはユーザが選ぶ。

## 段

### Y0: json.rb だけ先に差し替える (版を上げる前、小さい)

- `lib/upstream/patch/picoruby-json/mrblib/json.rb` を上流の master の版にする。手元の写しにある
  「ブラウザ版の Regexp」の扱い (doc/reference/picoruby_upstream_pr_candidates.md の 2026-09-02) が要るかを見る。
- 今の mruby で動くかを確かめる (上流の新しい mruby にだけある前提を使っていないか)。
  `rake regress` と、JSON を使う所 (店の道具・Asterism・チャット・AI のアプリ) の確認。
- P4 で、日本語を含む registry.json (約 10 KB) の `JSON.parse` を測る (前と後)。
- 追従と一緒に出す (2026-12-08 ユーザ決定)。作業は Y2 の中で最初に行い、P4 の前後の値を残す。

### Y1: 棚卸し (調べるだけ、コードは変えない)

- 71 の上書きを、上流の新しい版と照らして 1 つずつ分ける: **要らない** (上流で直った・同じことをしている)、
  **作り直す** (上流が変わったので当て直す)、**そのまま**。印つきの箇所 ("fmrb: checkpoint" など) ごとに、
  上流の対応する箇所を読む。
- mruby の 2574 コミットのうち、VM・GC・Task・構造体の並び・C API の変化を拾う。checkpoint・Spinel・
  picoruby-ti・asterism が受ける影響を洗う。
- 上流の gembox と mrbgem.rake の変化 (gem の名前・置き場・依存) を拾う。
- 結果を report/y1.md に書き、Y2-Y4 の作業量の見積もりを出す。見積もりを見て、着手の時期をユーザが決める。

### Y2: 版を上げて、上書きを当て直す

- 作業ブランチで picoruby と mruby・mruby-compiler の pin を上げ、Y1 の表に従って上書きを作り直す。
- 先に sim (Linux) が上がるところまで。次にブラウザ版・ネイティブ版、最後に ESP32 の 4 機種のビルド。
- mruby-checkpoint の pin と checkpoint の表を新しい mruby に合わせる。

### Y3: 周辺を合わせる

- Spinel のカーネル・エディタ・アプリ (mruby の C API を呼ぶ所)、picoruby-ti、asterism・zenoh、
  Family mruby の gem (lib/gems) の C を、新しい mruby の API に合わせる。

### Y4: 確認

- `rake regress:full` (sim・ブラウザ版・ネイティブ版・size・VM プール・相手のいる通し)。
- 内蔵 RAM とファームの大きさが基準から増えていないか (doc/reference/internal_ram_budget.md)。増えたら手当て。
- checkpoint の試験 (`regress:checkpoint`)、実機の起動 (`regress:boot`) を Retro と P4 で。
- doc/reference/mruby_task_fiber.md の 3 つの再現を新しい mruby で流し直す (Y5 の Fiber の判断の材料)。

### Y5: gem の構成を上流に寄せる

1 つずつ足して測り、表にしてユーザが選ぶ。

| 候補 | 価値 | 備考 |
|---|---|---|
| `mruby-eval` (picoruby-eval を替える) | 高い | エラーに元のファイル名と行、文字列の instance_eval・class_eval。picoruby-eval の写し (3.4.0 の直し) が要らなくなる |
| `mruby-enum-ext` | 高い | sort_by・sum・group_by・each_slice ほか |
| `mruby-hash-ext` | 高い | dig・fetch・slice・transform_values ほか |
| `mruby-object-ext` | 高い | instance_exec・tap・then |
| `mruby-numeric-ext` | 中 | even?・odd?・positive?・digits ほか |
| `mruby-compar-ext` | 中 | clamp (上流の標準には無い) |
| `mruby-data` / `mruby-struct` | 中 | Data.define / Struct (struct は上流の標準には無い) |
| `mruby-catch` | 中 | catch / throw (上流の標準には無い) |
| `mruby-fiber`・`mruby-enumerator`・`mruby-enum-lazy` | 中 | Y4 で 3 つの再現が通ったら。doc/reference/mruby_task_fiber.md の決まりを改める |
| `picoruby-regexp` | 文字列のアプリには高い | 大きさを別に測る。Modern だけにするかも判断 |

- `picoruby-fmrb-core-ext` (C で足したメソッド) のうち、上の gem と重なるものは外す。
- picoruby-aot は、JSON の速さと Family mruby の Spinel との関係を調べるだけにする (取り入れは別のテーマ)。

### Y6: リリース

- 機能を足した版として出す。リリースノートの Highlights に、Fiber・Enumerator・足した gem・JSON の速さを書く。
- family-mruby-apps の app-guide と skill の「無いもの」の一覧 (picoruby の地雷) を直す。

結果 (2026-12-09): 3.5.0 として公開。リリースの CI で `.deb` だけがリンクに失敗した (ネイティブ版は PSA を
有効にしていて、新しい picoruby-mbedtls の設定が `mbedtls_ms_time` を移植先に求める)。
`native/net/mbedtls_ms_time.c` を足し、fmruby-core の 3.5.0 のタグを打ち直して、落ちたジョブだけ流し直した。
手元のネイティブ版のビルドでは出ず、`rake native:deb` でしか出ない。

### Y7: 3.5.1 (コンパイルのスタック)

3.5.0 の後、P4-Nano で 17 KB のアプリ (Chat) を開くと再起動した。Prism 2 で式の 1 段の入れ子が約 1 KB の
スタックを使うようになり、16 KB のアプリのタスクが、本体の読み込みと `require` のコンパイルで溢れていた。

- `parse_expression_infix` をインライン展開させない差分 (lib/upstream/patch/compiler/prism-infix-noinline.patch)
  を、新しい `setup_patch` (rakelib/setup.rake、git apply) で当てる。
- ESP32 (P4・S3) では、コンパイルの間だけ同じタスクのスタックを PSRAM の 32 KB (システムのプール) へ移す
  (main/app/fmrb_compile_stack.c、仕組みは doc/reference/compile_stack.md)。内蔵 RAM はスタックに使わない。
- 経過・測った値・撤回した案は report/y7.md。regress:full・リリースの構成のビルドを通し、2026-12-10 に 3.5.1 として公開した。

## 追従で得た知見 (Y1〜Y7)

次の追従や、上流の大きな版の取り込みで同じ所を踏まないための要点。詳しくは各 report。

**進め方**
- 正は lib/upstream と setup タスク。submodule の作業ツリーは毎回きれいな pin から写し直す。上書きは 1 ファイルずつ
  「要らない・作り直す・そのまま」の状態を付けて追い (y1)、70 → 48 に減らした (y2a)。上流で直った backport は捨てる。
- 上流のファイルを少しだけ変えたいときは、丸ごとの写し (setup_copy) でなく差分のファイル (setup_patch) にする (y7)。
  差分が当たらなくなったら止まるので、上流が変わったことに気づける。丸ごとの写しは上流の直しを黙って捨てる。
- 版を上げる作業は develop から切ったブランチで行い、実装はサブ、検収は親 (y2〜y5)。
- 比べるのは同じ条件同士 (develop と branch を同じ道具で、y4a)。別のコミットの値の差を結論にしない (y7 7 章)。

**生成物と作り直し**
- 古い生成物が残る所が多い: Prism の submodule の中の Prism 1 時代の生成物、vendor/ti_prism の libprism.a、
  tmp/core_ext (y2a)。lib/ の写しを変えたら `rake clean` (libmruby) (y7)。
- 弱いシンボルを強い定義で置き換えるときは、強い定義のファイルがリンクに入っているかを `nm` で確かめる
  (どこからも参照されない .o は静的ライブラリから拾われない、y7)。

**メモリとスタック (いちばん効いた所)**
- 新しい mruby + Prism 2 は、VM の基礎が増え (GC の頁の段差)、アプリごとに Prism 2 の構文木がソースの 4〜10 倍残った
  (y4a)。コンパイルの文脈 (構文木の arena) をシンボルを写した直後に返すと、アプリの VM プールが 9〜169 KB 減った
  (y4c、sandbox も y4e)。
- 新しいコンパイラは rescue・ensure のたびに `$!` のシンボルのリストを書き換えられる場所に置き、内蔵 RAM を
  食った。const に戻した (y2c・y3)。gem の mrblib の表も同じ形で内蔵 RAM に載りうる (y5 の regexp)。
- Prism 2 は 1 段の入れ子あたりのスタックが大きい (GCC のインライン展開で約 1 KB)。スタックの溢れは、
  端末で大きなアプリを開くまで出ない (sim・ホストの試験はスタックが大きい)。**コンパイラ・パーサの版を
  上げたら、P4・S3 の実機で大きなアプリ (require を含む) を開いて、タスクの余りを見る** (y7)。
- 実行中の Ruby から呼ばれるコンパイル (require・eval) は、VM のフレームの下から始まる。本体の読み込みが通っても
  require で溢れる (y7)。
- IDF の `esp_execute_shared_stack_function` を PSRAM のスタックで使わない (y7、reference/compile_stack.md)。
- IDF の部品を借りると、その部品の変数が内蔵 RAM に入ることがある。regress:size (同じ条件の比較) が見つけた (y7)。

**速さ**
- 新しい mruby はメソッドキャッシュなしだとメソッドの探しが古い版より遅い。ESP32 だけキャッシュなしだったので
  sim では見えなかった。64 件のキャッシュを入れた (y4a・y4d)。Retro は gem を足した後 1〜2 割遅い所が残る (末尾)。
- JSON はバイトの位置で読む上流の json.rb で、10 KB の parse が P4 で 28.4 秒 → 0.2 秒 (y4b)。

**動きの違い (アプリに見えるもの)**
- 引数なしの `rand` が Float に、`rand(2.5)` などの意味も変わった (y4d)。core-ext と上流の違いは上流に合わせた
  (y5b)。Task の中の Fiber は新しい mruby で壊れなくなった (y5c)。

**リリース**
- 手元のネイティブ版のビルドが通っても、`rake native:deb` (配布の構成) だけが落ちることがある (Y6)。
- 機能の版のすぐ後に、直しの版 (3.5.1) を出せるよう、直しは前の版のタグからブランチを切る (y7)。

## 受け入れ条件

- picoruby・mruby・mruby-compiler の pin が、上流の master のある時点に揃っている。
- 上書きの数が今 (71) より減っており、残るものはそれぞれ残す理由が report に書いてある。
- `rake regress:full`・`regress:checkpoint`・`regress:boot` (Retro・P4) が通る。
- 内蔵 RAM・ファームの大きさ・VM プールの変化が表になっていて、増えたものはユーザが認めている。
- Y5 で選んだ gem が入り、アプリの手引きの「無いもの」の一覧が今の状態と合っている。

## 範囲外

- ESP-IDF 6 への移行 (別の構想、project_idf6_migration)。
- picoruby-aot を取り入れること (Y5 で調べるだけ)。
- 上流への PR (別に出す。picoruby-eval の直しは doc/reference/picoruby_upstream_pr_candidates.md)。

## 未確定事項 (ユーザが決める)

1. Y5 で入れる gem (測った表を見て)。Fiber の決まりを改めるか。Regexp を Retro にも入れるか。

決まったこと (2026-12-09 ユーザ、Y5 の測定の後、report/y5.md):
- 入れる gem は regexp 以外の候補を全部、全端末に: mruby-eval (picoruby-eval と替える)・enum-ext・hash-ext・object-ext・
  numeric-ext・compar-ext・data・struct・catch・fiber・enumerator・enum-lazy。ファーム +82〜86 KB、内蔵 RAM 0。
- doc/reference/mruby_task_fiber.md の「mruby-fiber と mruby-enumerator を入れない」決まりを改める (新しい mruby で 3 つの
  壊れ方が sim と Retro の実機で起きなかった)。
- Retro (NARYA v3) の普通のアプリの VM プール (512,000 B) を +32 KB 広げる。
- picoruby-regexp は今は入れない (内蔵 RAM +272〜336 B)。
  **2026-12-24 ユーザ: 正規表現は Retro にも入れる。** picoruby-regexp でなく、P4 と同じ mruby 本体の mruby-regexp を遅延で入れた
  (使うアプリの VM でだけ用意する)。S3 の全端末に入る。NARYAv3 は内蔵 RAM +0、ファーム +106,192 B、区画の空き 562,736 B (7%)。
  Retro の sim で、正規表現の照合・置き換え・分割と、用意の前後の日本語の `sub` を確認した。実機では未確認。
- 重なる picoruby-fmrb-core-ext のメソッド (7 つ) は外す (親の判断、二重の定義をやめるだけ)。
- core-ext と上流の動きの違い (引数なしの `Hash#merge!` が ArgumentError になるなど 6 つ、report/y5b.md 2 章) は上流に合わせる。
  `merge!` の上書きは足さない (2026-12-09 ユーザ、Y5b の途中)。

決まったこと (2026-12-08 ユーザ、Y4a の後):
- ESP32 のメソッドキャッシュは 64 件を入れる (Y4b で実機の前後を測って確定)。
- 引数なしの `rand` は mruby-random (0 以上 1 未満の小数、CRuby と同じ) に揃え、全端末に Random を入れる。
  Y2a の「picoruby-rng の意味を保つ」手当ては外す。
- `MRB_USE_REDUCTION` は入れない。自給の間隔 65536 はそのまま (親の判断)。
- flash の約 +200 KB は今は受け入れる。ATOMS3R・STICKS3 (Headless) は区画の見直しを許可: デスクトップとしての
  利用は想定しないので、ユーザ用のファイルシステム (storage) を減らしてアプリの区画を広げてよい。

決まったこと (2026-12-08 ユーザ、Y1 の後):
- picoruby-gpio の gpio.c の不具合 (report/y1.md 5 章) は急がない。追従 (Y2) の中で上流の直しと一緒に直す。
- mruby-dir は (a): mruby-dir の mrbgem.rake を上書きして mruby-io の依存を外す。Dir.glob は使えないまま。
  File・IO を上流の mruby-io に寄せる話 (構造を簡単にする行き着く先) は、追従の後に別のテーマとして考える。
- 作業途中のブランチ: global-ip は追従の後に新しい mruby の上で作り直す (ブランチは記録として残す)。
  cardputer-zero は寝かせておく。tab5-gift は記録のためのブランチ。
- Y2 は develop から切ったブランチ feature/picoruby-sync で行う。

決まったこと (2026-12-08 ユーザ):
- 追う先は上流の master (Y1 の時点の master を基準にする)。リリースのタグは待たない。
- Y0 (json.rb) は先に出さず、追従と一緒に出す。

## リリースの後の残件 (2026-12-09 ユーザ: 低優先度)

- ~~Retro (NARYAv3) だけ、バイトを読む台本と JSON.parse が gem を入れる前より 1〜2 割遅い (747 → 861 ms、335 → 400 ms。
  元の版よりは速いか同じ。P4-Nano には出ない、report/y5c.md)。見立てはメソッドキャッシュ 64 件の取り合い (未確認)。
  実機で当たり外れを数えてから、Retro だけ 128 件にするか、キャッシュの場所の決め方を見直すかを決める。~~ 受け入れた (2026-12-12 ユーザ: 調べない)。
- ~~regress:boot と checkpoint の板の場面に、USB ホスト PC のローカルの板を読む口を足す (report/y5c.md)。~~ 済 (doc/regress_remote_board、2026-12-09)。
- (Y7 の残り、report/y7.md 9 章) `task_stack_kb` を上げているアプリを洗って下げる。上流の Prism・ESP-IDF に伝えるか。
  鍵の内蔵 RAM。~~丸ごとの写し (setup_copy) のうち差分のファイルにしたほうがきれいなものを移す (2026-12-09 ユーザ)。~~ 済
  (Y8、report/y8.md: 34 ファイルを差分 17 本へ。残りはソケットの移植先が持たない上流の関数をどうするかと、古いパスのコメント)。

## 追従の後に決めたこと (2026-12-09 ユーザ)

- File・IO は mruby-io に寄せず、自前 (picoruby-fmrb-filesystem・picoruby-fmrb-io と端末のファイルの層) のまま分けておく。
  ファイルは端末ごとの事情 (littlefs・SD・ブラウザの保存領域・ネイティブ版の木、/home・/app・/sd の道、遠隔操作の制限) が
  出やすく、ネイティブ版以外でファイルを多く扱うこともないため。mruby-io の移植先の層 (io_hal.h、hal-io-<名前>) を使えば
  寄せられることは分かっているが、事情がそこへ移るだけで消えない。アプリでよく使うのに無いメソッドは、要るものから
  自前の File に足す。上流のソケットが mruby-io の IO に寄っていく分の追従の手間が重くなったら、改めて考える。

