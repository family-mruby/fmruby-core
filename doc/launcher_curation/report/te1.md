# TE1 の報告: mruby のアプリの Task が例外で終わったときに、土台で知らせる

> 状態: 済 (sim の確認は親) | 更新: 2026-12-11 | mruby-task の patch に弱いフック `mrb_task_ended_by_exception` を足し、fmrb_app.c で定義した。Task.new で作った Task が例外で終わると、ログに `[アプリ名] Task <名前> ended: <クラス>: <メッセージ>` (NoMemoryError なら先に VM プールの行) を出し、カーネルに app_error を送る (デスクトップの既存のエラーの窓が出る)。アプリは止めない。内蔵 RAM は増えない (NARYAv3・NARYAv4 とも DIRAM は M1 の値と同じ)

## 1. 結論

| 項目 | 結果 |
|---|---|
| フックの呼ばれる所 | mruby-task の task.c の `execute_task()`。Task が STOPPED になり、DORMANT へ移して join の待ち手を起こした後、その一切れが例外で終わったとき (`execute_task_vm` で `mrb->exc` を拾った、または `mrb_protect_error` が捕まえた) で、結果が例外のものだけ |
| 出すもの | ログ (FMRB_LOGE)、`s_last_error_*` (set_last_error と同じ入れ物)、`notify_error_to_kernel` (カーネルの app_error → デスクトップのエラーの窓)。NoMemoryError (とその下のクラス) なら先に `log_pool_usage(ctx, "at NoMemoryError", true)` |
| 出さないもの | プログラム自身の Task (従来どおり report_mruby_result が mrb_task_run の後にバックトレースつきで出す)。止める途中のアプリ (`expected_stop`) はログだけで窓は出さない。Spinel のアプリは対象外 (触っていない) |
| アプリから見た動き | 変えていない。Task の結果 (Task#value) はそのまま、Task を作り直さず、アプリも終わらせない |
| 確認 | `rake regress` は描画 368/368、ホスト 44/45 (落ちた 1 つは前からの core_ext:test、3 章)。`rake regress:size ONLY=narya_v3,naryav4` は `size: 2 boards vs baseline 47ea37fe,b84ccf11, ok (7.0 min: NARYAv3 230s, NARYAv4 173s)`。DIRAM は NARYAv3 120,763・NARYAv4 124,378 で M1 の値と同じ (この変更で +0) |

## 2. 入れたもの

### 2.1 mruby-task の patch (lib/upstream/patch/mruby/mruby-task.patch)

- task.h: `void mrb_task_ended_by_exception(mrb_state *mrb, const mrb_task *t, mrb_value exc);` を宣言 (説明つき: スケジューラの文脈から呼ぶ、VM から確保しない・raise しない)。
- task.c:
  - `execute_task_vm_args` に `raised` を足し、`execute_task_vm` が `mrb->exc` を結果へ移すときに立てる。
  - 何もしない弱い定義 (`__attribute__((weak))`) を置く。埋め込み側が定義しなければこれが使われ、今と同じ。
  - `execute_task()` の終わりの処理 (Task が STOPPED) の最後で、`(args.raised || error) && mrb_exception_p(t->result)` ならフックを呼ぶ。
    例外の値を正常に返しただけの Task (`Task.new { RuntimeError.new }`) は `raised` が立たないので呼ばない。
- 同期実行の `mrb_execute_proc_synchronously` には入れていない (呼んだ C が結果を受け取って扱うため)。
- patch は、当たっている木から元の 4 ファイルを `git apply --reverse` で戻した写しに git diff を取り直して作った
  (`--abbrev=9`、変えた所以外は前の patch と同じ)。worktree の submodule には新しい patch が当たっている
  (tmp/applied_patches の控えは古いまま。次の setup が「当たっている」と見て控えを差し替える)。

### 2.2 土台 (main/app/fmrb_app.c ほか)

- `mrb_task_ended_by_exception` を定義 (report_mruby_result の後)。`fmrb_current()` で ctx を引き、mruby の VM で
  `ctx->mrb == mrb` のときだけ動く。
- プログラム自身の Task と見分けるため、ctx に `mruby_program_task` (Task のオブジェクトの番地、比べるだけ) を足した
  (components/fmrb_common/include/fmrb_app.h。g_ctx_pool は PSRAM なので内蔵 RAM は増えない。空きの枠に戻すときの memset で消える)。
  execute_mruby で mrb_create_task の直後に、チェックポイントからの復元では fmrb_app_checkpoint.c の resume で host task を引いた所で入れる。
- ログの形: `[task_raise] Task raiser ended: RuntimeError: task_raise: on purpose`。Task の名前が無ければ `Task ended: ...`。
  同じ文を `s_last_error_msg` に入れ、名前の欄はアプリ名。カーネルはこれを `_get_last_error` で読み、デスクトップに
  `show_error` を送る (今の仕組みのまま。新しい画面の部品は作っていない)。バックトレースは付けない (下)。

### 2.3 NoMemoryError の下で確保しない作り

フックはスケジューラの文脈 (一切れが終わった後、mrb->c は元に戻した後) で、プールが尽きたまま呼ばれうる。中で VM の
オブジェクトを作らない:

- クラス名: `mrb_class_name` は文字列を作るので使わない。`mrb_class_real(exc->c)` から上へ、`__classname__` の ivar
  (`mrb_obj_iv_get`、表を引くだけ) を読む。最上位のクラスは Symbol (`mrb_sym_name_len`、名前は静的か symbuf)、入れ子は
  String (既にある文字列)。名前の無いクラスは名前のある先祖で出す。48 B の局所の配列へ写す (symbuf は次の Symbol で上書きされるため)。
- メッセージ: `RException` の `mesg` が String ならそのまま読む (`mrb_exc_get_output` は作るので使わない)。無ければクラス名。
- Task の名前: `t->name` (String か Symbol) をそのまま読み、32 B の局所の配列へ。
- NoMemoryError かどうか: `mrb_obj_is_kind_of(exc, mrb->nomem_err のクラス)` (先祖をたどるだけ)。
- バックトレースは読まない (`mrb_exc_backtrace` は配列を作る)。
- 書式は fmrb_snprintf (スタックを食わない方) で静的な `s_last_error_msg` (PSRAM) へ。カーネルへの通知は fmrb_msg の
  1 通 (VM の外)。VM プールの行は `log_pool_usage` (estalloc の数を読むだけ) で、total・used・free・largest_free・peak・
  frag・failed_request・fails を出す。

### 2.4 シェルの b552d55c との重なり

シェルは shell_task を `rescue Exception` で包むので、Task は例外で終わらずフックは呼ばれない。二重には出ない。シェルの rescue はそのまま残した。

## 3. 確認

- `rake regress`: `regress: 368 runs (87 scenes on 6 profiles), 368 passed, 0 failed (1.3 s)`、
  `host: 45 suites, 44 passed, 1 failed (66.6 s)`。落ちたのは core_ext:test で、M1 の報告と同じくホストの mruby の link が
  prism の関数 (`pm_constant_pool_*`・`pm_arena_alloc_slow`) を見つけられないもの。core_ext は mruby-task を入れないので、この変更とは関係ない。
- ホストの試験に「Task が例外で終わる場面」は足していない。ホストの試験で mruby-task を動かすものが無く (core_ext は
  mruby-task を外す。ポートがファームのもののため)、足すには mruby-task のホスト用のポートからの作りが要る。sim の試験のアプリ (4 章) で代える。
- `rake regress:size ONLY=narya_v3,naryav4`: `size: 2 boards vs baseline 47ea37fe,b84ccf11, ok (7.0 min: NARYAv3 230s, NARYAv4 173s)`。
  regress:size は 2 機種を clean から作るので、`rake build:esp32` が S3 (NARYAv3)・P4 (NARYAv4) の両方で通ることもこれで見た。

  | 機種 | DIRAM | IRAM | ほかの内蔵 |
  |---|---:|---:|---:|
  | NARYAv3 | 120,763 (基準と −320、M1 と同じ) | 16,384 (+0) | 104 (+0) |
  | NARYAv4 | 124,378 (基準と −818、M1 と同じ) | - | 3,052 (+0) |

  基準との差はこの段より前の変更 (M1 ほか) の分で、M1 の報告の値と一致する。アプリのイメージの基準との差
  (NARYAv3 +26,848、NARYAv4 +904,576) も前の段からの積み重ねで、この変更の分 (フック 1 つと patch の数行) は小さい。
  基準は更新していない (親)。

## 4. 試験のアプリ (flash/app/test/)

| アプリ | 中身 | sim で見えるはずのもの |
|---|---|---|
| task_raise.app.rb | `Task.new(name: "raiser")` が 0.5 秒後に `raise "task_raise: on purpose"` | ログ `[task_raise] Task raiser ended: RuntimeError: task_raise: on purpose`、デスクトップのエラーの窓 (Task Raise / 同じ文)。窓の `task_raise alive N` は増え続ける |
| task_nomem.app.rb | `Task.new(name: "eater")` が 0.5 秒後から 2 KB の文字列を配列に足し続け、プールを使い切る | ログ `[task_nomem] VM pool at NoMemoryError: total=.. used=.. largest_free=..` の後に `[task_nomem] Task eater ended: NoMemoryError: Out of memory`、エラーの窓。Task が持っていた配列はごみになるので、`task_nomem alive N` は増え続ける |

## 5. 親が sim で確かめること

1. `rake build:linux` の後、sim で `/app/test/task_raise.app.rb` を起動し、上のログ (`docker logs fmruby_core | grep "Task raiser"`)・
   エラーの窓・カウンタが進み続けることを見る。
2. `/app/test/task_nomem.app.rb` で、VM プールの行と `Task eater ended: NoMemoryError` が出ること、落ちない (crash マーカーが無い) こと、
   カウンタが進み続けることを見る。プールを使い切る間にメインの Task の方が先に NoMemoryError になった場合は、
   従来の report_mruby_result の出方 (`[task_nomem] ... (NoMemoryError)` とバックトレース) になる。そのときはフックの確認にならないので、
   CHUNK を大きくするなどで再試する。
3. シェルで cat などを流し、従来どおり b552d55c の 1 行だけが出る (エラーの窓は出ない) こと。
4. 必要なら `rake regress:screens` (アプリの開閉に影響しないことの確認)。

## 6. 残り・注意

- Task#value / join で例外を受け取って扱う作りのアプリでも、窓は出る (Task が終わった時点では、後で誰かが受け取るか分からない)。
  今の木で Task.new を使うのはシェルと試験のアプリだけで、value / join で例外を受ける所は無い。
- Spinel のアプリは対象外のまま。
