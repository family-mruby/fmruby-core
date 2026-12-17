# E2 の指示書: 文書が大きくなると引数の案内が出なくなる

> 計画: plan.md。前の段: report/e1.md

## 背景

E1 の後、エディタで文書が大きくなると、打つたびに `editor_ti: call context ran out of scratch memory` が出て、引数の案内が
出なくなる (sim Modern で 3.2KB を超えたあたり、ネイティブ版で 7.8KB あたり)。落ちはしない。**直す** (2026-12-17 ユーザ)。

型支援の一時の領域は lib/gems/picoruby-fmrb-editor-core/ports/esp32/editor_ti_bridge.c の et_begin で、文書の大きさ ×
ET_SCRATCH_PER_BYTE (64 ビットで 32、32 ビットで 16) + 64KB (下限 96KB) を、文書のプールの空きの 3/4 までで取る。

## やること

1. **測る**: sim Modern・Retro・ネイティブ版で、文書の大きさごとに、引数の案内・補完・ホバー・診断のそれぞれが一時の領域を
   何バイト使い、どこで足りなくなるかを記録する (一時の計装はコミットしない)。文書のプールの大きさと空きも。足りなく
   なるのが「取れる領域が小さい (プールの空き・下限・断片化)」のか、「使う量が文書の大きさに比例しない (型推論が文書全体を
   何度もたどる・何かが溜まる)」のかを分ける
2. **端末で起きる大きさ**: S3・P4 (32 ビット、ET_SCRATCH_PER_BYTE 16) で、どの大きさの文書から出なくなる見込みかを、sim の
   数とコードから見積もる。実機は使わない
3. **直す**: ふつうに書くアプリの大きさ (少なくとも 32KB の文書) で、引数の案内・補完・ホバーが出続けるようにする。候補:
   - 引数の案内のような「カーソルの近くだけ分かればよい」要求は、文書全体でなく、カーソルを含むメソッド (や近くの範囲) だけを
     解析する
   - 使う量が文書の大きさに比例していない所を直す
   - 一時の領域の取り方 (比率・下限・取り直し) を直す
   **内蔵 RAM は増やさない**。PSRAM・文書のプールの使い方を変えるなら、その大きさと、ほかのアプリへの影響を報告に書く。
   エディタの動き (案内の中身・出る時期・打鍵の遅さ) が変わる直しは止まって返す。打鍵の遅さは `edit_lat` で前後を比べる
4. **確かめ**: 8KB・32KB・64KB の文書 (実在のアプリのソースを使う) で、sim Modern・Retro・ネイティブ版で案内が出ること。
   `rake regress`、`rake regress:screens` を 1 回、`rake regress:size` (内蔵 RAM)

## 触ってよい範囲

- fmruby-core (develop の本体の checkout、`git status` でユーザの変更を避ける、`rake clean_all` しない)。lib/ を直したら
  `rake clean` してからビルド (CLAUDE.md)。picoruby-ti (lib/gems の型推論) も直してよい。submodule は直接触らない
- 実機は使わない (P4-Nano は電源を落としてある)。push しない

## 止まる条件

- 直すとエディタの動き (案内の中身・時期・遅さ) が変わるとき
- 内蔵 RAM が増える直ししか無いとき
- 原因が上流 (prism) にあり、lib/upstream で直せないとき
- 3 時間を超えるとき (途中までを返す)

## 決まり

- 報告は日本語の常体で doc/editor_overflow/report/e2.md。plan.md には触らない
- コミット: `fix(editor_ti): ...` など。トレーラは `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>` と
  `Claude-Session: https://claude.ai/code/session_01Ay4JVQtvCrK2E7qBG9KRWK`
- コードのコメントは英語。文書・コミットに実在の値 (IP・busid・ホスト名) を書かない
- 起こしたプロセスは自分の PID だけで止める (`pgrep -x 名前 -a`。`pgrep -f`・`ps | grep` は使わない)
