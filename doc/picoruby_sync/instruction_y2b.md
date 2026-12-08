# Y2b の指示: checkpoint を新しい mruby に合わせる

> 状態: 完了 | 更新: 2026-12-08 | report/y2b.md。 mruby-checkpoint の中身を f601369b9 に合わせ、`rake regress:checkpoint` (ネイティブ版、SIM=1 も) が通るまで

計画は plan.md、棚卸しは report/y1.md と y1_a.md (3 章・mruby-checkpoint の節)、直前の段は report/y2a.md。
**まず y1_a.md の checkpoint の節と y2a.md の残件を読む**。checkpoint の設計は doc/checkpoint/ (plan.md と report)。

## 今の状態

- fmruby-core のブランチ `feature/picoruby-sync` で、picoruby `39c6c132984c`・mruby `f601369b9` に上がっている。
  sim (Retro・Modern) が上がり、`rake regress` が通る (Y2a)。
- mruby-checkpoint (`vendor/mruby-checkpoint`、リポジトリ family-mruby/mruby-checkpoint) はブランチ `mruby-f601369`
  の `92dfca0` で、**コンパイルが通るだけ**の最小の合わせ方をした状態 (push 済み)。pin は
  `lib/upstream/MRUBY_CHECKPOINT_PIN`。
- 時間の区切りの自給と checkpoint の安全点は、Y2a で vm.c の新しい確かめの場所 (飛び・メソッドの入口・C 関数の戻り)
  に置き直してある。実際に動かすのはこの段が初めて。

## やること

1. mruby-checkpoint の中身を新しい mruby に合わせる (y1_a.md に挙がっているもの):
   - callinfo: `ci->nk` が `kw:1` と `given` に変わった (書き出しと読み込み)
   - mrb_context: `svars` (新しい型 MRB_TT_SVAR) と `base_level`
   - `mrb->giv` (String・Array など iv の枠が無い型の iv の表) を書き出し・読み込みに入れる
   - GC の根: `mrb_gc_register` の根が `_gc_root_` の大域変数から `gc->root` (khash) に移った
   - REnv: `bidx` が 6 ビットになり、新しいビットが増えた
   - mrb_task: `parked`・`raise`・`raise_mode`
   - y2a.md に挙がった、コンパイルを通すために合わせた 3 か所 (mrb_packed_int_decode の引数、MRB_STR_BINARY の廃止、
     debug info の作り手の関数) が意味として正しいか
   - image の版を上げる (古い image を読まない)。checkpoint の表 (`lib/upstream/family_mruby_ckpt_table.rb`、
     `rake checkpoint:table`) を作り直す
   - Family の patch (mruby-checkpoint の patches/): y1_a.md のとおり U2 (0003) は要らなくなり、0001・0002・0004 は残る
2. mruby-checkpoint のリポジトリ自身の試験 (vendor/mruby-checkpoint の Rakefile・test/) を新しい mruby で通す。
3. `rake regress:checkpoint` はネイティブ版を使う。ネイティブ版のビルドが止まるなら、通すのに要る所だけ合わせてよい
   (hosted.cmake の dir_hal_features.h と Prism の生成ヘッダの道など。y2a.md の Y2c の残件)。ブラウザ版
   (`WEB=0` で外せる) と ESP32 は Y2c なので、この段では `WEB=0` で流してよい。ブラウザ版の場面が残ったら report に書く。
4. 時間の区切りの自給 (ネイティブ版・ブラウザ版が使う) が実際に Task を切り替えていることを、ネイティブ版の
   Task の試験 (doc/regression/usage.md の task_turns・ckpt_counter の場面) で確かめる。
5. 確認は次の順:
   - mruby-checkpoint の試験
   - `rake regress` (毎回)
   - `rake regress:checkpoint WEB=0` (ネイティブ版、標準と all-mruby)
   - 最後に `rake regress:checkpoint SIM=1 WEB=0` (sim を含める)

## 触ってよい範囲

- fmruby-core の feature/picoruby-sync: lib/upstream (MRUBY_CHECKPOINT_PIN・ckpt の表・patch)、rakelib、
  native・hosted のビルドの道 (ネイティブ版を通すのに要る所だけ)、doc/picoruby_sync、doc/checkpoint (記録の追記)。
- vendor/mruby-checkpoint: ブランチ `mruby-f601369` にコミットしてよい。**push はしない** (親がユーザに確かめる)。
  pin を進めたら MRUBY_CHECKPOINT_PIN も合わせる。
- fmruby-graphics-audio・上流の写し (wt/picoruby_sync) は触らない。ESP32 のビルド・実機は使わない。

## 書くもの

- `doc/picoruby_sync/report/y2b.md`: 合わせた所ごとの中身、y1_a の見立てと違った点、撤回した仮説、踏んだ罠、
  regress:checkpoint の結果 (場面ごと)、残件 (Y2c・Y4 へ回すもの)。
- コミットは feature/picoruby-sync と vendor/mruby-checkpoint の mruby-f601369 に、まとまりごとに。規約は
  fmruby-core/CLAUDE.md。push はしない。

## 止まる条件

- checkpoint の image の形や、運べるもの・運べないものが利用者から見て変わる直し方を選ぶ必要が出たとき
  (例: 前は運べたアプリの状態が運べなくなる)。
- 新しい mruby の変化が checkpoint の設計 (doc/checkpoint/plan.md) の前提を崩すと分かったとき。
- fmruby-graphics-audio を変える必要が出たとき、sudo・実機・ユーザの操作が要るとき。
止まったら report に状況を書いて返す。

## 作業の場所の注意

- 本体の checkout で直列に行う。sim とネイティブ版の検証はほかと並べない。終わったら sim を sim_down し、
  ネイティブ版のプロセスも止める。
