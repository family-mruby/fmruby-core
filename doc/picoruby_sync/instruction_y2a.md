# Y2a の指示: 版を上げ、sim (Linux) が上がって rake regress が通るまで

> 状態: 完了 | 更新: 2026-12-08 | Y2 を 3 つに分けた最初 (report/y2a.md)。Y2b は checkpoint、Y2c はブラウザ版・ネイティブ版・ESP32

計画は plan.md、棚卸しは report/y1.md (まとめ) と y1_a.md・y1_b.md・y1_c.md (上書き 1 つごとの表)。
**作り直しの中身と理由は y1_*.md に書いてある。まずそれを読む**。

## Y2 の分け方

| 段 | 終わりの形 |
|---|---|
| **Y2a (これ)** | pin を上げ、上書きを y1 の表どおりに外す・作り直す。sim (Linux、Retro と Modern) が上がり、`rake regress` が通る |
| Y2b | mruby-checkpoint を新しい mruby に合わせ、checkpoint の表を作り直す。`regress:checkpoint` が通る |
| Y2c | ブラウザ版・ネイティブ版・ESP32 の 4 機種のビルドと起動 |

Y2a では checkpoint を**ビルドから外さない** (fmruby-core/CLAUDE.md: ソースをビルド対象から外すのは禁止)。
コンパイルが通るところまで合わせ、checkpoint が正しく動くかは Y2b で見る。コンパイルを通すための最小の
合わせ方 (型の名前・メンバの移動) は Y2a でしてよい。中身の作り直しが要ると分かったら、Y2b に回すと
report に書く。

## 追う版

| もの | 新しい pin |
|---|---|
| picoruby (components/picoruby-esp32/picoruby) | `39c6c132984c` |
| mruby (picoruby-mruby/lib/mruby) | `f601369b9` |
| mruby-compiler | `27a47f9` |
| estalloc (新しい置き場 picoruby-machine/lib/estalloc) | `dd3988a` |
| mruby-bin-mrbc | `9cab78f` |

上流の写し `wt/picoruby_sync/picoruby` (family-mruby の checkout と同じ階層の wt/ の下) は読むだけ。
fmruby-core の submodule は、picoruby の pin を上げ、入れ子の submodule を上流の picoruby が指す版にする
(`git submodule update --init --recursive` の後、要る入れ子だけ)。

## やること

1. ブランチ `feature/picoruby-sync` (fmruby-core、develop から切ってある) で作業する。
2. pin を上げる。
3. y1 の表で**要らない**とした 22 を外す (lib/upstream のファイルを消し、rakelib/setup.rake の写す行も消す)。
4. **作り直す**とした 33 を当て直す。正は lib/upstream と setup.rake。決まっていること:
   - vm.c: 新しい確かめの場所 (飛び・メソッドの入口・C 関数の戻り) に、checkpoint の安全点と時間の区切りの
     自給を置き直す。自給の間隔の値は今のまま (65536) にし、意味が変わったことを report に書く
     (測り直しは Y4)。`MRB_USE_REDUCTION` は**入れない** (入れるかはユーザが決める、Y4)。
   - mruby-task の task.c: 上流の `mrb_task_set_scheduler_hook` で写しを小さくできるならそうする。
   - alloc: Family mruby の VM ごとのヒープを、上流の新しい置き場 (picoruby-machine の heap.c・mruby/alloc.c) で
     上書きし直す。`mrb_get_estalloc_stats`・`mrb_get_estalloc_usage`・`picorb_abi_mrb_state_size` も移す。
   - estalloc の置き場: setup.rake の picoruby-machine の `setup_mirror` が lib/estalloc を消さないようにする
     (keep か、重ねる形に)。
   - コンパイラ: Prism 2。Family の割り当て口 (prism_xallocator.h・ccontext.c) は残し、上流の「大きさ 0 の割り当て」の
     直しを取り込む。全部の build config に `MRC_USE_THREAD_LOCAL`・`PM_ARENA_INITIAL_SIZE=2048`・
     `PM_CONSTANT_POOL_MIN_CAPACITY=128` を足す (y1_b)。
   - mruby-dir: **mrbgem.rake を上書きして mruby-io の依存を外す** (ユーザ決定 (a))。`dir_hal_features.h` を
     Family の hal-esp32-dir・hal-dir-fmrb に置く。Dir.glob は使えないままでよい。
   - picoruby-gpio の gpio.c: 上流の直し (af95a38c、`pin_num` の int と mrb_int) を取り込む (ユーザ決定)。
   - picoruby-json の json.rb: 上流の版にする。Family の写しの「ブラウザ版の Regexp の判定」は要らない。
     例のコメントの MAC を伏せる手当ては残す。
   - picoruby-eval の eval.c: 1 行の直し (mrb_irep_decref) は新しい mruby でも要る。当て直す。
   - 乱数: mbedtls・net-websocket が picoruby-random を引くようになった。picoruby-rng はアプリが使うので残す。
     `Kernel#rand` の引数なしの意味が gem の順で変わらないか確かめ、変わるなら今の意味 (picoruby-rng) を保つ形にして
     report に書く (どちらに揃えるかはユーザが決める、Y4)。
   - build.rb の写し: 上流の新しい build の仕組み (gem.rb の require_features・aot、`picorb_release_date()`) に合わせる。
   - メソッドキャッシュ: 上流のマイコン向けの既定 (BASELINE + キャッシュ 64) は**採らない**。Family の今の設定を保つ。
5. picoruby-ti が Prism 1 の API (pm_parser_free・pm_node_destroy) を呼んでいる所は、sim のビルドを通すのに要るなら
   Prism 2 に合わせる (本来は Y3 だが、ビルドが止まるなら Y2a でしてよい)。
6. sim (Linux) を Retro と Modern の両方でビルドし、上がることを確かめる。標準の構成の確認として、エディタを 1 回
   起動して 1 打鍵するところまでを含める (fmruby-core/CLAUDE.md の「テスト」)。
7. `rake regress` を流し、落ちたものだけ見る。描画の記録の基準が変わる場合は、変化を report に書いて、
   基準の更新は別のコミットにする (親が検収する)。

## 触ってよい範囲

- fmruby-core の feature/picoruby-sync ブランチ: lib/upstream、rakelib、components/picoruby-esp32 (submodule の pin と
  CMakeLists.txt)、lib/gems (新しい mruby の API に合わせる所だけ)、main と components (同じく、API に合わせる所だけ)、
  doc/picoruby_sync。
- fmruby-graphics-audio は触らない (要ると分かったら止まる)。
- 上流の写し (wt/picoruby_sync) は読むだけ。

## 確認

- `rake build:linux` (Retro と Modern)、sim が上がる (sim_up)、エディタの 1 打鍵。
- `rake regress` が通る。
- 重い道具 (regress:size・regress:run・regress:screens・ESP32 のビルド) は**流さない** (Y2c と Y4)。

## 書くもの

- `doc/picoruby_sync/report/y2a.md`: 上書き 1 つごとに、外した・作り直した・そのまま、と、y1 の見立てと違った点。
  撤回した仮説、踏んだ罠、残件 (Y2b・Y2c・Y3 へ回すもの)。
- コミットは feature/picoruby-sync に、まとまりごとに。規約は fmruby-core/CLAUDE.md の「コミット規約」。
  push はしない。

## 止まる条件

- 利用者から見た動きが変わる直し方を選ぶ必要が出たとき (例: アプリから見えるメソッドの意味が変わる、
  既定の設定が変わる、使えていたものが使えなくなる)。
- fmruby-graphics-audio を変える必要が出たとき。
- y1 の見立てと大きく違う事実 (例: 作り直しが「大」に化ける) が出て、Y2a の範囲で収まらないとき。
- sudo・実機・ユーザの操作が要るとき。
止まったら report に状況を書いて返す。

## 作業の場所の注意

- 本体の checkout で直列に行う。sim (3 つのコンテナ) は 1 組しかないので、ほかの検証と並べない。
- 終わったら、ブランチの build-linux/ は残してよい (develop に戻すときに作り直す)。ESP32 の build/ は触らない。
