# 自前の C の printf の仲間を全部 fmrb_snprintf に寄せる

> 状態: 計画済 | 更新: 2026-12-12 | 自前の C に残る newlib の snprintf / vsnprintf (351 か所) を fmrb_snprintf に置き換え、使ったら止める検査を足す。浮動小数点は別の関数に分け、他の呼び出しのスタックを増やさない

## 目的

doc/archive/lean_printf (3.2.0) で、1 回 200 B 以下で整形する `fmrb_snprintf` を作り、余りの少ないタスクの上で呼ぶ所
(22 か所とログ) だけを置き換えた。newlib の printf の仲間は 1 回で約 1 KB のスタックを使う。2026-12-12 の数えで、自前の C
(main・components/fmrb_*・lib/gems) に newlib の `snprintf` / `vsnprintf` がまだ 351 か所 (52 ファイル) ある。

「余りの少ないタスクの上なら fmrb_snprintf」という決まりは、書く時点でどのタスクの上で呼ばれるかを知っている必要があり、
後から別のタスクで呼ばれると崩れる。全部を寄せて判断を要らなくし、道具で守る (2026-12-12 ユーザ)。

## 方針

- 範囲は自前の C だけ (main・components/fmrb_*・lib/gems)。上流 (picoruby・mruby・IDF・mbedtls ほか) は触らない。
  newlib の printf はそれらが使うのでリンクからは消えない (flash は減らない。目的はスタックの安全)。
- 出力の文字列と戻り値は変えない。新しく使う書式は、ホストの試験 (test/lean_printf、newlib との突き合わせ) に足してから使う。
- **検査**: 自前の C で newlib の `snprintf` / `vsnprintf` / `sprintf` を呼んだら止める検査を `rake test` に足す
  (`wire:check` と同じ形)。残す必要がある所は理由つきの許しの一覧に書く。
- **浮動小数点 (`%f`・`%g` ほか) は要注意 (ユーザ)**: `fmrb_snprintf` 本体に足すと、浮動小数点を使わない多数の呼び出しの
  作業領域 (スタック) まで増える。**本体には足さない**。次のどれかにする (F0 で 14 か所を読んで決める):
  1. 呼び出し側で書き方を変える (固定小数点にして整数で出す、`%d.%02d` など)。数が少なければこれ。
  2. 浮動小数点だけを受ける別の関数 (例: `fmrb_snprintf_float` か、1 つの値を文字列にする `fmrb_fmt_float`) を分け、
     使う所だけがそのスタックを払う。本体の 1 回のスタック (200 B 以下) は変えない。
  3. どちらも合わない所は newlib のまま残し、許しの一覧に理由を書く (余りのあるタスクの上と確かめたものだけ)。

## 段

- **F0 (調べ)**: 351 か所を、書式で分ける (fmrb_snprintf がそのまま受ける / 浮動小数点 14 か所 (2026-12-12 の数え) / その他の
  受けない書式)。浮動小数点の所はどのタスクの上で、どの精度が要るかを読み、上の 1〜3 のどれにするかの案を出す。
- **F1**: 受ける書式の所を機械的に置き換える。検査を足す (浮動小数点の所は一時的に許しの一覧に)。
- **F2**: 浮動小数点の所を F0 で決めた形にする (別の関数を作るなら、ホストの試験と -fstack-usage でスタックを測る)。

## 受け入れ条件

- 自前の C に newlib の printf の仲間の呼び出しが、許しの一覧のもの以外 0 (検査が通る)。
- ホストの試験 (test/lean_printf) が全部通る。`fmrb_vsnprintf` の 1 回のスタックが今と同じ (200 B 以下、-fstack-usage)。
- `rake regress` と `regress:size` (内蔵 RAM が増えない)。実機は 1 台で、10 秒ごとの `fmrb_task:` のスタックの残りが減っていないことを 1 回見る。

## 未確定事項

- 浮動小数点の所の扱い (1〜3。F0 の結果で決める)。
- `sprintf` (大きさを取らない形) と `printf` (標準出力) も同じ検査に入れるか。

## 関連

- doc/archive/lean_printf/plan.md と report/ (l0 の一覧の作り方、l3a・l3b の実機の数字)
- components/fmrb_common/include/fmrb_printf.h、src/fmrb_printf.c、test/lean_printf/
