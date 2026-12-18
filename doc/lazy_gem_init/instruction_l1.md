# L1 の指示書: #8066 を取り込み、gem ごとの起動時の費用を測る

> 計画: plan.md

## やること

1. **取り込み**: 上流 mruby の PR #8066 (https://github.com/mruby/mruby/pull/8066、マージ済み) の変更を、fmruby-core が使う
   mruby に lib/upstream/patch の仕組みで当てる (どの mruby の写しが使われるか、ほかの patch との重なりを先に読む。
   submodule を直接触らない)。lazy の gem が 1 つも無いビルドで、今と同じ動きであること (`rake regress`)
2. **gem ごとの費用**: mruby の VM のアプリが起動時に初期化する gem を全部並べ、gem ごとに、その初期化が VM に足す量
   (完全な GC の後) を測る。測り方の候補: 1 つずつ lazy にしたビルドと比べる、または初期化の前後で VM の量を記録する一時の
   計装 (コミットしない)。C の分 (クラス・メソッドの表・定数) と mrblib の分を分けられれば分ける
3. **最小のアプリ**: Hello 相当のアプリ (起動して Window に 1 行出すだけ) の起動時の VM の量と、その内訳 (gem の合計・
   VM 本体・アプリ自身)
4. **候補**: 2 の表から、量が大きく、使うアプリが限られる gem を挙げる。gem ごとに、使うアプリを flash/app と
   family-mruby-apps の作業木で数える (名前つき)。名前 (定数) で使い始める gem か、メソッドで使い始める gem かも分ける
5. 数字は doc/lazy_gem_init/numbers.md に表で残す (測った構成・コミット・測り方を表の上に書く。ブログに使う)

## 触ってよい範囲

- fmruby-core develop の本体の checkout (`git status` でユーザの変更を避ける、`rake clean_all` しない、lib/ を直したら `rake clean`)
- family-mruby-apps の作業木は読むだけ。実機は使わない。push しない
- L1 では gem を lazy にしない (取り込みと測りだけ)

## 止まる条件

- 取り込みに、上流の別の変更 (この PR より前のもの) がまとめて要るとき
- lazy の gem が無いのに動きか VM の量が変わるとき
- 3 時間を超えるとき

## 決まり

- 報告は日本語の常体で doc/lazy_gem_init/report/l1.md。plan.md には触らない
- コミット: `feat(mruby): ...`・`docs(lazy_gem_init): ...` など英語。トレーラは
  `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>` と
  `Claude-Session: https://claude.ai/code/session_01Ay4JVQtvCrK2E7qBG9KRWK`
- 文書・コミットに PC 固有の情報を書かない。起こしたプロセスは自分の PID だけで止める (`pgrep -x 名前 -a`)
- 親は試験を流し直さないので、流したものと結果を正確に書く
