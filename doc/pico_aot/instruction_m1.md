# M1 の指示: 検査・IR・C を出すコンパイラと、突き合わせの試験

> 状態: 進行中 | 更新: 2026-12-23 | language.md の言語を、PC のコマンドで C に変える。CRuby・mruby・生成 C の結果を突き合わせる

## 作る物

`lib/gems/mruby-pico-aot/` に置く。**まだどのビルドにも入れない** (gembox に足さない)。

- `compiler/`: C (C11)。Prism で読み、language.md の検査をし、IR を作り、C を出す。M3 で端末でも動かすので、
  確保は渡された関数だけを使い、再帰の深さを決め、大きな局所変数を置かない (doc/reference/stack_saving.md)。
  IR は CPU の事情を持ち込まず、RV32IMF と Xtensa の生成部を後から足せる形にする。
- `include/paot_rt.h`: 生成した関数と呼ぶ側の約束。配列・String・インスタンス変数の置き場・中断の印・
  失敗の番号と行番号と値。mruby の値の並びはここだけに書く (`MRB_NO_BOXING` + `MRB_INT64`)。
- `tools/paotc`: PC のコマンド。`paotc in.rb -o out.c`、断った理由は `ファイル:行: 理由`。
- `test/`: 下の試験。`rake test` から動く形で足し、fmruby-core の他の部分に頼らない。

名前の接頭辞は `paot_`。`fmrb_*` のヘッダを使わない (試験で検査する)。コードのコメントは英語。

Prism は木の中の `mrbgems/mruby-compiler/lib/prism` (submodule、書き換え禁止) を、別の場所で host 用に作って使う。

## 終わりの条件

1. **題材 3 つ**が変換でき、CRuby・mruby・生成 C の結果が全部一致する: FFT Q15 (`picoruby-fmrb-fft` の Q15 版の計算)、
   Raycaster (`raycast_core.rb` の整数の計算)、ゲームの計算 1 つ (family-mruby-apps の vector_wing の、インスタンス変数を使う
   計算の 1 つを、印と型だけ足して写す)。**元の Ruby を変えた所は全部 report に書く** (言語が足りない証拠になる)。
2. **乱数で作った式とメソッド**を突き合わせる。整数の幅の境目、負の割り算・剰余・シフト、`uint32`・`int64` の混ざり、
   範囲の外、途中の例外の後の状態を含む。固定の種で 2,000 本以上、1 分以内。見つけた失敗は最小の形で試験に残す。
3. language.md の各行 (できること・断ること・例外・5 章の違い) に、少なくとも 1 つの試験がある。
4. 生成 C を `-Wall -Wextra -Werror` で作り、ASan・UBSan で警告 0。
5. FFT Q15 の host での時間を、手で書いた検査つきの C (`tools/pico_aot_poc/paot_kernels.c` の `fft_ary`) と比べる。
   2 倍を超えたら、理由を report に書く。

確認は `rake regress` と上の試験だけ。実機・sim・`regress:size` は要らない。

## 触らない物

submodule、`sdkconfig*`、既存の gem とファーム、family-mruby-apps (読むだけ)。`language.md` は直さず、
矛盾や足りない所は report に「仕様の問い」として書く。

## 止まる条件

利用者から見た動き (language.md) を変えないと進めないとき、木の外の物を足さないと作れないとき。

## 返す物

`report/m1.md`: 終わりの条件ごとの結果、数値、見立てと違った点、元の Ruby を変えた所、仕様の問い、残件。
コミットはしない (親が検収してから)。
