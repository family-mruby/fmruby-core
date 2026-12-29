# mruby-task と Fiber

> 状態: 確定 | 更新: 2026-12-09 | Family mruby の全端末に mruby-fiber・mruby-enumerator・mruby-enum-lazy を入れた (2026-12-09)。アプリの本体は Task なので Fiber は「Task の中の Fiber」になる。新しい mruby (f601369b9) の mruby-task はこれを支え、前に入れない理由だった 3 つの壊れ方は sim と Retro の実機で起きない。今も禁止なのは 1 つの context を Task と Fiber で共有させること

## 1. 決まり

- `lib/upstream/family_mruby.gembox` に **mruby-fiber・mruby-enumerator・mruby-enum-lazy を入れる**
  (2026-12-09 ユーザ決定、doc/picoruby_sync/plan.md の「決まったこと (2026-12-09)」。入れたのは Y5b、
  doc/picoruby_sync/report/y5b.md)。全端末 (ESP32 の全機種・sim・ネイティブ版・ブラウザ版) で同じ。
- アプリは `Fiber`、外部イテレータ (`Enumerator#next`・`peek`)、ブロックなしの `each_slice`・`each.with_index`、
  `lazy` を使ってよい。どれも「Task の中の Fiber」として動く。
- **今も禁止のこと**: 1 つの `mrb_context` を Task と Fiber で共有させること (Task の context を Fiber に渡す、
  またはその逆)。`mrb_context` の 4 ビットの `status` をスケジューラと mruby-fiber が同じ値で読み書きするので
  (`MRB_TASK_STOPPED` と `MRB_FIBER_TERMINATED` が同じ値)、共有するとスケジューラがどちらか分からなくなる
  (mruby-task の README、Limitations and Compatibility)。C の gem で context を直接いじるときに気を付ける。
  Ruby のアプリの書き方では起きない。
- 次の場合は mruby-task の README の決まりに従う: C 関数の中から resume した Fiber・`mrb_fiber_resume()` で
  resume した Fiber・`Fiber#transfer` で入った Fiber の中では、`sleep` は VM 全体を止め、`Task.pass`・`Task#join`・
  待つ `Queue#pop` は RuntimeError になる (戻る先の Task が無いため)。Task が止まったときに終わっていない
  Fiber は終わり扱い (`alive?` が false)。

## 2. 経緯

### 2.1 前の決まり (2026-11-03〜2026-12-09): 入れない

Family mruby は、アプリの本体を最初から mruby の Task として走らせる
(`main/app/fmrb_app.c`: `mrc_create_task` のあと `mrb_task_run`)。Fiber を使えば
必ず「Task の中の Fiber」になる。当時の mruby-task の README (Limitations and Compatibility) は、
Task と Fiber は同じ `mrb_context` を使うが互換ではなく、同じアプリで混ぜないこと、としていた。

実際に、mruby-checkpoint の原理検証 (`tmp/mruby-checkpoint`、mruby `f56d44ecc`) で次を
確認した。どれも checkpoint を使わなくても起きた。

| 起きたこと | 結果 |
|---|---|
| Task の中で `Fiber.current` (`Enumerator#next` が呼ぶ) | `mrb_close` で不正な `free` |
| Task の中で Fiber が動いている最中にタイムスライスが尽きる | その Task が DORMANT にされ、黙って止まる |
| Task の中で `Fiber#transfer` | Task の残りが走らない |

外部イテレータ (`Enumerator#next`) も中で Fiber を使うので、mruby-enumerator も一緒に外していた。

### 2.2 改めた理由: 新しい mruby で 3 つとも起きない

上流の mruby-task が Task の中の Fiber を支えるように直り (README も「Fiber はどこでも普通に動く。
共有だけはできない」に変わった)、追従 (doc/picoruby_sync) で取り込んだ mruby (f601369b9) で
3 つの再現を流し直した。

| 再現 | ホスト (y4a、-O2 と ASan) | sim (y5、Retro) | Retro の実機 (y5、NARYAv3) |
|---|---|---|---|
| 1. `Fiber.current` と `Enumerator#next`、終わりに VM を閉じる | 値が正しい。ASan で不正な free なし | 値が正しい。閉じるのも正常 | 同じ (閉じるのに 35 ms) |
| 2. Fiber が動いている間にタイムスライスが尽きる | Fiber の中で 41 回切り替わり、どちらも最後まで進む | 相手の Task が Fiber の間に 625,256 回進んだ | 3,941 回 (rec のビルドで 3,961 回) |
| 3. Task の中で `Fiber#transfer` | 戻った後の残りが走る | 残りが走る | 同じ |
| (追加) 2 つの Task がそれぞれ Enumerator を `next` で進め、間に `Task.pass` と `GC.start` | 値が正しい、ASan 報告なし | | |

- 記録: doc/picoruby_sync/report/y4a.md 4 章 (ホスト)、y5.md 5 章 (sim・実機)。入れた後の確認は y5b.md。
- 費用: flash +21 KB (fiber・enumerator・enum-lazy、enum-ext を除く)、VM は sim の Kamon で +2.8 KB (y5.md 2・3 章)。

## 3. Fiber と関係ない mruby-task の不具合 (参考)

同じ検証で見つけた、Task だけで起きるもの。どちらも Family mruby では直してある
(`lib/upstream/patch/picoruby-mruby/lib/mruby/` の `src/vm.c` と `mrbgems/mruby-task/src/task.c`。
変えた所には `fmrb: backport` のコメントがある)。

### U2: 特異クラスを持てない値への `instance_exec` / `instance_eval` で Task が途中で終わる

- 症状: Task の中で Integer・Float・Symbol に `instance_exec` / `instance_eval` すると、
  ブロックから戻ったところで Task が終わる。`f56d44ecc` (Family mruby) では黙って終わり、
  ASan では次のタイムスライスで heap-buffer-overflow になる。上流の master (`90a5125`、
  2026-11-03) では SEGV (ASan: heap-buffer-overflow、`mrb_vm_exec` ← `execute_task_vm`)。
  nil・true・String・普通のオブジェクトでは起きない。再現:

  ```ruby
  Task.new { r = 1.instance_exec { 7 }; puts "after #{r}" }
  Task.run
  ```

- 原因: `mrb_callinfo` の共用体 `u` は、Ruby のフレームでは定義先のクラス
  (`target_class`) で、C 関数のフレームでは NULL が「Fiber の切り替えがあった」印
  (`keep_context`。`Fiber#resume`・`Fiber.yield`・`Fiber#transfer` が付け、`OP_SEND` と
  `OP_CALL` の cfunc エピローグが読む) になる。`instance_exec` はブロックのフレームの
  `target_class` に受け手の特異クラスを入れるが、Integer などは特異クラスを持てないので
  NULL になる。`OP_RETURN` には「C から駆動されているコンテキスト (`c->vmexec`) で、戻る
  フレームの `keep_context` が NULL なら `mrb_vm_exec` を抜ける」という判定があり、この
  NULL を切り替えの印と読み違えて、コンテキストの途中で VM を抜けていた。mruby-task は
  タイムスライスのあいだずっと `vmexec` を立てているので、Task では必ず起きる。
- Task に限らない: C から resume された Fiber (`mrb_fiber_resume`、`mrb_funcall` 経由の
  `Fiber#resume`) でも起きる。resume がブロックの値で返り、Fiber は生きたまま残りが走らない。
  §2 の「Task の中の Fiber」とは別の、mruby 本体 (vm.c) の不具合なので、上流に出す。
- 直し方: `OP_RETURN` のこの判定を消した。判定は、C から resume された Fiber の本体が
  ベースの上のダミーのフレームで走っていた頃 (2015 年) のもの。2021 年の `ca3a6156b` から、
  ダミーのフレームは `mrb_vm_exec` の前に外され、本体はベースのフレームで走る。C から駆動
  されたコンテキストは、ベースのフレームの経路 (`fiber_terminate` と `c->vmexec`)、外す
  フレームの cci (`CINFO_SKIP` / `CINFO_DIRECT`)、`Fiber.yield` の cfunc エピローグ
  (`CINFO_RESUMED`) のどれかで VM を抜けるので、この判定が拾う場合は残っていない。判定を
  print に置き換えて上流のテスト全体 (full-core の gembox + mruby-task、stress と bintest
  を含む) を流しても、一度も通らなかった。印を読む cfunc エピローグはそのまま、
  `mrb_callinfo` も大きくならない。
- 比べた案:
  - 切り替えの印を NULL 以外の専用の値にする: 共用体は `CI_TARGET_CLASS()`・`CI_ENV()`・
    GC (`target_class` をマークする) からも読まれ、`exec_irep()` は自分が積むフレームの NULL
    に頼っている。読み手を全部直すことになるのに、守る先の判定には拾う場合が無い。
  - ブロックの `target_class` を NULL 以外にする: `1.instance_eval { def m; end }` の挙動
    (TypeError "no class/module to add method") が変わる。
  - mruby-task がタイムスライスのあいだ `vmexec` を立てない: C から resume した Fiber の側は
    直らない。`vmexec` は Task の未処理の例外の抜け方 (`L_RAISE`) も決めている。
- `1.instance_eval { def m; end }` は今までどおり TypeError になる。
- 状態: 上流に PR を出した (mruby/mruby#7731、2026-11-03。Task と、C から resume した Fiber の
  テストを足した)。Family mruby は
  `lib/upstream/patch/.../src/vm.c` に同じ変更を入れた。mruby-checkpoint も patch で入れた
  (`patches/0003-vm-return-target-class.patch`)。

### U4: main の Task の名前と戻り値が GC で回収される

- 症状: Task の外で `Task.current` が作る main の Task の名前 (と戻り値) が次の GC で
  回収され、`Task.current.name` が使い回された領域の別のオブジェクトを返す (ホストの確認では
  `"main"` が `"1564"` になった)。
- 原因: main の Task はキューに入らないので、`mrb_task_mark_all()` のキューの走査から届かない。
  `mrb_gc_register()` が守るのはラッパーのオブジェクトだけで、`mrb_task` の構造体の中の値
  (self・result・name) はどこからもマークされない。
- 直し方: 上流の `628ccec60` (mruby-task: mark the main task's values during GC) を、そのまま
  `lib/upstream/patch/.../mrbgems/mruby-task/src/task.c` に移した。`mrb_task_mark_all()` の最初
  (キューが空のときに抜ける前) で main の Task の self・result・name をマークする。
- 状態: Family mruby に入れた。上流は直っている。

### 確認

- ホスト: `f56d44ecc` に `lib/upstream/patch` の `vm.c`・`task.c`・`gc.c` を重ねた mruby を ASan つきで
  作り、上流のテスト (default の gembox + mruby-task、U2 と U4 のテストを足したもの) が全部
  通る。修正前は U2 の再現で heap-buffer-overflow、U4 で名前が別の文字列になる。
- sim と `rake regress` は本体の checkout に取り込んでから行う (worktree では sim を動かせない)。
