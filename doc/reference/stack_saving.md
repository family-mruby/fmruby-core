# C のスタックを節約する (アプリと mrbgem を書く人へ)

> 状態: 完了 | 更新: 2026-12-23 | アプリのタスクの C スタックは 16 KB で、普通に動いているだけで約 9 KB 使う。残りは C から Ruby を呼び返す入れ子の 2 段分しかない。スタックを積む書き方・積まない書き方の実測 (P4)、mrbgem の C と mrblib の注意、溢れたときの調べ方

## 1. まず 3 つ

1. **残りは約 7 KB。** ユーザアプリのスタックは 16 KB (内蔵 RAM)。VM が立ち上がって `on_create` に入った
   だけで約 9 KB に届いている。
2. **C の関数から Ruby を呼ぶたびに約 3.4 KB 積む。** VM の本体 (`mrb_vm_exec`) が C のスタックに
   もう 1 つ乗るため。**2 段までは入り、3 段目で溢れる**と考える。
3. **溢れると例外ではなく端末ごと再起動する。** `rescue` では受けられない。**sim・ブラウザ版・ネイティブ版は
   スタックが大きく、そこで動いても ESP32 で溢れることがある。**

Ruby のメソッドの呼び出しの深さは別の話で、そちらは VM のプールを使う (深すぎれば `SystemStackError`)。
C のスタックが減るのは、間に C の関数がはさまるときだけ。

## 2. Ruby の書き方と C のスタック (P4 での実測)

自分を呼び直す形で 3 段と 6 段に入れ子にし、スタックの残りの差から 1 段分を出した。

| 1 段あたり | 書き方 |
|---|---|
| **増えない** | メソッドの呼び出し、`each`・`times`・`map`・`sort_by`・`Hash#each` のブロック、`new` (`initialize`)、`send`、`method_missing`、`instance_eval`、`begin / rescue`、`"#{obj}"` の `to_s`、`eval` |
| **約 3.4 KB** | `sort { }` のブロック、配列やハッシュの `inspect` から自作の `inspect`、配列の `==` から自作の `==` |
| **約 3.6 KB** | `Hash.new { }` の既定値のブロック |

「増えない」は、起動のときに使った深さ (約 9 KB) を 6 段でも超えなかった、という意味。

1 回だけ使ったときに、その深さをさらに超えた量:

| 使ったもの | 超えた量 |
|---|---:|
| 正規表現 (`=~`・`gsub`)、`MbedTLS` を初めて使う | 約 1.1 KB |
| `JSON.generate`・`JSON.parse` (3 段の入れ子)、6 段の配列の `inspect` | 約 1.4 KB |
| `format`・`puts`・`Time`・`File.open` のブロック・`max { }`・`min_by`・`inject`・描画・`require` | 超えない |

`require` と `eval` のコンパイルは専用のスタックで動く ([compile_stack.md](compile_stack.md))。

## 3. アプリを書くとき

- **`sort { }`・`Hash.new { }` のブロックと、自作の `inspect`・`==` の中は軽くする。** その中から、また同じ種類の物や、
  gem を初めて使う処理を呼ばない。
  - `sort { |a, b| a.x <=> b.x }` は `sort_by { |a| a.x }` に。
  - 木やグラフを `inspect`・`==` でたどらない。自分のメソッドで順にたどる (メソッドの再帰は C のスタックを使わない)。
- **JSON・Asterism・Net・Regexp などは、浅い所 (`on_create` の先頭など) で一度使っておく。** gem は名前を初めて使った所で
  初期化され、その場のスタックを使う。
- **`task_stack_kb` は最後の手段。** スタックは一続きの内蔵 RAM で、増やすとほかのアプリが動いているときに
  起動を断られる ([internal_ram_budget.md](internal_ram_budget.md))。要るのは、作りとして深い物 (Sinatra は 40) だけ。
- **残りを見る。** 端末でひととおり動かした後の `stack_free` (`GET /app/list`、AI の開発環境では `device_run` の `ps`) が、
  そのアプリの**一番減ったときの残り** (バイト)。**2 KB を切ったら直す。** 4 KB を切っていたら、これ以上深くしない。
  アプリの中からは `FmrbApp.ps` の `:stack_water`。

## 4. mrbgem を書くとき

### C の側

- **大きな局所変数を置かない。** 1 つの関数で 256 B を超える配列や構造体は、`mrb_malloc` か String のバッファに。
  1 KB のバッファは、残り 7 KB の 7 分の 1。
- **C から Ruby を呼ばない。** `mrb_funcall`・`mrb_yield`・`mrb_load_proc` は 1 回で約 3.4 KB。繰り返しは mrblib の Ruby に書き、
  C は 1 回分の計算だけをする (`each` を Ruby で書けば増えない)。
- **`mrb_funcall` の中で呼ばれる側にも、また C から Ruby を呼ぶ物を置かない。** 入れ子は 2 段まで。
- `mrb_protect_error` は 1 回で約 0.5 KB。入れ子にしない。
- C の再帰は、深さの上限を決めるか、繰り返しに直す。

### 使うときまで初期化しない gem (lazy)

- **gem の初期化は、アプリのスタックの上で動く。** 起動のときとは限らず、アプリが名前を使った深さから始まる。
- **mrblib の一番外側では、定義だけをする。** 表の計算やファイルの読み込みを置かない。
- **mrblib の一番外側で、ほかの lazy な gem の名前を使わない。** 初期化の途中で次の初期化が始まり、1 つにつき
  約 3 KB 積む。要るなら `mrbgem.rake` の `add_dependency` に書く (先に順番に初期化される)。
- **複数の gem で同じモジュールを開く** (`module Fmrb`・`Net`・`MIDI`) ときは、
  `lib/gems/picoruby-fmrb-app/src/lazy_mrblib.c` の `lazy_shared_module` に足す。足さないと、1 つ目の gem の `module` の行で
  残りの gem の初期化が入れ子で始まる。

### 確認方法

1. gem を最初に使うだけのアプリを、`task_stack_kb` を書かずに ESP32 で動かす。
2. `stack_free` を見る。lazy の gem を使った直後で 5.3〜5.8 KB 残るのが今の普通の値。
3. 大きいフレームは `riscv32-esp-elf-objdump -d build/fmruby-core.elf` の `addi sp,sp,-N` で探す。
   `mrb_vm_exec` は 2,528 B。

## 5. 溢れたとき

シリアルに次が出て再起動する。

```
Guru Meditation Error: Core  1 panic'ed (Stack protection fault).
Detected in task "FFT Bench" at 0x40256fdc
```

- `Detected in task` がアプリの名前。
- 止まった番地が `mrb_vm_exec` の先頭なら、C から Ruby へのコールバックが重なっている。2 章の「約 3.4 KB」の書き方と、
  そこで初めて使った gem を疑う。
- ほかの関数なら、その関数の局所変数を見る。
- 切り分けには一時的に `task_stack_kb = 40` を入れ、動いたら `stack_free` から使った量を出す。直したら外す。

## 6. 実例: FFT のアプリが起動で落ちた (2026-12-23)

`FftNative` を使うと FFT の gem の初期化が始まり、その中の `module Fmrb` が、同じモジュールを使う Raycast と
Spinel の見本の gem の初期化を入れ子で始めていた。VM が 4 つ重なり、16 KB を超えて再起動した。モジュールを先に
作り、gem を 1 つずつ順番に初期化するように直して、残りは 5.8 KB になった。`Net` (HTTP と WebSocket) と `MIDI` にも
同じ形があり、一緒に直した。

## 測った条件

P4-Nano (RISC-V)、`-O2` のファーム。S3 (Xtensa) は測っていない。フレームの大きさはコンパイラとファームのバージョンで変わるので、
数字は目安として使い、決めるときは `stack_free` を見る。
