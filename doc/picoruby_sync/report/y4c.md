# Y4c の報告: コンパイルの後に構文木の領域を返す、regress:size にファームだけ測る口 (2026-12-08)

> 状態: 完了 | 更新: 2026-12-08 | アプリの本体をコンパイルした文脈 (構文木の arena ごと) を、シンボルを VM に写した直後に返すようにした。mruby のアプリの VM プールは直す前より 9〜169 KB 減り、Kamon・MML・FlappyDemo は develop 並み (+0.3〜+0.5 KB、FlappyDemo は -9.6 KB) に戻った。regress:size に FIRMWARE_ONLY=1 を足し、全 5 機種を測れた (内蔵 RAM の増えなし)。regress・checkpoint WEB=0 通過

指示は ../instruction_y4c.md。測定と原因は y4a.md (1.3)。

## 0. まとめ

| 項目 | 結果 |
|---|---|
| arena を指していたもの (1 章) | irep のシンボルのリスト (syms)・局所変数の表 (lv)・debug info のファイル名。どれも prism の定数の番号 (pm_constant_id_t) のままで、名前のバイトは文脈の 2 つの arena (構文木の node_arena と、parser の metadata_arena) にある。iseq・pool の文字列・子の irep・行の表は別に確保されていて arena を指さない |
| 直し方 (2 章) | `mrc_resolve_intern` (シンボルを VM に intern、名前は写される) をコンパイルの直後に呼び、その場で `mrc_ccontext_free`。タスクは `mrb_proc_new` と `mrb_create_task` で作る (`mrc_create_task` から intern を除いた形)。picoruby-eval が eval ごとにしている順と同じ。上流のファイルは変えていない (lib/upstream の上書きは増えない) |
| VM プール (3 章) | Kamon 631,472 → 508,432 (develop 507,944)、MML 591,440 → 502,104 (develop 501,776)、FlappyDemo 696,240 → 527,104 (develop 536,752)。残りの差は y4a の (a) (VM を開いた直後の +54 KB) |
| regress:size の口 (4 章) | `rake regress:size FIRMWARE_ONLY=1`。`rake build:esp32` に `FMRB_FIRMWARE_ONLY=1` を渡し、`idf.py app partition-table` だけ流す |
| 確認 (5 章) | `rake regress` 通過、`regress:run` は基準 (develop) との比べで FAIL のまま (基準は更新していない)、`regress:checkpoint WEB=0` 通過、`regress:size ALL=1 FIRMWARE_ONLY=1` は 5 機種とも内蔵 RAM の増えなし |
| 利用者から見える動き | 変わらない (エラーの表示・行番号・checkpoint の場面は前と同じ) |

## 1. arena を指していたもの

### 1.1 文脈の中身

picoruby の mruby-compiler (Prism 2) の文脈 `mrc_ccontext` は、返すまで次を持つ。

| もの | 置き場 | irep から指されるか |
|---|---|---|
| 構文木 | `c->node_arena` (Prism 2 の arena) | 指されない。ただし定数の表の一部の名前のバイト (属性の書き手の `foo=` など) がここにある (compile.c の `mrc_prism_release_tree` の注釈) |
| 定数の表 (pm_constant_pool) | parser の `metadata_arena` | **指される**。codegen が作る irep の `syms`・`lv`、debug info の `filename_sym` は、この表の番号のまま |
| parser・options・filename_table・診断 | mrc_malloc (VM プール) | 指されない |

codegen の irep の各部 (iseq、pool、文字列の pool の値、子の irep の表、catch の表、debug info と行の表) は
mrc_malloc で 1 つずつ確保され、文字列の値は `new_lit_str` が写している。arena に置かれるのは木と定数の表だけ。

### 1.2 番号をシンボルにする所

`mrc_create_task` (picoruby-mruby の src/mrc_utils.c) の最初の `mrc_resolve_intern` が、irep の木を全部たどり、
`syms`・`lv`・debug info のファイル名を定数の表から引いて `mrb_intern` する。mruby の `mrb_intern` は名前を写す
(`sym_intern_common` は lit でない名前を `mrb_malloc` に写す。arena は読み出し専用のデータでもない)。これより後、
irep は文脈のどこも指さない。

### 1.3 fmrb_app が文脈を持ち続けていた理由

- `ctx->mrc_cc` は c8e3e181 (mrb_close をふつうの終わりで呼ぶようにした直し) で入った。理由は「上流 (r2p2) と同じ順:
  mrb_close の後に mrc_ccontext_free」だけで、irep が文脈を指すからではない。その前は、アプリが終わった後
  (mrb_task_run の戻り) に文脈を返していて、アプリの生きている間はどちらにしても持っていた。
- Prism 1 (develop) は木をコンパイルの中で返していたので、持ち続けても残るのは定数の表くらいだった。Prism 2 は木も
  文脈が返るまで残すので、アプリの生きている間ずっと VM プールに残った (y4a 1.3)。
- 上流の picoruby の呼び手 (r2p2・picoruby の bin・rp2040 の main) も文脈をプログラムの終わりまで持つ。こちらは
  1 VM で、アプリごとのプールを気にしない作り。

### 1.4 上流の mruby 自身のコンパイラ

mruby の `mrb_load_string` の道 (mruby-compiler の src/mruby_compat.c) は、irep を一度バイト列に dump し、
`mrb_read_irep_buf` で VM の irep に読み直してから (名前は intern で写る)、mrc の irep と文脈を返す
(`mrb_generate_code`→`mrb_parser_free`)。文脈をコンパイルの後に返す点は同じ。fmrb_app は dump と読み直しをせず、
picoruby-eval と同じく `mrc_resolve_intern` でシンボルだけ写す (読み直しは irep をもう 1 つ作るので、一時的に倍の量が要る)。

## 2. 直し方

`main/app/fmrb_app.c` の `execute_mruby_script`:

1. 文脈はソースからコンパイルするとき (FMRB_LOAD_MODE_FILE) だけ作る。バイトコード (組み込みのアプリ、
   `mrb_read_irep`) の道は文脈を使っていなかった (`mrc_create_task` の intern は定数の表が空なので何もしない)。
2. `mrc_load_string_cxt` の直後、同じ MRB_TRY の中で `mrc_resolve_intern(cc, irep)`。intern は確保するので、
   プールが尽きたときはコンパイルの失敗と同じ道 (「Out of memory while compiling」) に入る。前は `mrc_create_task` が
   try の外で intern していて、そこで尽きると受け手が無く abort になりえた。
3. 成功したら `mrc_ccontext_free(cc)`。その後に「VM pool after compile」の行を出す (develop と同じく、木を返した後の量)。
4. タスクは `mrb_proc_new` → `proc->c = NULL` → `mrb_create_task` (`mrc_create_task` から intern を除いたもの)。
   intern と proc の間に intern は無いので、シンボルの GC (intern のときだけ走る) が名前を取ることは無い。
5. `destroy_vm` の文脈の解放と、`fmrb_app_task_context_t` の `mrc_cc` を消した。

上流のファイルは変えていないので、lib/upstream の上書きと setup.rake は変わらない。

上流に出せる形: picoruby の r2p2 などの呼び手が、`mrc_create_task` の後に文脈を返せば同じ量が減る (rp2040 のように
RAM の小さい機械ほど効く)。`mrc_create_task` 自身が文脈を返すと呼び手の free と二重になるので、呼び手の順を変える PR に
なる。picoruby_upstream_pr_candidates.md に足すかは親の判断。

## 3. VM プール (rake regress:run)

develop と直す前は y4a.md 1.1 の数。直した後は今回の `rake regress:run` (sim、数字は控えの前に GC をかけた後の使用量、B)。
基準 (develop の値) は更新していないので、要約は FAILED のまま (残りの差は y4a の (a))。

Modern:

| 場面 | アプリ | develop | 直す前 | 直した後 | 直した後 − develop |
|---|---|---:|---:|---:|---:|
| idle | fmrb_kernel (Spinel) | 152,272 | 152,424 | 152,296 | +24 |
| idle | system_desktop (mruby、バイトコード) | 830,264 | 884,072 | 883,208 | +52,944 |
| idle | Services | 532,448 | 541,344 | 540,480 | +8,032 |
| running | Kamon | 507,944 | 631,472 | 508,432 | +488 |
| running | MML | 501,776 | 591,440 | 502,104 | +328 |
| running | StackChan Remote | 485,752 | 558,840 | 489,144 | +3,392 |
| running | Spinel Hello | 431,504 | 494,144 | 480,672 | +49,168 |
| running_tools | FM-Editor (Spinel) | 220,400 | 220,400 | 220,400 | 0 |
| running_tools | FlappyDemo | 536,752 | 696,240 | 527,104 | -9,648 |
| running_transfer | Transfer (バイトコード) | 754,160 | 815,192 | 814,392 | +60,232 |
| closed | system_desktop | 830,168 | 884,072 | 883,208 | +53,040 |

Retro の mruby のアプリは Modern と同じか近い (Kamon 510,248、MML 502,104、StackChan Remote 489,144、FlappyDemo 527,104、
Transfer 814,352)。Retro のカーネル・デスクトップ・エディタは Spinel で、この直しの影響を受けない。

コンパイル直後 (ログの「VM pool after compile」、used / peak):

| アプリ | develop | 直す前 | 直した後 | 直した後 − develop (used) |
|---|---|---|---|---:|
| Kamon | 443,840 / 575,840 | 610,832 / 634,816 | 497,960 / 634,816 | +54,120 |
| MML | 442,160 / 546,304 | 575,272 / 591,720 | 495,488 / 591,720 | +53,328 |
| StackChan Remote | 432,320 / 516,888 | 549,144 / 569,072 | 484,240 / 569,072 | +51,920 |
| Spinel Hello | 421,288 / 444,648 | 486,560 / 503,304 | 474,256 / 503,304 | +52,968 |
| FlappyDemo | 475,040 / 669,416 | 678,160 / 701,088 | 529,312 / 701,088 | +54,272 |

- コンパイル直後の used は、develop との差が 52〜54 KB に揃った。これは y4a の (a) (VM を開いた直後の +54 KB、
  ほぼ sim の GC のページ 1 枚) そのもので、構文木の分 (ソースの 4〜10 倍) は残っていない。
- running で Kamon・MML・FlappyDemo が develop 並みなのは、develop でもアプリが動くうちに GC のページを足していて、
  (a) のページの段差が重なったためと見ている (sim のページは 1024 個、約 41 KB)。StackChan Remote・Spinel Hello は
  小さいアプリで段差が残る。
- バイトコードで起きるもの (デスクトップ・Transfer・Services) は、もともと構文木が無いので変わらない (差は (a))。
- **peak は変わらない**。構文木と codegen が同時に要るコンパイルの最中の量なので、返す時期では減らない。develop より
  27〜58 KB 高い。プールの小さいアプリで大きいソースをコンパイルすると、develop より早く「Out of memory while compiling」に
  なりうる (残件)。

## 4. regress:size の「ファームだけ測る」口

- `rake regress:size FIRMWARE_ONLY=1` (`ruby tools/regress/size.rb --firmware-only`)。端末ごとの `rake build:esp32` に
  `FMRB_FIRMWARE_ONLY=1` を足す。`rake build:esp32` はこのとき `idf.py build` の代わりに `idf.py app partition-table` を
  流す (storage の像とブートローダを作らない)。
- 表の数 (内蔵 RAM の種類・アプリのイメージ・区画の空き) は map とアプリの .bin と区画表から取るので、ふつうのビルドと
  同じ数になる。結果の json に `"firmware_only": true`、要約の時間の行に `firmware only` が付く。`:update` は印を落とす。
- `FMRB_FIRMWARE_ONLY` はファームの中身を変えないので、ビルドの選択の守り (build_options.rb) の一覧には入れていない。
- 書いた所: doc/regression/usage.md 7 章 (コマンドの一覧と 7.1)、rakelib/regress.rake の desc、tools/regress/size.rb の頭の注釈。

## 5. 確認

| 道具 | 結果 |
|---|---|
| `rake regress` | host 44/44、描画の記録 312/312 |
| `rake regress:run` | 3 章の表。FAILED は基準 (develop) より (a) の分が多いため。直す前より悪くなった数は無い (Retro の Kamon が基準より +536 で幅 512 を越えたのは (a) と GC の段差の重なり方) |
| `rake regress:checkpoint WEB=0` | ok (標準・全部 mruby とも全場面、4.3 分)。y4a で 1 回遅れた「move no answer」は 1,517 ms・1,516 ms |
| `rake regress:size ALL=1 FIRMWARE_ONLY=1` | ok (5 機種、内蔵 RAM の増えなし。下の表) |

5 機種とも作れた (STICKS3・ATOMS3R も storage の像なしで通った。15.6 分)。基準 (size_baseline.json、前の develop の頃のもの) との
比べで内蔵 RAM の増えは無く、要約は ok。y4a の branch (2 章、直す前) と比べた数:

| 端末 | DIRAM 直す前 | 直した後 | app の像 直す前 | 直した後 | 差 | 区画の空き |
|---|---:|---:|---:|---:|---:|---:|
| NARYAv3 | 121,083 | 121,083 | 7,303,760 | 7,303,664 | -96 | 1,084,944 (13%) |
| TAB5 | 129,232 | 129,232 | 7,444,912 | 7,444,896 | -16 | 878,176 (11%) |
| NARYAv4 | 124,706 | 124,706 | 7,423,904 | 7,423,888 | -16 | 899,184 (11%) |
| STICKS3 | 110,523 | 110,523 | 5,615,248 | 5,615,104 | -144 | 152,064 (2.6%) |
| ATOMS3R | 110,159 | 110,159 | 5,600,512 | 5,600,368 | -144 | 166,800 (2.9%) |

- 内蔵 RAM は直す前と同じ (develop より 456〜464 B 少ないまま。S3 の IRAM・P4 のほかの内蔵も同じ)。
- STICKS3・ATOMS3R は、y4a で手で流した `idf.py app` の数と同じ DIRAM が道具で出た (口が同じ数を出す確認)。

## 6. 残件

- コンパイルの peak (3 章): develop より 27〜58 KB 高いまま。Prism 2 の木の大きさそのもので、木を作りながら codegen する
  作りでない限り減らない。大きいソースのアプリで「Out of memory while compiling」が出たら、large_memory の案内どおり。
- VM を開いた直後の +54 KB (y4a の (a)、ほぼ sim の GC のページの段差)。ESP32 (ページ 128 個) では小さい見込みで、Y4b で実機を測る。
- 上流への提案 (2 章の末尾) を候補の台帳に足すか。
- 基準 (size・run) は更新していない。run の基準を develop から branch に移すのはユーザに表を見せてから。

## 親の検収 (2026-12-08)

- fmrb_app.c の差分を読んだ。元の `mrc_create_task` は `mrc_resolve_intern`・`mrb_proc_new`・`proc->c = NULL`・`mrb_create_task` の 4 つだけで、
  直しはそれを分けて、intern の直後に文脈を返す形。親が `rake regress` を流し直した: host 44/44、描画の記録 312/312。個人の値なし。
- 注意 (今回増えた危険ではない): 新しい mruby にはシンボルの GC がある (MRB_SYMBOL_MAX 4096、動的なシンボルがそれを超えた intern のときに走る)。
  intern の途中や、intern から mrb_proc_new までの間に走ると、まだ proc に持たれていない irep のシンボルは印が付かない。元の
  `mrc_create_task` と picoruby-eval も同じ順なので、上流でも同じ。アプリの起動の時点で 4096 に届くことはまず無い。
  上流に知らせる価値があるかは追従の後に見る。
