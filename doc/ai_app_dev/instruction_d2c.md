# D2c 指示: ネイティブ版の 640x360 を実機にそろえ、sig にあって実装に無いメソッドを足す (3.3.0 に入れる)

経緯は report/d2b.md (残っていること)。2026-12-07 ユーザ決定:

1. **ネイティブ版を 640x360 で起動したときは、実機 (P4-Nano) にそろえる**: 宣言 (`fullscreen_hires`・
   `fullscreen_any_size`) の無い全画面アプリの間だけ 426x240 に切り替え、閉じたら 640x360 に戻す。
   実機の決まりは doc/reference/fullscreen_hires.md と、P4 の実装 (切り替えの経路) を読んで、ネイティブ版
   (SDL の機械) の同じ所に通す。ブラウザ版の 640x360 のページの動きは変えない (範囲外。違いを report に書く)。
2. **sig にあって実装に無いメソッドを実装する**: `Array#count`、`Hash#key`・`merge!`・`to_h`、`Integer#[]`、
   `NilClass#to_i`・`to_f`・`to_h`、`Class#name`、`Kernel#proc`、`Object#relinquish`、`GC.reset_stat`。
   形が実装と違う物 (`Hash.new` の既定の値とブロック、`FmrbGfx#text_width` の family・size) は sig を実装に合わせる。
   内部用の `String#__ljust_rjust_argcheck` は sig から外すか残すかを読んで決め、理由を report に。
   picoruby の submodule は直接直さない (lib/gems か lib/upstream に置いて Rakefile で差し込む。fmruby-core の
   CLAUDE.md)。Spinel のアプリ・カーネルで同じ名前が使えるか (Spinel 側にも要るか) も見て、要るなら足す。
3. **`15.round(-1)` が 5 を返す** (20 が正しい。負の桁の丸め) を直す。上流 (picoruby / mruby) の実装を見て、
   上流の不具合なら lib/upstream で差し込み、上流へ出す候補として report に書く。

## 確かめること

- 直しのたびに `rake regress`。足したメソッドは host の試験 (test/ の該当の組) に足し、ネイティブ版の
  アプリの VM で実際に呼んで値を確かめる (D2b と同じ手)。
- 1 はネイティブ版を 640x360 で起動し、宣言の無い全画面のゲームを開いて 426x240 になり、閉じて 640x360 に
  戻ることを画面で確かめる。`fullscreen_hires` のアプリ (エディタの全画面) は 640x360 のまま。
- まとまりの終わりに `rake regress:screens` と `rake regress:run` (VM プールが増えていないか。増えたら量を report)。
- ESP32 のビルドはしない (lib/ を変えたら `rake clean` は要る。linux・native の分だけ作り直す)。

## 範囲

- 触ってよい: fmruby-core (develop から `feature/native-fs-sig` を切ってコミット)。push・マージしない。
- 触らない: fmruby-graphics-audio、`tmp/family-mruby-apps`、worktree `wt/ai-app-dev`、実機。
  関係のない未追跡物はコミットしない。

## 止まる条件

- graphics-audio の変更が要るとき。
- 利用者から見た動きを決める必要が出たとき (上の決定の外。例: 切り替えの時の画面のちらつきを避けるために
  何かを変える必要がある)。
- 内蔵 RAM が増えるとき (量を report に書いて返す)。
- 見立てと違う事実。

## report (fmruby-core/doc/ai_app_dev/report/d2c.md)

直した物、640x360 の切り替えの経路、足したメソッドと試験、round の原因、VM プールと RAM の差、残件。
sim やネイティブ版を使ったら止める。
