# mruby と Spinel のアプリの基底の二重を減らす

> 状態: 計画済 | 更新: 2026-12-12 | FmrbApp・FmrbGfx・FmrbColors ほかを mruby と Spinel で 2 通り書いている分を、共有・生成・検査で減らす。B0 (調べ) から

## 目的

アプリの土台の Ruby は、mruby の gem (lib/gems/picoruby-fmrb-app/mrblib/) と Spinel の基底
(main/ruby/spinel/fmrb_app_base_spinel.rb、3,400 行の 1 ファイル) の 2 通りある。定数 (gen_const_rb) と C との境界 (FFI) は
sig から生成し、FmrbUI・FmrbText・FmrbI18n・FmrbSprite・FmrbAssoc などは Spinel のアプリが gem の Ruby をそのまま取り込む
(tools/spinel/gen_app_combined.rb) ところまでは揃った。残る二重 (2026-12-12 の行数):

| クラス | mruby (gem) | Spinel (基底) |
|---|---|---|
| FmrbApp | 1,510 | 1,696 |
| FmrbGfx | 522 | 660 |
| FmrbColors | 285 | 約 300 |
| GfxBlock・FmrbHitMask・FmrbFile ほか | 約 450 | 同程度 |

困ること: 土台に足すたびに両方を直す (present_window・KEY_KP_ENTER は両方に足した)。片方への足し忘れを道具が止めない。

## 方針 (4 つ。費用の小さい順)

1. **純粋な Ruby のクラスを共有の側へ寄せる** (FmrbColors・FmrbHitMask・GfxBlock など): 計算が主で C を呼ぶ所が少ない
   クラスを、Spinel が通る書き方にそろえて gem の 1 本にし、Spinel は gen_app_combined で取り込む (FmrbUI と同じ形)。
2. **FmrbGfx の「C へ渡すだけ」のメソッドを sig から生成する**: FFI の境界を作っている道具 (tools/boundary) で、
   引数をそのまま C に渡すだけのメソッドの包みを両方の言語向けに生成する。手で書くのは Ruby で中身を持つメソッドだけにする。
3. **FmrbApp を「共通の流れ」と「実行系ごとの薄い層」に分ける**: ライフサイクル・イベントの振り分け・present_window・
   Window の補助を共通の module にして両方で include し、イベントの取り方と C の呼び方だけを実行系ごとに残す。
   Spinel の型の制約 (doc/reference と記憶の Spinel の罠) に合わせる手間があり、一番重い。
4. **両方の基底のメソッドを sig と照らす検査**: 共通にしきれない部分のため、sig の公開メソッドを両方の基底が持つかを
   `rake regress` (host の試験) で確かめ、片方への足し忘れを止める。tools/ti の sig の読み手を使う。

- 動きと性能を変えない。内蔵 RAM・VM プール・Spinel の生成物の大きさを増やさない (regress:size・regress:run・regress:spinel)。
- 既存のアプリ (flash/app とストアのアプリ) は書き直さずに動くこと。API の名前・引数は変えない。

## 段

- **B0 (調べ、コードは変えない)**: クラスごと・メソッドごとに、両方の実装が同じか・どう違うか (C の呼び方だけ / 中身も違う /
  片方だけにある) を表にし、1〜4 のどれで減らせるかと見込みの行数を出す。4 の検査を先に入れる価値があるか (今の足し忘れの数) も。
- B1: 4 の検査 (先に入れると以降の段の取りこぼしを止められる)。
- B2: 1 の共有。B3: 2 の生成。B4: 3 の FmrbApp (B0 の結果を見て、やるか・どこまでかを決める)。

## 受け入れ条件

- `rake regress`・`regress:spinel`・`regress:screens`・`regress:run`・`regress:size` が基準と同じ (段ごとに効く道具だけ、全部は終わりに 1 回)。
- 二重に書いている行数が B0 の表より減り、残る差が sig の検査で守られている。

## 未確定事項

- B4 をやるか、どこまでか (B0 の結果で決める)。
- 生成した包みの置き場 (gem の mrblib に生成物を置くか、ビルドのたびに作るか)。

## 関連

- doc/app_framework_split/plan.md (C の側の分割。S2 で実行系ごとに task を分ける)
- doc/codebase_tidy/plan.md (アプリの書き方の整理、完了)、doc/app_writing_feel/plan.md (書き味の改善)
- sig/README.md、tools/boundary/、tools/spinel/gen_app_combined.rb、tools/spinel/gen_const_rb.rb
