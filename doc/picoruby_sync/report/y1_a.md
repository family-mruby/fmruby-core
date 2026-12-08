# Y1 の報告 (y1_a): mruby 本体と mruby-task

> 状態: 完了 | 更新: 2026-12-08 | 上書き 13 を分けた。要らない 3・作り直す 7・そのまま 3・分からない 0 (大 1・中 1・小 5)。checkpoint の作り直しは大、Spinel への影響はほぼ無い

指示は instruction_y1.md の y1_a。mruby は旧 `f56d44ecc` → 新 `f601369b9` (2574 コミット)。
Family mruby の写しは `lib/upstream/patch/picoruby-mruby/lib/mruby/` の下 (丸ごとの写し)。
「Family の差」は写しと `git show f56d44ecc:<path>` の差、「上流の差」は旧と新の差 (どちらも `diff` の変更行の数)。

## 0. まとめ

| 分けた結果 | 数 | ファイル |
|---|---|---|
| 要らない | 3 | src/string.c・src/numeric.c・mrbgems/hal-posix-task/src/task_hal.c |
| 作り直す | 7 | include/mruby.h・src/vm.c・src/gc.c・mruby-task の include/task.h・src/task.c・src/task_queue.c・mruby-dir/ports/posix/dir_hal.c |
| そのまま | 3 | mruby-task の src/gc.c・ports/freertos/task_hal.c・ports/posix/task_hal.c |
| 分からない | 0 | |

作り直す 7 の大きさ: 大 1 (vm.c)・中 1 (task.c)・小 5。

上書きの外で一番重いのは **mruby-checkpoint** (大。§3)。image の形と、GC の根の読み方が変わる。
Spinel の生成した C は mruby の C API を呼んでいない (§4)。

計画に響くこと (詳しくは §6):

1. mruby-task の切り替えの確かめが、命令ごとから「飛び・メソッドの入口・C 関数の戻り」だけに減った
   (`9c3b108ab`)。checkpoint の安全点と、時間の区切りの自給 (self-supplied timeslice) の 2 つがこの場所に
   乗っているので、vm.c の当て直しは書き方から考え直しになる。自給の間隔 (`MRB_TASK_SELF_TICK_INTERVAL`) は
   「命令の数」から「確かめる場所の数」に意味が変わるので、測り直しが要る。
2. 上流に `MRB_USE_REDUCTION` (メソッド呼び出しと飛びの数でスライスを切る)、`mrb_task_set_scheduler_hook`
   (スケジューラの入口で呼ばれる口)、`MRB_USE_C_STACK_CHECK`、`mrb_vm_interrupt` が入った。task.c の
   tick の下半分 (task_apply_pending_ticks) は scheduler_hook で HAL の側に移せる見込みで、そうなれば
   task.c の写しは checkpoint の数え上げだけになる。
3. mruby 本体の "fmrb: backport" は 4 つとも上流で直っている (§5)。
4. Task の中の Fiber の 3 つの壊れ方は、上流の mruby-task がどれも手当てした (§5)。Y4 の再現の流し直しで確かめる。
5. `mrb_state` が 32 ビットで 300 バイト前後大きくなる見込み (§6)。VM ごとに乗るので VM プールで測る。

## 1. 上書きごとの表

| # | 上書き (lib/mruby/ の下) | Family の差 | 上流の差 | 分けた結果 | 大きさ |
|---|---|---|---|---|---|
| 1 | include/mruby.h | 23 | 276 | 作り直す | 小 |
| 2 | src/vm.c | 170 | 2143 | 作り直す | 大 |
| 3 | src/gc.c | 34 | 508 | 作り直す | 小 |
| 4 | src/string.c | 6 | 1768 | 要らない | - |
| 5 | src/numeric.c | 33 | 685 | 要らない | - |
| 6 | mrbgems/mruby-task/include/task.h | 22 | 83 | 作り直す | 小 |
| 7 | mrbgems/mruby-task/src/task.c | 88 | 611 | 作り直す | 中 |
| 8 | mrbgems/mruby-task/src/task_queue.c | 6 | 92 | 作り直す | 小 |
| 9 | mrbgems/mruby-task/src/gc.c | 20 | 0 | そのまま (差 0 行) | - |
| 10 | mrbgems/mruby-task/ports/freertos/task_hal.c | 471 (全部 Family) | 上流に無い | そのまま | - |
| 11 | mrbgems/mruby-task/ports/posix/task_hal.c | 241 (中を空にした) | 8 | そのまま | - |
| 12 | mrbgems/hal-posix-task/src/task_hal.c | 113 (全部 Family) | 旧にも新にも無い | 要らない | - |
| 13 | mrbgems/mruby-dir/ports/posix/dir_hal.c | 84 | 33 | 作り直す | 小 |

## 2. 上書きごとの中身

### 2.1 include/mruby.h (作り直す・小)

- Family の変更 ("fmrb: checkpoint" 2 か所):
  - `mrb_task_state` の末尾に `switch_requests`・`switch_requests_async` (checkpoint の patches/0002)。
  - `mrb_state` の `bytecode_decoder` の後に `safepoint_hook`・`gc_root_hook` (`MRB_VM_SAFEPOINT_HOOK` のときだけ。patches/0001・0004)。
- 上流の変化 (276 行): `mrb_callinfo` の `nk:4` が `kw:1` に、`given` (OP_ENTER の前の引数の数) が増えた。
  `mrb_context` に `svars` (フレームごとの特殊変数) と `base_level`。`mrb_state` に `giv` (iv の枠を持たない
  型の iv の表)・`svar_used`・`autoload_used`・`nan_serial`・`vm_interrupt`・`MRB_USE_REDUCTION` の 2 つ・
  `idx_class`/`idx_builtin`/`bop_redefined`/`bop_builtin` (組み込みの演算子の再定義の見張り)・
  `c_stack_limit`。`mrb_task_state` に `raise`・`scheduler_hook`(+ud)・`trace_hook`(+ud、`MRB_USE_TASK_TRACE` のとき)。
  `mrb_notimplement` に `mrb_noreturn`。新しい API: `mrb_ci_given_argc`・`mrb_vm_interrupt`・`mrb_c_stack_limit_set`/`mrb_c_stack_check`。
- 理由: Family の 2 か所は足すだけで、置き場の前後 (`exception_as_result` の後、`bytecode_decoder` の後) は
  新しい版にも残っている。新しい版の `mrb_task_state` は `exception_as_result` の後ろに `raise` 以下が続くので、
  その末尾に足す。
- 難しさ: 無い。ABI の define (`MRB_VM_SAFEPOINT_HOOK`) の扱いは今のまま。

### 2.2 src/vm.c (作り直す・大)

- Family の変更:
  - "fmrb: checkpoint": `task_stop_requested()` (切り替えの確かめの遅い側。安全点の口 `safepoint_hook` を呼び、
    root のコンテキストでは `switching` を下ろす) を足し、`RETURN_IF_TASK_STOPPED` を「2 つ読んで分岐」の速い側と、
    computed goto の共通のラベル `L_TASK_CHECK` に分けた (口の後に `ci` を取り直す)。
  - "fmrb: self-supplied timeslice": `TASK_SELF_TICK_DECL/RESET/TICK` (MRB_TASK_SELF_TICK_INTERVAL = 65536 命令ごとに
    `mrb_hal_task_self_tick()`)。`RETURN_IF_TASK_STOPPED` の中と `RETRY_TRY_BLOCK` の後、`mrb_vm_exec` の局所変数。
  - "fmrb: backport" (U2): `OP_RETURN` の「`c->vmexec` で `keep_context` が NULL なら抜ける」判定を消した。
- 上流の変化 (2143 行、110 コミット): 関係が深いのは次。
  - `9c3b108ab` (2026-11-28): 切り替えの確かめを `NEXT` (命令ごと) から外し、`OP_JMP`・`OP_JMPIF`・`OP_JMPNOT`・`OP_JMPNIL`・
    メソッド/ブロックの入口 (`OP_SEND` の後の `ci->pc = irep->iseq`)・C 関数の戻り・`OP_RETURN` の後・
    `INIT_DISPATCH` (mrb_vm_exec の入口) だけにした。どの場所でも直後が `JUMP` で、`ci->pc` は再開する命令を指す。
  - `task_across_c_boundary` が `mrb_task_across_c_boundary()` (公開の関数) になり、Fiber の連なりをたどる形に変わった。
  - `0cbd81ffa`・`7b87948c4`: `MRB_USE_REDUCTION` (`REDUCE()`・`reduction_expire()`。尽きると root 以外で `switching` を立てる)。
  - `a9151d778`: `CHECK_VM_INTERRUPT` (`mrb_vm_interrupt()`)。
  - `461fff85d` (2026-11-03): U2 の直し。Family の写しと同じ注釈・同じ変更が入っている。
  - `60f27af30`: Task の本体の終わりを、状態でなく持ち主 (`c->fib`) で見分ける。
- 理由: U2 は要らなくなる。checkpoint と自給は要るが、乗っている `RETURN_IF_TASK_STOPPED` の置き場が変わったので書き直す。
- 難しさ・見込み:
  - 共通のラベルに飛んだ後の戻り先が「`optable[insn]`」でなく「その場所の `JUMP`」になる。どの場所も直後が `JUMP`
    なので、遅い側から戻ったら `ci` を取り直して `JUMP` すればよい (今の switch 版の書き方に近い)。ただし入口の
    確かめ (`OP_SEND` の中) では `irep` などの局所変数も口の前後で合っているかを読む。
  - 自給の数え方は「確かめる場所」1 回で 1 つになる。間隔 65536 は命令の数で決めた値なので (doc/wasm/report/p2.md)、
    sim と P4 で測り直す。上流の `REDUCE()` と同じ場所なので、`MRB_USE_REDUCTION` を使い `reduction_expire()` から
    自給を呼ぶ案もある (ただし REDUCTION はスライスの意味も変える。§6)。
  - checkpoint の安全点は減る (命令ごと → 飛び・入口・戻り)。止まるまでの遅れは延びるが、どの場所でも
    `ci->pc` が再開の命令を指すという前提は保たれている。checkpoint の試験で確かめる。
  - 1 日以上: 書き直し・sim と ESP32 の測り直し・checkpoint の試験を合わせて。

### 2.3 src/gc.c (作り直す・小)

- Family の変更: "fmrb: checkpoint" の GC の根の口 (`root_scan_phase` の最後、`mrb_task_mark_all` の後で
  `mrb->gc_root_hook`)。無印の変更として `GC.reset_stat` をどのビルドでも定義 (プロファイラが無ければ何もしない。
  エディタの型の一覧にあるため)。
- 上流の変化 (508 行): `mrb_gc_register()` の根が `_gc_root_` の大域変数の配列から `gc->root` (khash、数つき) に
  変わった (`9f1f17233`)。`gc_gray_rescan()` でも Task のスタックを付け直す (#6886)。`giv` の表のマークと掃除。
  `MRB_USE_REDUCTION` のときは確保の GC の借りを命令の間で払う (`294d7d4e0`)。`GC.reset_stat` は今も `MRB_GC_PROFILE` のときだけ。
- 理由: 2 つとも上流に無い。`root_scan_phase` の形は同じなので、口の 1 行を同じ場所に置ける。
- 難しさ: 小さい。根の口を `gc_gray_rescan()` にも置くかを考える (checkpoint の基準の配列は途中で変わらないので、
  今と同じく `root_scan_phase` だけで足りる見込み)。

### 2.4 src/string.c (要らない)

- Family の変更: "fmrb: backport" 1 行。`mrb_utf8_strlen()` の内側の while に `p < e &&` (共有の文字列で終わりを越えて数えない)。
- 上流: `258ef78dc` ("string.c: `String#length` stops at the end of a shared substring") で同じ条件が入った。
  新しい版の `mrb_utf8_strlen()` は `while (p < e && NOASCII(*p))`。
- 写しを捨てる。

### 2.5 src/numeric.c (要らない)

- Family の変更: "fmrb: backport" (mruby `e9063c11b`、Integer#round の負の桁)。
- 上流: `e9063c11b` (2026-08-29) は新しい版に入っている (`mrb_int half = b / 2;` の形)。
- 写しを捨てる。

### 2.6 mrbgems/mruby-task/include/task.h (作り直す・小)

- Family の変更: "fmrb: checkpoint" の `task_request_switch()` (切り替えの頼みを数えて `switching` を立てる) と
  `task_switch_requests()` (同じスレッドと他のスレッドの数の和)。
- 上流の変化 (83 行): `MRB_BEGIN_DECL`、`Task#raise` の型 (`raise_mode`・`raise_woken`・`raise`)、`mrb_task` に
  `parked` (最後のスライスが止まった Fiber)、`MRB2TASK_C()`・`mrb_task_running()` (Fiber の中では `mrb->c` が
  Task のものでない)、`mrb_task_set_scheduler_hook`・trace の口、`mrb_task_queue_push`・`mrb_close_task`。
- 理由: 2 つのマクロは足すだけ。置き場 (`switching_` の定義の後) は残っている。

### 2.7 mrbgems/mruby-task/src/task.c (作り直す・中)

- Family の変更:
  - "fmrb: checkpoint": `switching_ = TRUE` の 12 か所を `task_request_switch(mrb)` に。`wake_up_join_waiters` では
    `!switching_` の条件を外した (立っていても数える)。
  - "fmrb: backport" (U4、`628ccec60`): `mrb_task_mark_all()` の最初で main の Task の self・result・name をマーク。
  - 無印 (case-D の tick の下半分): `mrb_hal_task_take_pending_ticks()` の宣言、`task_apply_pending_ticks()`
    (`MRB_TASK_TICK_SELF_SUPPLY` のときは `mrb_hal_task_account_ticks()` も)、`task_run_body` のループの頭と
    (自給のとき) `execute_task` の後で呼ぶ。
- 上流の変化 (611 行、約 40 コミット): Fiber の手当て (`task_release_fiber`・`task_abandon_fibers`、`parked`)、
  `Task#raise` (`2daabf6b0`・`3bac1df7f`)、`Task#close`、scheduler_hook (`7ca58a7c7`。`task_run_body`・
  `mrb_task_run_once`・`task_run_one_iteration` の 3 か所でキューを読む前に呼ぶ)、`mrb_hal_task_switch_hook` の削除
  (`bc6b58247`)、trace、`MRB_USE_REDUCTION` (`mrb_tick()` がスライスを数えない)、`628ccec60` (U4)。
  `switching_ = TRUE` は新しい版で 12 か所 (うち 1 つは `Task#raise` で新しく増えたもの、旧の 1 つは形が変わった)。
- 理由: U4 は要らない。checkpoint の数え上げは要る。tick の下半分は要るが、置き場を scheduler_hook に移せる。
- 難しさ・見込み:
  - 数え上げは新しい版の `switching_ = TRUE` を全部置き換える機械的な作業 (Task#raise の分を落とさない)。
    `vm.c` の `reduction_expire()` も `switching` を立てるので、REDUCTION を使うならそこも数える。
  - tick の下半分を FreeRTOS の HAL から `mrb_task_set_scheduler_hook()` で付ければ、ループの頭の写しは要らない。
    ただし自給のときの「`execute_task` の後」の 1 か所は口が無いので残る (hang_task_sleep の直し)。
    `mrb_task_run_once` と `task_run_one_iteration` (root からの Task.pass) にも tick が回るようになる点は、挙動の変化として確かめる。
  - 半日。

### 2.8 mrbgems/mruby-task/src/task_queue.c (作り直す・小)

- Family の変更: "fmrb: checkpoint" 3 か所 (`switching_ = TRUE` → `task_request_switch`)。
- 上流の変化 (92 行): Queue の中身と sentinel を GC の根にする・スクリプトから隠す (`1a2510326`・`af28635f3`・`711a61539`)、
  `mrb_task_queue_push`。`switching_ = TRUE` は新しい版でも 3 か所。
- 理由: 置き換えるだけ。

### 2.9 mrbgems/mruby-task/src/gc.c (そのまま・差 0 行)

- Family の変更: 無印 (family-mruby patch の注釈) で `GC.step` を足した。
- 上流の変化: 0 行。`GC.step` は本体にも無い。今の写しをそのまま使える。

### 2.10 mrbgems/mruby-task/ports/freertos/task_hal.c (そのまま)

- Family だけのファイル (上流の ports は glib・posix・win)。CMake 側 (components/picoruby-esp32/CMakeLists.txt・
  hosted/hosted.cmake) が組む。tick の上半分 (FreeRTOS の task)、自給、"fmrb: checkpoint" の `switch_requests_async`
  と `mrb_hal_task_slice_get/set`。
- 上流の HAL の約束 (task_hal.h) は `MRB_BEGIN_DECL` が付いただけで、関数は同じ。使う `mrb->task.switching` も同じ。
- 理由: そのまま組める。ただし §2.7 で tick の下半分をこのファイルの scheduler_hook に移すなら、ここに足す。

### 2.11 mrbgems/mruby-task/ports/posix/task_hal.c (そのまま)

- Family の変更: 中を空にした (posix の SIGALRM の tick が FreeRTOS の POSIX シミュレータとぶつかるため)。
- 上流の変化 (8 行): `NSEC_PER_SEC` の綴りだけ。
- 理由: 空のままでよい。`hal-task-freertos` を載せるビルド (linux・native・wasm) ではこのファイルは組まれない。
  載せないのは ESP32 の構成を元にした checkpoint の表のホストビルド (family_mruby_ckpt_table.rb、`conf.ports :posix`)
  で、そこではこの空の写しが効いている。

### 2.12 mrbgems/hal-posix-task/src/task_hal.c (要らない)

- 旧の上流 (`f56d44ecc`) にも新にも `mrbgems/hal-posix-task` は無い (`be6413f0d` で ports/ に移った)。写しは
  mrbgem.rake の無い dir に置かれるだけで、どのビルドも組んでいない (CMake・rake とも参照なし)。前回の追従の残り。
- 捨てる。replace/picoruby-machine/ports/posix/hal.c に「hal-posix-task が持つ」という古い注釈が残っている (y1_b の範囲)。

### 2.13 mrbgems/mruby-dir/ports/posix/dir_hal.c (作り直す・小)

- Family の変更 (無印): パスを file HAL の解決 (`fmrb_hal_file_resolve_path`) に通す、chdir/getcwd を file HAL の
  アプリごとの作業 dir に (doc/api_fixes F7)。
- 上流の変化 (33 行): seek・tell・chroot を `ports/posix/include/dir_hal_features.h` の
  `MRB_HAL_DIR_HAS_SEEK`・`_TELL`・`_CHROOT` で囲む形にした (`7a7311170`・`682796d82`)。Android の分岐を消した。
- 理由: 新しい形の上に、パスの解決を当て直す。features の header は上流のものがそのまま使える。
- 難しさ: 小さい。同じ約束が `lib/upstream/hal-esp32-dir/dir_hal.c` (y1_c の範囲) にも及ぶ (§6)。

## 3. mruby-checkpoint への影響 (大)

pin は `b0ca8c0c` (2026-11-15)。gem の C は約 9400 行で、mruby の構造体を直に読み書きする。

### 3.1 patches の行方

| patch | 中身 | 新しい mruby で |
|---|---|---|
| 0001-vm-safepoint-hook | 安全点の口 (vm.c・mruby.h) | 要る。§2.2 のとおり置き場が変わる |
| 0002-task-switch-requests | 切り替えの頼みの数 | 要る。§2.6-2.8。Task#raise の 1 か所が増える |
| 0003-vm-return-target-class | U2 | 要らない (上流 `461fff85d`) |
| 0004-gc-root-hook | GC の根の口 | 要る。§2.3 |

### 3.2 構造体の変化と、checkpoint の読み書きする所

| もの | 変化 | checkpoint の当たる所 |
|---|---|---|
| mrb_callinfo | `nk:4` → `kw:1`、`given` が増えた (大きさは同じ見込み) | checkpoint_dump.c:1358 (`gb_u8(ci->nk)`)・checkpoint_restore.c:1191 (`ci->nk = ...`)、checkpoint_live.c の注釈。`given` も書き残す |
| mrb_context | `svars` (フレームごとの特殊変数の配列)、`base_level` | コンテキストの dump/restore (checkpoint_dump.c:1283 付近・checkpoint_restore.c:1442 付近) に足す。`svars` の中身は新しい型 `MRB_TT_SVAR` (struct RSvar) |
| mrb_state | `giv` (String・Array など iv の枠が無い型の iv、`7eac4ff36`) | オブジェクトの iv の書き出し (checkpoint_dump.c の `giv_entry` まわり) が、この表の分を拾わない。足す |
| GC の根 | `_gc_root_` の大域変数 → `gc->root` (khash) | checkpoint_dump.c:972・1202 が `_gc_root_` を読んでいる。新しい表を歩く形に。restore の `mrb_gc_register` (checkpoint_restore.c:1487) はそのまま |
| REnv | bidx が 8 → 6 ビット、`MRB_ENV_GIVEN_CLASS` (ビット 14)・svar のビット | checkpoint_dump.c:554・checkpoint_restore.c:773 (`MRB_ENV_SET_BIDX`)。flags をまるごと写しているなら新しいビットも運ばれるが、意味を確かめる |
| RProc | flags に `MRB_PROC_CREF`・`MRB_PROC_GIVEN`・REFSCOPE (REFINEMENTS のとき) | flags をそのまま運ぶ限り読み替えは要らない見込み。表 (perm) の名づけに影響が無いか確かめる |
| mrb_irep | 変わらない。ops.h も変わらない | 影響なし |
| mrb_task | `raise_mode`・`raise_woken`・`parked`・`raise` | checkpoint_task.c。Fiber の中で止まった Task (`parked`) と、届いていない Task#raise を書き残すか、checkpoint を断るか決める |
| mrb_task_state | `raise`・scheduler_hook・trace_hook | 口のポインタは運ばない。`raise` は上と同じ判断 |
| mrb_gc | `root`・`reclaim_hold`・`giv_proc`、`out_of_memory` が消えた | checkpoint が読む `sched_driven`・`debt_limit`・`auto_step`・`interval_ratio`・`step_ratio`・`step_limit`・`malloc_threshold`・`generational`・`disabled`・`state` はどれも残っている |
| MRB_TT | 末尾に `MRB_TT_SVAR` が足された (途中への挿入は無い) | 型の番号はずれない。SVAR を書けないなら断る |
| MRB2TASK | Fiber の中では `mrb->c` が Task のものでない。`mrb_task_running()` を使う | checkpoint は `MRB2TASK` を使っていない (`t->c` を直に見る)。Fiber の中の Task を扱うなら合わせる |

- image の形 (版) は上げることになる。checkpoint の表 (family_mruby_ckpt_table.rb、doc/checkpoint/flash_table.md) は作り直し。
- 見込み: 大 (2-3 日)。fuzz の t_fiber・t_task があるので、Fiber の中の Task を扱うかどうかで量が変わる。
  Y5 で mruby-fiber を入れないなら、最初は「Fiber の中で止まった Task は checkpoint を断る」で足りる。

## 4. Spinel の生成した C が使う mruby の C API

- `main/ruby/spinel/gen/esp32/` の .c・.h (fmrb_kernel_combined・editor_combined・fft_kernel・raycast_kernel・
  spinel_hello_kernel) には `mrb_` で始まる関数もマクロも 1 つも無い。Spinel のランタイム (components/fmrb_spinel_rt) は
  mruby と別に動き、`mruby_shim.h` は bigint を mruby 抜きで組むための代わりの型で、mruby を include しない。
- Spinel と mruby の境 (main/app/fmrb_spx_*.c・main/kernel/fmrb_spx_*.c) で呼ぶ mruby 側の関数は
  `mrb_get_estalloc_stats` だけ。これは picoruby-mruby の src/alloc.c の関数で、estalloc の置き場の移動 (y1_b) の影響を受ける。
- 名前・引数・意味が変わったものは無い。Y3 の「Spinel を新しい API に合わせる」は、ほぼ作業が無い。
- 参考 (範囲の外、Y3 の材料): Family の C で mruby の内部を読む所は `mrb->c->ci`・`cibase` (fmrb_debug_ctx.c・
  picoruby-fmrb-app の app.c。app.c は `mrb_callinfo` を 48 バイトと決め打ちしたデバッグの表示)、
  `mrb_vm_ci_env_clear` (残っている) くらいで、`ci->nk`・`MRB2TASK`・`mrb_hal_task_switch_hook` は使っていない。

## 5. Task と Fiber、"fmrb: backport" の行方

### 5.1 doc/reference/mruby_task_fiber.md の 3 つ

| 壊れ方 | 上流の手当て | 新しい版で |
|---|---|---|
| Task の中で `Fiber.current` → `mrb_close` で不正な free | `0d1c6859d` (Fiber.current が Task のコンテキストを借りる。`MRB_FL_FIBER_BORROWED`)、`39ebafebc`・`909dd432a`・`29ccd56e1` | 借りた Fiber は Task が終われば `alive? == false`、ほかの Task からの resume/transfer は FiberError。試験あり ("Fiber.current in a task" ほか) |
| Fiber が動いている最中にスライスが尽きる → Task が DORMANT で黙って止まる | `5f23e128e` (いったん切り替えを止めた) の後、`6cee913f1` (Fiber の中から切り替えられる。`t->parked` に止まった Fiber、再開はその Fiber で)、`60f27af30` | `sleep`・`Task.pass`・`join`・`Queue#pop` も Fiber の中で効く。Task が止まると、終わっていない Fiber は `alive? == false` (`task_abandon_fibers`) |
| Task の中で `Fiber#transfer` → Task の残りが走らない | `mrb_task_across_c_boundary()` が transfer した Fiber を「切り替えられない」と見る | transfer した Fiber の中では切り替えず、`Task.pass` などは RuntimeError。Task の Fiber.current へ transfer で戻れば残りが走る (試験 "a fiber transfers back to Fiber.current of its own task")。戻らなければ走らないのは CRuby と同じ |

- README の「Relationship with Fiber」も「混ぜない」から「Fiber はふつうに使える、例外は C の下と transfer」に変わった。
- Y4 で 3 つの再現を新しい mruby で流し、Y5 で mruby-fiber・mruby-enumerator を入れるかの材料にする (計画どおり)。

### 5.2 mruby 本体と mruby-task の "fmrb: backport"

| 箇所 | 元 | 上流 |
|---|---|---|
| src/string.c `mrb_utf8_strlen` | Family の直し | 直っている (`258ef78dc`) |
| src/numeric.c Integer#round | `e9063c11b` | 入っている |
| src/vm.c OP_RETURN (U2) | Family が出した PR (mruby/mruby#7731) | 入っている (`461fff85d`) |
| mruby-task/src/task.c U4 | `628ccec60` | 入っている |

4 つとも要らなくなる。

## 6. 計画に響くこと

1. **切り替えの確かめの場所が減った (vm.c)**。checkpoint の安全点と自給の tick が同じ場所に乗っている。Y2 の vm.c は
   当て直しでなく書き直し。自給の間隔は測り直す (sim・ブラウザ版・P4)。checkpoint の試験 (`regress:checkpoint`) で、
   安全点が減っても止まれることを確かめる。上流の説明では命令の数が 2-16% 減る (ESP32 の速さには得)。
2. **上流の新しい口で写しを減らせる**:
   - `mrb_task_set_scheduler_hook`: tick の下半分を HAL に移せば task.c の写しは checkpoint の数え上げと、
     自給の「execute_task の後」の 1 か所だけになる。その 1 か所も上流に「実行の後の口」を頼めば消せる (上流への PR は範囲外)。
   - checkpoint の数え上げ (`task_request_switch`) は、上流の trace の口 (`MRB_USE_TASK_TRACE`) では代わりにならない
     (trace は Task の状態の変化で、`switching` を立てる頼みの数ではない)。
   - `MRB_USE_REDUCTION` は、スライスを時間でなく数で切る。Family の FreeRTOS の HAL は自分でスライスを数えて
     `switching` を立てるので、REDUCTION を入れると切る理由が 2 つになる。入れるかは Y2 で決める (入れないのが今の挙動に近い)。
3. **mrb_state が大きくなる**。32 ビット・MRB_NO_BOXING で、`idx_class`/`idx_builtin` (約 100 バイト)・
   `bop_builtin` (約 150 バイト)・`nan_serial`・`giv`・task の 3 つ・gc の 2 つなどで 300 バイト前後 (概算、要実測)。
   `mrb_state` は VM ごとに VM プール (PSRAM) に乗るので内蔵 RAM ではないが、`regress:run` で VM プールを測る。
4. **mruby-dir の HAL の約束が変わった** (`dir_hal_features.h`)。Family の `lib/upstream/hal-esp32-dir/dir_hal.c` と
   `hal-dir-fmrb` (y1_c の範囲) も、seek・tell・chroot を features の header で言う形に合わせる。
5. **mruby-checkpoint は大**。image の版を上げ、表を作り直す。`_gc_root_` を読むのをやめ、`giv` と `svars` を運ぶ。
   Fiber の中で止まった Task を扱うかは、Y5 の Fiber の判断と一緒に決める。patch 0003 は捨てる。
6. 上流の新しい機能で、Family に役立ちそうなもの (取り入れは Y2 以降で判断): `MRB_USE_C_STACK_CHECK`
   (C の再入でスタックを越える前に SystemStackError。ESP32 の小さいスタック向け)、`mrb_vm_interrupt`
   (他のスレッドから VM を止めて例外にする。アプリの強制終了に使えるか)、`Task#raise`、Task の trace の口。
7. 写しの外の古い注釈: `replace/picoruby-machine/ports/posix/hal.c` の「hal-posix-task が持つ」(y1_b)。

## 7. 見積もり (y1_a の範囲)

| 作業 | 大きさ |
|---|---|
| vm.c の書き直しと自給の測り直し | 大 (1-2 日) |
| task.c の当て直し (scheduler_hook へ移すなら HAL も) | 中 (半日) |
| mruby.h・gc.c・task.h・task_queue.c・dir_hal.c | 小 × 5 (合わせて半日) |
| 要らない 3 つを捨てる・setup.rake の注釈を直す | 小 |
| mruby-checkpoint (gem・patches・表) | 大 (2-3 日) |
| Spinel | ほぼ無し |
