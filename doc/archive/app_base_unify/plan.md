# mruby と Spinel のアプリの基底の二重を減らす

> 状態: 完了 | 更新: 2026-12-12 | B0〜B7 済 (report/b0.md〜b7.md)。Spinel の基底のコード 2,484 → 約 1,240 行。共有 (gem の mrblib)・生成 (sig と tools/boundary/spx_records.rb の表)・検査 (rake app_base:check) で、mruby と Spinel の 2 通りの書きを減らした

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

困ること: 土台に足すたびに両方を直す。B0 で、Spinel の側への足し忘れが 6 件見つかった (present_window は gem と sig にだけ入っていた)。片方への足し忘れを道具が止めない。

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
- B1 (済): 4 の検査 (rake app_base:check、rake test に入れた) と足し忘れ 6 件の直し、sig の古い 2 件の削除。report/b1.md。
- B2 (済): 1 の共有。FmrbHitMask・FmrbVideo・FmrbColors の 12 本・FmrbGfx の 15 本を gem の共有のファイルへ、Spinel の基底 -573 行。report/b2.md。
- B3 (済): 2 の生成。Spinel の基底の C へ渡すだけの 100 本を tools/boundary/gen.rb が sig から書く (fmrb_gen/fmrb_boundary_wrap.rb)、Spinel の基底 -420 行。FmrbSystem は残り。report/b3.md。
- B4 (済): 3 の共通の流れ。FmrbApp の 51 本を gem の fmrb-app-common.rb へ (クラスを開き直す形)、mruby の基底 -493 行・Spinel の基底 -404 行。生成された C は同じ。report/b4.md。
- **B5 (2026-12-12 ユーザ了承)**: C とやり取りするバイト列のレコード (Spinel の基底に 21 本: usb_devices・wifi_info ほか。C が詰め、
  Ruby が決まった位置で読んでハッシュに組む) の形を sig に 1 か所だけ書き、C の詰める側と Spinel (要るなら mruby) の読む側を
  生成する。位置の手書きの二重が無くなり、ずれを止められる。Spinel の基底で 200 行前後減る見込み。実行時の汎用の読み取りは
  Spinel の型が絞れなくなるので使わない (生成した物は今の手書きと同じ形)。B3 の境界の生成の続き。
  **済**: 16 本を生成へ (境界 9 本は sig の record から、shim 7 本は tools/boundary/spx_records.rb から C の構造体と一緒に)。
  Spinel の基底 2,037 → 1,842 行。生成された C はデスクトップ -8 行 (#line を除く)、構造体・既定値は同じ。report/b5.md。
- B6 (済): FmrbSystem の「C に渡すだけ」と「決まった答え」の 31 本を tools/boundary/spx_records.rb の表 (SPX_PASS) から生成、Spinel の基底 1,842 → 1,682 行 (コードは -104 行)。生成された C は同じ。手書きは power_actions・power だけ。report/b6.md。
- B7 (済): カーネルの WIN・APP_INFO・LAST_ERROR を spx_records.rb の表 (SPX_KERNEL_RECORDS) から生成 (C の構造体と fmrb_gen/fmrb_kernel_records.rb)、カーネルの基底 335 → 280 行、生成されたカーネルの C は #line を除いて -12 行、構造体・既定値は同じ。report/b7.md。

## 受け入れ条件

- `rake regress`・`regress:spinel`・`regress:screens`・`regress:run`・`regress:size` が基準と同じ (段ごとに効く道具だけ、全部は終わりに 1 回)。
- 二重に書いている行数が B0 の表より減り、残る差が sig の検査で守られている。

## B0 の結果と決定 (2026-12-12)

- 減らせる見込み (Spinel の基底 3,397 行に対し): 方針 1 約 350 行、方針 2 約 390 行 (FmrbSystem を境界に載せればさらに約 110 行)、
  方針 3 約 400 行。合計 1,100〜1,300 行。表と違いの一覧は report/b0.md。
- (ユーザ決定) 足し忘れ 6 件は B1 で検査と一緒に直す。sig の draw_scrollbar・scrollbar_hit (f2d3be4b で実装から外した) は sig から消す。
- (ユーザ決定) B4 は「共通の流れ」(約 400 行) まで。TOML の純 Ruby 版は作らない。イベントの取り込み・checkpoint・枠の描き方は実行系ごとに残す。

## 未確定事項

- (B3 で決定) 生成した包みの置き場: 今の境界の生成物と同じく、ビルドのたびに boundary:gen が作り commit しない
  (main/ruby/spinel/fmrb_gen/)。mruby は既に C で生成されている。
- FmrbSystem を境界に載せるか (C の本体 32 本と、SDK に出すか %a{fmrb.ruby} にするかの判断が要る。report/b3.md 5 章)。

## 関連

- doc/app_framework_split/plan.md (C の側の分割。S2 で実行系ごとに task を分ける)
- doc/codebase_tidy/plan.md (アプリの書き方の整理、完了)、doc/app_writing_feel/plan.md (書き味の改善)
- sig/README.md、tools/boundary/、tools/spinel/gen_app_combined.rb、tools/spinel/gen_const_rb.rb
