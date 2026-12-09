# Y5b の指示: 決まった gem を入れる

> 状態: 完了 | 更新: 2026-12-09 | report/y5b.md。 plan.md「決まったこと (2026-12-09)」の gem を全端末に入れ、Fiber の決まりを改め、Retro の小さい区画を +32 KB にする

計画は plan.md、測定は report/y5.md (候補ごとの重さ、Retro の実機の値、Fiber の結果、core-ext との重なり、推奨の組み合わせの作り方)。

## やること

1. **gem を入れる** (全端末: ESP32 の全機種・sim・ネイティブ版・ブラウザ版): mruby-eval (picoruby-eval と替える)・
   mruby-enum-ext・mruby-hash-ext・mruby-object-ext・mruby-numeric-ext・mruby-compar-ext・mruby-data・mruby-struct・
   mruby-catch・mruby-fiber・mruby-enumerator・mruby-enum-lazy。y5.md で測った組み合わせ (rec) と同じ形にする。
   - picoruby-eval を外したら、lib/upstream の picoruby-eval の写しと setup.rake の行も外す (y5 で mruby-eval でも
     flash/app/test/eval_free.app.rb が通ることを確かめ済み。もう一度流す)。
   - doc/eval_irep_leak/plan.md に、eval が mruby-eval に替わったことを 1 行足す。
2. **picoruby-fmrb-core-ext の重なりを外す**: enum-ext・hash-ext・object-ext と同じメソッド 7 つ (Array#count・Hash#key・
   Hash#merge!・Hash#to_h・nil の to_i・to_f・to_h)。動きが同じことを確かめる (引数・戻り値・例外。違うなら止まる)。
3. **Fiber の決まりを改める**: doc/reference/mruby_task_fiber.md を「入れてよい」に書き換え、y4a・y5 の結果 (3 つの再現が
   新しい mruby で sim・Retro の実機とも通った) と、今も禁止のこと (1 つの context を Task と Fiber で共有させること) を書く。
   lib/upstream/family_mruby.gembox のコメント (Fiber を入れない理由) も直す。
4. **Retro の小さい区画を +32 KB** (512,000 → 544,768 B 前後。y5.md の値に合わせる)。先に PSRAM の割り振り
   (同時に開けるアプリの数・大きい区画・ほかの PSRAM の使い道) に響かないかを確かめ、響くなら止まって表にして返す。
   区画の大きさを書いている文書 (doc/reference の VM プールの節など) も直す。
5. **sig を足す**: 入れた gem のメソッドを sig/*.rbs (エディタの型と補完の元) に足す。書き方は sig/README.md
   (1 行目の要約は 111 バイトまで、sig を直したら rake clean してからビルド)。主なものだけでよい (Enumerable の
   sort_by・sum・group_by・each_slice・tally・min_by など、Hash の dig・fetch・slice・transform_values など、
   Object の tap・then・instance_exec、Integer の even?・odd?・digits など、Comparable#clamp、Data・Struct・Fiber・
   Enumerator の主なメソッド、catch・throw)。
6. 確認:
   - `rake regress` (sig を直したら rake clean の後)
   - `rake regress:size ALL=1 FIRMWARE_ONLY=1`: 内蔵 RAM 0、flash の増えが y5 の rec と同じくらい
   - `rake regress:run` (基準は更新しない)
   - `rake regress:checkpoint WEB=0` (Fiber・Struct・Data を持つアプリが運べるか。運べないものは表にする。前は Fiber が
     無かったので、運べないものが増えるのは「新しく入ったものが運べない」で、前に運べたものが減るのではない。区別して書く)
   - `rake regress:screens` (sim・ブラウザ版・ネイティブ版)
   - y5.md の 34 項目の確かめを、入れた版の sim で 1 回 (一時的な試験のアプリ、コミットしない)

## 触ってよい範囲

- fmruby-core の feature/picoruby-sync: lib/upstream (gembox・build config・写し)、lib/gems/picoruby-fmrb-core-ext、
  main (VM プールの大きさを決める所だけ)、sig、rakelib、doc (picoruby_sync・reference・eval_irep_leak)。
- 実機は使わない (Retro の実機の確かめは、ユーザが求めたら別に)。fmruby-graphics-audio・上流の写しは触らない。
  sdkconfig は編集禁止。

## 書くもの

- `doc/picoruby_sync/report/y5b.md`: 入れたもの、外した写しと core-ext のメソッド、区画の変更と PSRAM の確かめ、sig、
  確認の結果 (checkpoint で運べないものの表を含む)、残件 (Y6 へ: family-mruby-apps の app-guide・skill の「無いもの」の一覧)。
- コミットは feature/picoruby-sync に、まとまりごとに。規約は fmruby-core/CLAUDE.md。push はしない。
  Ruby のシンボルは「シンボル」、irep の syms は「シンボルのリスト」と書く。

## 止まる条件

- 内蔵 RAM が増えるとき。
- core-ext の重なりのメソッドで動きが違うとき (どちらに合わせるかはユーザが決める)。
- 区画を広げると PSRAM の割り振りに響くとき。
- checkpoint で前に運べたものが運べなくなるとき。
- graphics-audio・実機・sudo が要るとき。
