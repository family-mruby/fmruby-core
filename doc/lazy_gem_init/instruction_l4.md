# L4 の指示書: モジュールを開き直すと遅らせた gem が初期化されない穴を塞ぐ

> 計画: plan.md。前の段: report/l2.md

## 見つかったこと

- `rake regress:transfer:quick` (api) と `regress:transfer:install` (ask_yes) が、2 回続けて落ちた。
  ログ (tmp/regress/transfer/standard_b.log) に `[Transfer Probe] undefined method 'now_ms' for Module (NoMethodError)`、
  場所は flash/usr/share/asterism/transfer/transfer.rb:89 の `::Asterism.now_ms`
- 原因の見立て: transfer.rb (と sha256.rb) は先頭で `module Asterism` を開き直す。遅らせた gem の名前がまだ無いので、
  mruby は新しい空のモジュールを作り、const_missing を通らない。Asterism の gem が初期化されないまま、後の呼び出しが落ちる。
  アプリが `module JSON` / `class Net::HTTP` などを開き直す場合も同じ

## やること

1. 見立てを確かめる (最小の再現: 新しい VM で `module Asterism; end` の後に `Asterism.now_ms`、`module JSON; end` の後に `JSON.generate`)
2. 土台で塞ぐ: mruby がクラス・モジュールを新しく定義する所 (OP_CLASS / OP_MODULE の行き先、mrb_vm_define_class / mrb_vm_define_module、
   外側が Object でない場合も含めて読む) で、名前が外側に無いとき、その名前が遅らせた gem の表 (picoruby-fmrb-app の lazy_mrblib.c) にあれば、
   先に gem を初期化してから定義を続ける。mruby への差し込みは lib/upstream/patch (submodule を直接触らない)。
   入り口は弱い参照 (weak) など、gem の表を持たないビルドでも動く形にする。X2 の sprite・tilemap の名前 (const_missing で読む mrblib) も、
   開き直しで同じ穴があるなら一緒に塞ぐ
3. 確かめ: 1 の再現が直ること。`rake regress`、`rake regress:transfer:quick`、`rake regress:transfer:install`、`rake regress:checkpoint`
4. ついでに、次の 2 つが今回の変更 (lazy の gem・スクロールバー・版の番号) と関係があるかを調べる。関係が無ければ報告に書くだけ:
   - `rake regress:live` の `modern step_view.walked: 100 px in (308,1)-(317,10)` (差分は tmp/regress/live/diff/modern/step_view.walked.png)
   - `rake regress:wl` の `apps standard/pixman many entries` と `apps mruby/pixman many entries` (どの数が基準を超えたか)
   1 回流し直して通るか、通らなければ前のコミット (例: lazy の前 97e58a2c) と比べるなど、最小の手で

## 触ってよい範囲

- fmruby-core develop の本体の checkout (`git status` でユーザの変更を避ける、`rake clean_all` しない、lib/ を直したら `rake clean`)。
  graphics-audio の sim は版 3.6.0 で作り直してある。実機は使わない。push しない

## 止まる条件

- 土台で塞げず、アプリ (flash の transfer.rb など) の書き換えが要るとき
- 2 時間を超えるとき

## 決まり

- 報告は日本語の常体で doc/lazy_gem_init/report/l4.md。plan.md には触らない
- コミット: `fix(mruby): ...` など英語。トレーラは `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>` と
  `Claude-Session: https://claude.ai/code/session_01Ay4JVQtvCrK2E7qBG9KRWK`
- コードのコメントは英語。文書・コミットに PC 固有の情報を書かない。起こしたプロセスは自分の PID だけで止める (`pgrep -x 名前 -a`)
- 親は試験を流し直さないので、流したものと結果を正確に書く
