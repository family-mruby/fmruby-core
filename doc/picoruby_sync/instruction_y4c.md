# Y4c の指示: コンパイルの後に構文木の領域を返す、regress:size にファームだけ測る口

> 状態: 完了 | 更新: 2026-12-08 | report/y4c.md。 Prism 2 の構文木の arena がアプリの終わりまで VM プールに残る件 (report/y4a.md) を直し、VM プールの増えを develop 並みに戻す

計画は plan.md、測定は report/y4a.md (VM プールの表、約 94 KB の内訳、ユーザに決めてもらうことの 1 と 7)。

## やること

1. **構文木の arena をコンパイルの後に返す**。picoruby の mruby-compiler は構文木の arena を文脈 (mrc_ccontext) を
   捨てるまで返さず、`main/app/fmrb_app.c` はその文脈をアプリの終わりまで持つ (y4a.md)。残る量はソースの 4〜10 倍
   (Kamon 約 69 KB、FlappyDemo 約 105 KB)。develop (Prism 1) はコンパイルの後に返していた。
   - 先に確かめること: コンパイルの結果 (irep) や、fmrb_app が文脈を持ち続ける理由 (y4a.md・fmrb_app.c の注釈:
     mrb_close の後に文脈を捨てる順) が、arena のバイトを指していないか。定数の表 (文字列・シンボル) が arena を
     指していると y4a.md にある。指しているものは irep の側に写すか、arena だけを先に返せる形にする。
   - 直し方は上流の作りに沿う (上流の mruby 自身のコンパイラでは起きない、と y4a.md にある)。上書きは lib/upstream の
     patch で、setup.rake に理由と「上流が直したら外す」を書く。picoruby の上流に出せる形なら、その旨を report に書く。
   - 利用者から見た動きは変わらないこと。
2. **regress:size に「storage の像を作らずにファームだけ測る」口を足す** (y4a.md の 7)。この PC の git 外のファイルで
   storage の像が溢れる機種 (STICKS3・ATOMS3R) でも、道具で測れるようにする。usage.md に書く。
3. 確認:
   - `rake regress`
   - `rake regress:run` (Retro・Modern) で、アプリごとの VM プールが y4a.md の branch の表より減り、develop にどれだけ
     近づいたかを表にする。基準は更新しない (ユーザに見せてから)。
   - `rake regress:checkpoint WEB=0` (文脈や irep の持ち方を変えると checkpoint に響きうる)。
   - `regress:size` (2 の口で全機種): 内蔵 RAM が増えていないこと。

## 触ってよい範囲

- fmruby-core の feature/picoruby-sync: lib/upstream、rakelib、main/app/fmrb_app.c (文脈の持ち方)、tools/regress、
  doc/picoruby_sync、doc/regression/usage.md。
- fmruby-graphics-audio・上流の写し・実機は触らない。sdkconfig は編集禁止。

## 書くもの

- `doc/picoruby_sync/report/y4c.md`: arena を指していたものと直し方、VM プールの表 (develop・直す前・直した後)、
  regress:size の口、確認の結果、残件。
- コミットは feature/picoruby-sync に。規約は fmruby-core/CLAUDE.md。push はしない。

## 止まる条件

- arena を返すと irep が壊れる所があり、直すのに利用者から見た動きを変える必要が出たとき。
- 内蔵 RAM が増えるとき、checkpoint が通らなくなり手当ての選び方が要るとき。
- sdkconfig・graphics-audio・実機・sudo が要るとき。
