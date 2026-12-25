# gem の初期化を使うときまで遅らせる (mruby #8066 の取り込み)

> 状態: 完了 | 更新: 2026-12-25 | #8066 を取り込み、16 gem を初めて名前を使ったときに初期化する。最小のアプリの起動時の VM は 450,720 → 218,384 B (−51.5%)、sim でも各アプリ −0.17〜0.24MB。端数は揺れの範囲。移せるアプリは全部を先に初期化する (今はこのまま、ユーザ決定)

## 目的

- Family mruby はアプリごとに mruby の VM を持ち、`mrb_open()` が全部の gem を初期化する (C のメソッドの表・クラス・定数・mrblib)。
  使わない gem の分も、どのアプリの VM にも毎回乗る
- #8066 で、gem を `lazy_init` にすると起動時に初期化せず、`mrb_gem_init_by_name()` で後から初期化できる
- X2 (doc/followups_2026_12) で sprite・tilemap の mrblib だけを const_missing で遅らせた。これを gem の単位に広げ、
  C の側の分も減らす

## 方針

- 上流の変更は lib/upstream/patch で当てる (submodule を直接触らない。上流には選んで追従する方針)
- 既存のアプリは書き換えない。初期化のきっかけは、アプリが名前 (定数) を初めて使ったとき (X2 と同じ const_missing)。
  メソッドの呼び出しで初めて分かるもの (FmrbApp のメソッドなど) は遅らせない
- `require` をきっかけにしない (PicoRuby の picoruby-require は、印の付いた gem を `require` で初期化する)。理由は 2 つ:
  今のアプリは組み込みの gem を `require` 無しで使っていて、書き換えが要ること。`require` はスタックを消費するので、
  Family mruby ではなるべく使わない方針であること (2026-12-25 ユーザ、後から追記)
- 先に測り、効く gem だけを遅らせる (L1 で gem ごとの起動時の費用を測ってから、L2 で選ぶ)
- 数字は report と numbers.md に、同じ測り方で残す (ブログに使う)。測り方: ネイティブ版、同じコミットのビルド同士、
  完全な GC の後の VM の量。端数 (あとから割り当てる分) は「起動時に読む変種」と比べて分ける (X2 と同じ)
- 内蔵 RAM を増やさない。Spinel のカーネル・アプリは対象外 (mruby の VM のアプリだけ)

## スコープ

| 段 | 内容 |
|---|---|
| L1 | #8066 を patch で取り込む (lazy の gem が無ければ今と同じ動き)。gem ごとに、起動時の初期化が VM に足す量を測って表にする。最小のアプリ (Hello 相当) の起動時の量の内訳。遅らせる候補と、その gem を使うアプリを数える |
| L2 | 候補を lazy にし、const_missing で初期化する仕組みを作る (X2 の irep の読み込みは gem の lazy に置き換える)。checkpoint で、初期化済みの記録 (`__mrbgems_lazy__`) が運ばれ、移った先でも使えること。最小のアプリ・使うアプリ・使わないアプリの前後、端数、初めて使うときの時間を測る |
| L3 | 数字のまとめ (numbers.md)。重い回帰 (`regress:run`・`:size`・`:screens`) を 1 回、基準の更新 |

## 受け入れ条件

- lazy の gem が無いビルドは、動きも VM の量も今と同じ
- 最小のアプリの起動時の VM の量が減る (量は L1 の測りで見込みを出し、L2 で確かめる)
- 既存のアプリ (flash/app・family-mruby-apps) が書き換え無しで前と同じに動く。checkpoint の試験が通る
- 内蔵 RAM +0

## L1 で決まったこと (2026-12-18、report/l1.md・numbers.md)

- 取り込みは picoruby の中の mruby に lib/upstream/patch/mruby/mruby-lazy-gem-init.patch で当てる (コードの 4 ファイルだけ)
- 遅らせるのは候補の 16 gem 全部 (ユーザ決定): Asterism 3・MIDI 3・ネット 5・PicoRabbit・JSON・fft・raycast・spinel-hello。
  JSON は `to_json` もきっかけにする小さな入り口を置く

## L2・L3 で決まったこと (2026-12-18、report/l2.md・numbers.md)

- 16 gem を lazy に (gembox 1 か所)。きっかけは const_missing と const_defined? の表、JSON は Kernel#to_json の入り口 (cb919759)
- 遅らせた初期化の後もメソッドの表を詰める (詰めないと端数が最大 +12KB)。詰めた後の端数は −600〜+300 B
- 移せるアプリ (checkpoint) は基準を取る前に 16 gem を全部初期化する。遅らせたまま運ぶのは mruby-checkpoint の手が要り、今はしない (ユーザ)
- C のメソッドの中から mrb_gem_init_by_name を呼ぶと枠が上書きされる件は、上流への issue を下書き (出すかはユーザの確認の後)
- L3: regress:run は Transfer が +0.9KB で落ち、ほかは大きく減った。基準を更新 (a8c3a52f)。regress:size +0、regress:screens 38/38

## 未確定事項

