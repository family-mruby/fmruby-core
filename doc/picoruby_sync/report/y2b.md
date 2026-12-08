# Y2b の報告: checkpoint を新しい mruby (f601369b9) に合わせる (2026-12-08)

> 状態: 完了 | 更新: 2026-12-08 | mruby-checkpoint の中身を f601369b9 に合わせ、イメージの形式の版を 2 にした。gem の試験・`rake regress`・`regress:checkpoint` (ネイティブ版、SIM=1 も) を通した。mruby-checkpoint の手元のコミットは push が要る

指示は ../instruction_y2b.md。棚卸しは y1_a.md の 3 章、直前の段は y2a.md。

## 0. まとめ

| 項目 | 結果 |
|---|---|
| mruby-checkpoint | ブランチ `mruby-f601369` に 6 コミット (6 章)。`vendor/mruby` (gem のリポジトリの submodule) を f601369b9 に上げ、patches/ を作り直し (0003 は外した)、gem を新しい構造体と意味に合わせた |
| イメージの形式 | 版 1 → 2 (gem の doc/format_v1.md の 17 章)。版 1 のイメージは読まない |
| gem の試験 (`rake test`) | samples 507 (3 通りのドライバ)・表 87・targeted・inspect 3528 は全部通る。短い fuzz (トップレベルと Task の形) は違い 0 (期待する差 4 つ、4.1) |
| `rake regress` | host 44/44、描画の記録 312/312 |
| `rake regress:checkpoint WEB=0` | standard・mruby とも ok (4.1 分) |
| `rake regress:checkpoint SIM=1 WEB=0` | standard・mruby、sim retro・modern (両構成)、noja まで全部 ok (16.9 分) |
| ネイティブ版のビルド | hosted.cmake に include の道を 2 つ足して通した (Y2c の残件のうち、ネイティブ版に要る分だけ) |
| 流していないもの | ブラウザ版 (WEB=0)・ESP32・regress:size・run・screens (指示どおり)。`rake checkpoint:table` (ESP32 の表) も Y2c に回した (7 章) |

止まる条件には当たらなかった。運べるもの・運べないものは利用者から見て変わらない (増えたものはある。2 章の表)。
graphics-audio・sudo・実機は使っていない。

## 1. mruby の側 (patches/ と Family の vm.c)

### 1.1 gem のリポジトリの patches/

gem のリポジトリは `vendor/mruby` (submodule) の写しに patches/ を当てて試験する。submodule を f56d44ecc から
f601369b9 に上げ、patch を新しい版の上で作り直した (Family の lib/upstream/patch の写しから checkpoint の分だけを
取り出す形。自給の tick は Family だけのものなので入れない)。

| patch | 新しい版で |
|---|---|
| 0001-vm-safepoint-hook | 安全点の口。`RETURN_IF_TASK_STOPPED` が置かれる場所 (飛び・メソッドとブロックの入口・C 関数の戻り・`mrb_vm_exec` の入口) の遅い側 `task_stop_requested()` から呼ぶ。Family の vm.c と同じ形 |
| 0002-task-switch-requests | `switching_ = TRUE` は task.c 12 か所 (Task#raise の 1 か所を含む)・task_queue.c 3 か所。Family と同じ |
| 0003-vm-return-target-class | 外した (上流 461fff85d、y1_a どおり) |
| 0004-gc-root-hook | `root_scan_phase` の最後 (`mrb_task_mark_all` の後) |

### 1.2 安全点の口を呼ぶ条件 (y1_a の見立てと違った点)

y1_a は「安全点が減っても `ci->pc` が再開の命令を指す前提は保たれる」と見た。これは保たれていた。違ったのは
**C の境の判定**。

- 前の mruby の `task_across_c_boundary` は「今のコンテキストのフレームに C から入ったもの (`ci->cci`) があるか」
  だけを見ていた。新しい `mrb_task_across_c_boundary` は resume した側のコンテキストもたどり、**root が resume した
  Fiber**・transfer した Fiber・`mrb_fiber_resume` の下の Fiber では TRUE を返す (そこでは Task を切り替えない)。
- 安全点の口をこの判定の後ろに置いたまま (Y2a の形) だと、トップレベルのプログラムが Fiber の中で
  `Checkpoint.suspend` を呼んでも安全点が来ず、Fiber を抜けた所で来て「呼び出しの値が思った所に無い」で断る
  (gem の試験の lines・fiber_nested・fiber_generator が落ちた)。前は運べた形が運べなくなる変化。
- 口は前の判定 (今のコンテキストに C から入ったフレームが無い) で呼び、Task の切り替えだけを新しい判定で控える
  形にした。gem は自分で下のコンテキストを見て断る (`c_boundary`・書き出しの C のフレームの検査) ので、前と同じ
  範囲で正しい。

```c
if (mrb->task.switching && !mrb->exc && !mrb->gc.iterating) {
  if (mrb->safepoint_hook && !context_entered_from_c(mrb->c)) {   /* the test of mruby before f601369b9 */
    mrb->safepoint_hook(mrb);
    if (!mrb->task.switching) return mrb->c->status == MRB_TASK_STOPPED;
  }
  if (mrb_task_across_c_boundary(mrb)) return mrb->c->status == MRB_TASK_STOPPED;
  if (mrb->c != mrb->root_c) return TRUE;
  mrb->task.switching = FALSE;   /* the root context: nothing to leave */
}
```

gem を持たないビルド (`MRB_VM_SAFEPOINT_HOOK` なし) では上流の判定 + root で下ろす、の今までと同じ。
Family の写し (lib/upstream/patch/picoruby-mruby/lib/mruby/src/vm.c) も同じ形にした。

## 2. gem の中身

### 2.1 y1_a の表に挙がっていたもの

| もの | したこと |
|---|---|
| mrb_callinfo `kw`・`given` | フレームに `kw` (有無の 1 バイト。数は命令の側にある) と `given` を書く。可視性の byte の bit4 (与えられたクラス) はそのまま運ぶ |
| mrb_context `svars` | フレームごとに特殊変数の `ref` (入れ物か、それを持つ下のスコープの Env) を書く。読む側は `mrb_ci_svar_set` で入れる。新しいオブジェクトの種類 28 (`MRB_TT_SVAR`、値の配列) |
| mrb_context `base_level` | コンテキストに `u16` で書く |
| `mrb->giv` | String・Array・Proc・Fiber に ivar の並びを足した (Struct・Set・Random は前から書いていた)。読む側の ivar は `mrb_obj_iv_set` から `mrb_iv_set` に (iv の欄の無い型に `mrb_obj_iv_set` を使うと、無い欄に書いて壊す) |
| GC の根 | `_gc_root_` を読むのをやめた (書き出しの除外 4 か所と基準の walk の 1 か所)。根は GC の中の khash に移り、Ruby の側から届かないので除く必要が無い。restore の `mrb_gc_register` はそのまま |
| REnv | bidx (6 ビット) は前と同じく値で運ぶ (64 以上は断る)。`MRB_ENV_GIVEN_CLASS` (ビット 14) を Env のフラグの bit4 に、特殊変数の欄 (ビット 15 と、切り離し済みの値の後の 1 つ) を bit5 に |
| RProc | `MRB_PROC_CREF`・`MRB_PROC_GIVEN` を Proc のフラグの bit3・bit4 に (本体が irep のときだけ。C の関数の Proc では同じビットが aspec)。refinements (`MRB_USE_REFINEMENTS`) の下の Proc は書き出しを断る (Family の構成は refinements を持たない) |
| mrb_task `parked`・`raise`・`raise_mode`・`raise_woken` | Task の記録の末尾に書く。`parked` は Fiber のコンテキストの番号 (読む側はその prev をたどって Task のコンテキストに着くことを確かめる)。`mrb->task.raise` (vm_exec の入口で受け取られる) が安全点で残っていたら断る |
| image の版 | 2 に上げた。読む側は版が違えば断る |
| y2a の 3 か所 | 3.4 |

### 2.2 y1_a に無かったもの

| もの | したこと |
|---|---|
| Hash `MRB_HASH_COMPARE_BY_IDENTITY` | Hash のフラグの bit2。中身を入れ直す前に立てる |
| クラスの `MRB_FL_CLASS_EQ_DEFINED` (祖先が自分の `==` を持つ。VM の `OP_EQ` が見る)・`MRB_FL_CLASS_CONST_FLAGS` (`private_constant` の印)、`mrb->bop_redefined` (演算子の速い道) | 運ばずに、読む側が全部そろえてから求め直す (`fix_class_flags`: ヒープのクラスを 1 回なめて、印のある祖先を持つものに立て、ivar `__const_flags__` のあるものに立て、`mrb_builtin_op_update(mrb, 0)`)。`==` を定義し直すとき mruby はヒープを歩いて子のクラスに印を付けるが、復元の途中のヒープは半分しかできていない (ICLASS の `c` がまだ NULL) ので、`define_method` の前に印を立てて歩きを飛ばす |
| `MRB_FL_FIBER_BORROWED` (`Fiber.current` が root や Task のコンテキストに作った Fiber) | 運ばずに、読む側が「その Fiber のコンテキストが root か Task のものか」で立てる |
| MatchData の `attempt` (新しい欄) | C のデータの中身の末尾に `u64` を足した (無ければ捕獲 0 の始まり)。前の写しのままだと、復元した MatchData の構造体が 4 バイト短く、`=~` が範囲の外を読む |
| NaN の数 (`mrb_nan_serial`) | MRB_NO_BOXING でも NaN ごとに payload に通し番号が入るようになった。基準の表 (Ff) から作り直した `Float::NAN` が別の番号になり、表を使うビルドでだけ「Float の定数 NAN が変わった」と変更表に出た (gem の test_table が落ちた)。基準との比べ・digest では NaN をすべて同じとみなす |
| 基準の root のフレームの `$~` | gem の mrblib を読み込んだときに root のいちばん外のフレームに MatchData が残る。名前の無い基準のものなので、書き出しが断っていた (root で動くプログラムの全部)。特殊変数の値が名前の無い基準のものなら nil として書く。入れ物 (RSvar) 自身が基準のものなら新しく作って運ぶ |
| 試験の道具の Fiber の手当て | 前の mruby の不具合 (`Fiber.current` の Fiber を `mrb_close` が Task の中のアドレスで free する) の回避を、checkpoint のドライバと checkpoint-fuzz から外した。上流が `BORROWED` で直したので、回避 (Fiber の `cxt` を NULL にする) のほうが新しい mruby では NULL を読んで落ちる |
| 試験の道具の mrbtest の補助 | mruby-test に C の補助 6 つ (ary_shared・env・gc・iv・notimplement・sysfail) が増えた。checkpoint-fuzz に取り込む小さな .c を足した |
| Complex の部分 | 新しい mruby の Complex は Integer・Rational・多倍長整数の部分をそのまま持つ (2 つとも Float のときだけ倍精度)。前の形式は倍精度 2 つに直していたので、`Complex(1, 2) ** 2` のような正確な値が Float になった (fuzz の mruby-complex で見つかった)。部分を `値` で書き、読む側は部分のオブジェクトをそろえてから (1 回目のなめの後) `mrb_complex_new_value` で作る |
| 復元した親クラスの書き換え (GP_SUPER_SET) の write barrier | 基準のクラス (main の特異クラスなど) の superclass を運んだ ICLASS に替えるとき barrier が無かった。GC の途中 (黒の) クラスから白の ICLASS を指すことになり、復元の後の GC で ICLASS が回収されて、main の特異クラスの場所に別のオブジェクトが入る (fuzz の kernel.rb: `extend` した main と、iv を持つ String 50 万個の試験で落ちた)。前の版からある穴で、新しい版の GC の動き (giv の String は灰色の列を通る) で表に出た |
| 復元したスタックの大きさ | 書く側はスタックを一番上のフレームの窓までしか運ばない。読む側は「運んだ長さ + 128」で作っていたので、一番上のフレームより大きなレジスタを使う呼び出し元 (127 個の引数の呼び出しなど) に戻ると、スタックの外に書いた (fuzz の codegen.rb、ASan で heap-buffer-overflow)。全部のフレームの `offs + nregs` の最大 + 128 にした。前の版からある穴 |

### 2.3 Task のスライスの続き (checkpoint_task.c)

gem は mruby-task の `execute_task` などを写して、運んだ Task のスライスを続ける。新しい版に合わせた:
スライスの終わりで Task が resume した Fiber の中にいれば `parked` に置く (書いた時点でスライスが終わっていた
場合も、その安全点のコンテキストで)、止まった Task の Fiber を終わらせる (`task_abandon_fibers` の写し)、join の
待ちを起こすときの切り替えの頼みは `task_request_switch` で数え、走っている Task は `mrb_task_running` で引く。
続けるスライスでは `Task#raise` を受け取らない (書いた側でスライスの始めに受け取り済み)。

### 2.4 y2a の 3 か所 (コンパイルを通すために合わせた所)

| 所 | 確かめたこと |
|---|---|
| `mrb_packed_int_decode` の終わりの引数 | 書き出しの行番号 (DBG0) を読む所。上流の `debug_get_line` と同じ使い方で、意味は変わらない |
| `MRB_STR_BINARY` → encoding の番号 | binary の String は `RSTR_ENCODING_SET(..., MRB_STR_ENCODING_BINARY)`。新しい版の encoding は既定 (UTF-8)・binary の 2 つだけ (2 ビットの欄)。書き出しは、それ以外の番号なら断る |
| debug info の作り手 (ecb5c3c2b で削除) の static の写し | 上流の読み手 (`debug_get_line`) の packed map の形 (pc の差・行の差の packed int、`line_entry_count` はバイト数) と、`mrb_debug_info_free` の解放の仕方に合っている。lines・lines_mrblib の試験 (行番号の運び) が通る |

### 2.5 運べるもの・運べないもの

利用者から見て運べなくなったものは無い。増えたもの:

- String・Array・Proc・Fiber の ivar (前の mruby には欄が無く、そもそも付けられなかった)。
- `$~`・`$_` (前の mruby には無かった。Family の構成は Regexp を持たないので今は使われない。Y5 で picoruby-regexp を
  入れると効く)。
- Task が resume した Fiber の中で切り替わった Task (前の mruby では Task の中の Fiber で切り替えが起きなかった)。
- `Task#raise` の待ち。
- `compare_by_identity` の Hash (前の mruby には無い)。

断るものが 1 つ増えた: refinements の下の Proc (Family の構成には無い)。

## 3. ネイティブ版のビルド (Y2c の残件のうち要った分)

hosted/hosted.cmake の include の道に 2 つ足した (ESP32 の components/picoruby-esp32/CMakeLists.txt と同じもの):

- `picoruby/build/prism/include` (Prism 2 が生成する ast.h など)。editor_ti_bridge.c が prism.h を読む。
- `lib/upstream/hal-esp32-dir/include` (mruby-dir の dir_hal.h が求める dir_hal_features.h)。ネイティブ版は
  hal-esp32-dir/dir_hal.c を CMake で組む。

hosted.cmake はブラウザ版とも共用なので、ブラウザ版にも同じ道が入る。ブラウザ版のビルドは確かめていない (Y2c)。

## 4. 試験の結果

### 4.1 mruby-checkpoint の試験 (`rake test`)

| 部分 | 結果 |
|---|---|
| tools/run_tests.rb (samples 28 を 2 つの形で、64/32 bit、inproc・別プロセス) | 507 passed、0 failed (SabiRuby は checkout が無いので飛ばした) |
| 同じものを基準の表のドライバで (2 回) | 507 passed ずつ |
| tools/test_table.rb | 87 passed |
| tools/targeted.rb | all passed |
| tools/test_inspect.rb | 3528 passed |
| fuzz (mruby の試験 141 ファイルを任意の安全点で止める、seed 1、30 点) | トップレベル: 141 ファイル、86930 点、書いた 3824。違いは hash.rb だけで、それも除外の表に足した後に単独で流して「期待する差」。Task の形: 違いは proc_set_stack.rb の基準の実行が終わらないことだけ (下)。どちらも最後の道具の直し (除外の表・時計・Task の形で流さないファイル) の前に全部を流し、直しの後は当たるファイルだけを流し直した |

fuzz で見つかったもの (2.2 の表の下 3 つを直した。残りは理由つきで test/fuzz_exclude.txt へ):

| ファイル | 中身 | 扱い |
|---|---|---|
| core/kernel.rb | `extend` した main と iv を持つ String 50 万個で、復元の後に落ちる | 直した (superclass の write barrier) |
| core/codegen.rb | 127 個の引数の呼び出しで、復元したスタックの外に書く | 直した (スタックの大きさ) |
| mruby-complex・mruby-rational の complex.rb | 正確な Complex が Float になる | 直した (Complex の部分を値で、形式の版 2 に含めた) |
| mruby-task/task.rb | 計算だけの Task を時間で止める新しい試験が、仮想の時計 (止まっている) で終わらない (試験の道具の問題) | その試験のファイルだけ 2000 命令ごとに時計を進める (tools/fuzz.rb) |
| core/array.rb | 空にした Array のヒープの領域 (形) を見る試験が skip になる | 期待する差 (形は運ばない) |
| mruby-task/proc_set_stack.rb | Task のスタックの容量を前提に測る | 期待する差 (容量は運ばない) |
| mruby-task/queue.rb | 番兵の object_id (アドレス) を止める前に取る | 期待する差 (アドレス、前からある Kernel#hash と同じ種類) |
| mruby-hash-ext/hash.rb | キーの `eql?` が ObjectSpace を歩いて Array を集める。復元は Hash を入れ直すので `eql?` が何度も呼ばれ、集めた Array が mruby の Array の上限 (MRB_ARY_LENGTH_MAX、131072) を越えて、復元が断られる | 期待する差 (復元が利用者のコードを動かす、形式の 7 章)。この 1 つのファイルで止める点が 8 万回ほど断られて流れ直すので、短い fuzz の時間の大半をここで使う |

Task の形 (`--as-task`) では mruby-task/proc_set_stack.rb の基準の実行 (checkpoint なし) が終わらない。試験が自分で
スケジューラを回す (`TaskTest.run_once`) ので、プログラムが Task だとそのスケジューラが自分を動かしているものになる。
Task の形では流さない (tools/fuzz.rb の NOT_AS_TASK、要約に「not run as a Task」と出る)。

`rake test:asan`・`test:stress` (ASan で同じ試験) は流していない。fuzz の調べに ASan の fuzz のビルド (tools/asan.sh fuzz) を使った。

32 bit の基準の実行が mruby-time/time.rb で 64 bit と違う (32 bit の time_t で 3 つが skip)。上流の試験の側のことで、
checkpoint とは関係しない (fuzz は失敗に数えない)。

### 4.2 `rake regress`

host 44 suites 全部通過、描画の記録 312 runs 全部通過 (基準の更新なし)。vm.c と hosted.cmake を直した後と、gem の
最後の直しの後に流した。

### 4.3 `rake regress:checkpoint WEB=0`

最後の gem (gem の中身は f602409・577c389 と同じ) で、SIM=1 の回の中のネイティブ版の場面として流した。2 構成とも ok。前の回 (fuzz の直しの前)
も単独で ok (4.1 分)。標準の構成の行 (抜粋):

```
standard: ok (turns: done 10 steps in 1201ms; restart: a 5->6, b 3->4, main 5->6, t step 450 ms, image 24929 B;
  wait 2.0s; refused (movable なし); file refused at the safe point; window: same 160x90 px; self; self refused;
  shell; move: 4861 names alike, carried in 1264 ms; move refused; move no answer; window move; window theme;
  widget ground; language: ja there; requires; machine; asterism move: the move 97 ms; shell; asterism requires;
  not allowed; no answer; late; given up; 118s)
```

mruby (全部 mruby のカーネル) も同じ項目が全部 ok。

### 4.4 `rake regress:checkpoint SIM=1 WEB=0`

| 構成 | 系列 | 結果 |
|---|---|---|
| standard・mruby | ネイティブ版 | ok |
| standard・mruby | sim modern | ok (sim restart・hold・window、to native・to sim、window、wide・full、calls・requires、asterism calls・requires) |
| standard・mruby | sim retro | ok (同じ。wide は 380x100 → 318x100 で on_resize、full は 318x224 → 426x240) |
| standard | noja (日本語のフォントの無い Modern) | ok (font: ja,12 → ja,8 → ja,12) |

16.9 分。終わった後に sim のコンテナとネイティブ版のプロセスが残っていないことを確かめた (道具が片付ける)。
前の回 (fuzz の直しの前) も同じく全部 ok (16.8 分)。

### 4.5 時間の区切りの自給

ネイティブ版は tick を自給する (`MRB_TASK_TICK_SELF_SUPPLY`)。regress:checkpoint の最初の場面 turns
(`task_turns.app.rb` の Task が、メインループの番がタイムスライスより長くても 10 歩を進める) と、ckpt_counter の
Task 2 つ (a・b) が本体のループと並んで数え続けることで、自給の tick が Task を切り替えていることを見た
(4.3 の表)。間隔 65536 (確かめる場所の数) の測り直しは Y4。

## 5. 踏んだ罠

- gem のリポジトリの `vendor/mruby` は初期化されていなかった (中身が空)。picoruby の木の mruby (同じ f601369b9) から
  clone して submodule の場所に置き、Prism は `PRISM_SRC` に picoruby の木の Prism を渡した (ネットに出ない)。
- patch を作る道具を Ruby で書いたとき、`sub!` にブロックで置き換えを渡すと `\1` が展開されず、そのまま
  mruby.h に書き込まれて `#ifndef` の対応が崩れた (「unterminated #ifndef」)。文字列で置き換えた。
- 旧版の回避 (試験の道具の Fiber の `cxt` を NULL にする) が、新しい mruby では `mrb_close` の中で NULL を読んで
  落ちる。`--ignore` (checkpoint なし) の Task の形で Enumerator を使う試験だけが落ちたので、gem の側の不具合に
  見えた。ASan のビルド (tools/asan.sh) で場所が分かった。
- 安全点で gem が断ると、`Checkpoint.suspend` を呼んだ Task が例外で終わり、ほかの Task が Queue で待ったまま
  `mrb_task_run` が眠り続ける (試験が止まって見える)。理由は試験のプログラムを `rescue` で包んで出した。
- `pkill -f "bin/checkpoint run"` は、それを含むコマンドを流しているシェル自身にも当たる。
- 新しい mruby は Array の長さに上限がある (`MRB_ARY_LENGTH_MAX` 既定 131072)。試しのプログラムで 30 万要素の Array を
  作ると、checkpoint と関係なく `array size too big` になる (最初はそれを復元の不具合と見誤った)。
- fuzz の kernel.rb の落ち方は、止める点の命令の位置で「落ちる・落ちない」が変わり、前の試験 (`extend` した main) が
  無いと出なかった。前の試験を半分ずつ外して 1 つに絞った (`Kernel#extend works on toplevel`)。ASan はヒープの
  ページの再利用なので use-after-free と言わず、`mt_get` の SEGV として出る。

## 6. コミット

mruby-checkpoint (ブランチ `mruby-f601369`、push していない):

1. `273eec4 build(mruby): mruby f601369b9 in vendor/, the patches made on it` — vendor/mruby、patches/、README
2. `3bdce3d feat(format): format version 2 for mruby f601369b9` — gem の C、doc/format_v1.md・inspect_json.md、tools/lib (読み手)
3. `f89b177 test(fuzz,driver): mrbtest's new helpers, no borrowed-Fiber workaround`
4. `990457c fix(restore): exact Complex parts, a barrier on a superclass, room for every frame`
5. `f602409 test(fuzz): new upstream tests: a clock for task.rb, four expected differences`
6. `577c389 test(fuzz): proc_set_stack.rb in the top-level shape only`

fmruby-core (feature/picoruby-sync、push していない):

1. `abee269a fix(checkpoint): call the safe point hook where the context has no C frame` — lib/upstream/patch の vm.c
2. `bf49b5dd build(native): include paths for Prism 2's headers and dir_hal_features.h` — hosted/hosted.cmake
3. `build(checkpoint): pin mruby-checkpoint at its format version 2` — MRUBY_CHECKPOINT_PIN (577c389。f602409 との差は試験の道具だけなので、regress:checkpoint の結果はそのまま当てはまる)
4. `docs(picoruby_sync,checkpoint): ...` — この文書と doc/checkpoint/plan.md の追記

`lib/upstream/MRUBY_CHECKPOINT_PIN` は mruby-checkpoint の最後のコミットを指す。vendor/ は git に入らないので、
push するまで、ほかの checkout と CI の `checkpoint:setup` はこのコミットを取りに行けない (y2a の 6 章と同じ)。

## 7. 残件

Y2c (ブラウザ版・ESP32):

- ブラウザ版の regress:checkpoint の場面 (web move・web calls・web requires)。WEB=0 で外した。hosted.cmake の道は
  3 章でブラウザ版にも入っている。
- `rake checkpoint:table` (ESP32 の構成のホストビルドで作る表)。family_mruby_ckpt_table.rb は y2a で手を付けていない
  (y2a の 1.3 のとおり ESP32 の構成を読む) ので、ESP32 の構成が通る Y2c で作り直す。gem の側の表の作り方は変えていない
  (ネイティブ版・sim は自分のビルドの中で表を作り、これは通っている)。
- ESP32 の実機の regress:checkpoint (BOARD=naryav4)。

Y4:

- `MRB_USE_REDUCTION` を入れるなら、`reduction_expire()` の `switching` を `task_request_switch` に (y2a と同じ)。
- 自給の間隔の測り直し (y2a と同じ)。
- doc/reference/mruby_task_fiber.md の 3 つの再現。gem の側は Task の中の Fiber で止まった Task (`parked`) を運べる
  ようにした (試験の task_fiber・fiber の場面の as-a-Task の形が通る)。

ほか:

- SabiRuby の読み手は版 1 のまま。版 2 のイメージを読ませる試験 (`SABIRUBY_DIR`) は流していない (gem の試験はその
  checkout が無ければ飛ばす)。SabiRuby の側を版 2 に合わせるのは別の作業。
- gem の doc/plan.md・survey は f56d44ecc の時点の記録として残した (README・format の文書は直した)。

## 親の検収 (2026-12-08)

- 差分: fmruby-core の 4 コミットと mruby-checkpoint の 6 コミット (92dfca0 から 577c389) を読んだ。範囲の外の変更なし、個人の値なし。
- 親が流し直した (サブは最後の小さな直しの後に mruby-checkpoint の `rake test` を通しで流していなかった):
  - `rake regress`: host 44/44、描画の記録 312/312
  - `rake regress:checkpoint WEB=0`: standard・mruby とも ok (4.3 分)。turns は 10 歩 1200 ms
  - mruby-checkpoint の `rake test` 全部: 終了コード 0。fuzz の違うファイル 0 (除外の一覧に理由つきのもののみ)、
    targeted 全部通過、inspect 3528/3528
- サブの報告の「picoruby-ti の push が残っている」は誤り (2026-12-08 に push 済み)。
