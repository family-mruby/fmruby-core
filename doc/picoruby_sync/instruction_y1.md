# Y1 の指示: 棚卸し (調べるだけ)

> 状態: 完了 | 更新: 2026-12-08 | 3 つに分けてサブで並べて調べた (y1_a・y1_b・y1_c)。まとめは report/y1.md

計画は plan.md。この段は**コードを変えない**。読んで分け、見積もりを書く。

## 基準の版

| もの | 旧 (手元) | 新 (追う先) |
|---|---|---|
| picoruby | `c932f70b` | `39c6c132984c` (master、2026-12-07) |
| mruby (picoruby-mruby/lib/mruby) | `f56d44ecc` | `f601369b9` |
| mruby-compiler | `10408c327` | `27a47f9` |
| estalloc | `971b7937` (旧の置き場 picoruby-mruby/lib/estalloc) | `dd3988a` (新の置き場 picoruby-machine/lib/estalloc) |
| mruby-bin-mrbc | `8456898c` | `9cab78f` |

上流の写しは `wt/picoruby_sync/picoruby` (family-mruby の checkout と同じ階層の wt/ の下) (新の版を checkout 済み、旧のコミットも
入っている)。入れ子の submodule の中で `git diff <旧> <新> -- <path>`・`git log <旧>..<新> -- <path>`・
`git show <旧>:<path>` が使える。**この写しの checkout を変えない** (読むだけ。どうしても別の版を
見たいときは `git show` か `git worktree` を写しの中で使う)。

Family mruby の上書きの正は `fmruby-core/lib/upstream/` (patch・replace) と `fmruby-core/rakelib/setup.rake`。
`fmruby-core/components/picoruby-esp32/picoruby/` は setup が写した後の作業ツリーなので、読むのはよいが変えない。

## 分け方

上書き 1 つ (ファイル 1 つ) ごとに、次のどれかに分ける。

- **要らない**: 上流が同じ直しを入れた・同じことをしている・その仕組み自体が無くなった
- **作り直す**: Family mruby の変更は要るが、上流のファイルが変わったので当て直す
- **そのまま**: 上流のファイルがほとんど変わっておらず、今の写しをそのまま使える (差分の行数を書く)
- **分からない**: 読んでも決められない (何が分からないかを書く)

1 つごとに書く項目:

1. 上書きのパス
2. Family mruby の変更の中身 (印 "fmrb: checkpoint"・"fmrb: backport"・"fmrb: self-supplied timeslice"・
   "fmrb: fix" ごとの箇所、無印の変更も。手元の写しと `git show <旧>:<対応する上流のパス>` の差で見る)
3. 上流の旧→新で、そのファイルがどう変わったか (行数、主な変更、関係するコミット)
4. 分けた結果と理由
5. 作り直すなら、何が難しいか・どれくらいかかりそうか (小: 1 時間以内 / 中: 半日 / 大: 1 日以上)

## 担当

### y1_a: mruby 本体と mruby-task (一番重い)

- `lib/upstream/patch/picoruby-mruby/lib/mruby/` の下の全部
  (src/vm.c・gc.c・numeric.c・string.c、include/mruby.h、mrbgems/mruby-task の src/task.c・task_queue.c・gc.c・
  include/task.h・ports/freertos/task_hal.c・ports/posix/task_hal.c、mrbgems/hal-posix-task/src/task_hal.c、
  mrbgems/mruby-dir/ports/posix/dir_hal.c)
- あわせて、mruby の旧→新で次の影響を拾う (ファイル名と関数名まで):
  - mruby-checkpoint (`lib/upstream/MRUBY_CHECKPOINT_PIN`、`fmruby-core/doc/checkpoint/`) が頼る構造体
    (mrb_state・mrb_context・mrb_callinfo・RProc・REnv・mrb_irep・mrb_task) と安全点・GC の根の差し込み口の変化
  - Spinel のカーネル・エディタ・アプリが呼ぶ mruby の C API の変化 (生成された C は
    `fmruby-core/main/ruby/spinel/gen/esp32/` にある。そこで使われている `mrb_` の関数とマクロを拾い、
    新しい mruby で名前・引数・意味が変わったものを挙げる)
  - Task と Fiber の手当て (doc/reference/mruby_task_fiber.md の 3 つ) が新しい mruby-task でどう入ったか
  - mruby 本体の "fmrb: backport" ごとに、上流で直っているか

### y1_b: picoruby-mruby の残り・コンパイラ・picoruby-machine

- `lib/upstream/patch/picoruby-mruby/` のうち lib/mruby 以外 (mrbgem.rake・include/hal.h・src/alloc.c・
  src/file_ext.c・lib/estalloc/estalloc.c・mrbgems/mruby-io/mrblib/file_constants.rb)
- `lib/upstream/patch/compiler/` の 5 つ (setup.rake のコメントに、写す先と理由がある。codegen.c は上流が
  `a2c72afb` を含んだので要らない見込み。確かめる)
- `lib/upstream/replace/picoruby-machine/` (丸ごと置き換え。上流の picoruby-machine の旧→新の変化と、
  置き換えが要るままか。estalloc が picoruby-machine の下へ移ったことの影響)
- picoruby の build の仕組み (`lib/picoruby/build.rb` の写し `lib/upstream/patch/picoruby-lib/build.rb`、
  MRuby::Build の拡張、`conf.picoruby`、mrbgem.rake の新しい項目 `spec.aot` など) の変化

### y1_c: picoruby の gem と gem の構成

- `lib/upstream/patch/` の picoruby-eval・picoruby-json・picoruby-require (3)・picoruby-sandbox・
  picoruby-yaml・picoruby-env・picoruby-gpio (3)・picoruby-i2c (2)・picoruby-socket (7)・picoruby-net-http・
  picoruby-net-websocket (2)・picoruby-mbedtls
- `lib/upstream/patch/esp_littlefs` は picoruby と無関係 (components/esp_littlefs)。対象外と書くだけ
- Family mruby の gembox と build_config (`lib/upstream/family_mruby.gembox`・`family_mruby_*.rb`) が使う gem の
  名前・置き場・依存が、上流の新しい版で変わったもの (消えた gem、名前が変わった gem、新しい依存)
- `lib/upstream/hal-*`・`picoruby-*-proxy` (Family mruby が足している gem) が頼る上流の API の変化
- 上流の gembox (minimum・core・stdlib) の新しい中身と、計画の Y5 の候補 (plan.md の表) が新しい版で
  どこにあるか

## 書くもの

- `fmruby-core/doc/picoruby_sync/report/y1_a.md`・`y1_b.md`・`y1_c.md` (担当ごとに 1 つ)
  - 冒頭に、分けた結果の数 (要らない / 作り直す / そのまま / 分からない) と、大・中・小の数
  - 上書き 1 つごとの表か節 (上の 5 項目)
  - 担当の中で見つけた、計画に響くこと (想定と違った点、範囲外の変更が要るもの、上流の不具合)
- 日本語 (常体)。実在の値 (IP・機械の名前・人の名前・ホームの道) を書かない
- **git のコミットはしない**。fmruby-core の作業ツリーで変えてよいのは、自分の担当の report の 1 ファイルだけ

## 止まる条件

- 上流の写しや fmruby-core の作業ツリー (report の外) を変える必要が出たとき
- 調べる範囲が担当を大きく越えると分かったとき (越えた分は「計画に響くこと」に書いて止める)
