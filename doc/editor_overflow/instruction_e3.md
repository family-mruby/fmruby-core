# E3 の指示書: 型推論の 1 回の要求で、文書の解析を 3 回から 1 回にする

> 計画: plan.md。前の段: report/e2.md

## 背景

E2 で、32KB までの文書なら引数の案内が出続けるようになった。ただし型推論は 1 回の要求で文書を 3 回解析するので、
P4 では 32KB の文書で `(` `,` のたびに約 0.6 秒止まる見込み (P5 の実測 21.9KB で 417ms からの比例)。
**木を 1 つ作って 3 回たどる形にし、待ちを約 1/3 にする** (2026-12-17 ユーザ)。案内の中身は変えない。

## やること

1. 型推論 (vendor/picoruby-ti、fork kishima/picoruby-ti の fmrb-dev。固定は rakelib/ti.rake の PICORUBY_TI_PIN) で、
   ti_find_call_context・補完・ホバー・診断のそれぞれが何回解析しているか、なぜ 3 回か (何を 1 回目・2 回目で集めているか)
   を読んで報告に書く
2. 1 回の解析の木を使い回す形にする。fork のブランチ fmrb-dev にコミットし、PIN を上げる (vendor を直接いじって終わらせない。
   fork の push は親がユーザに聞く。fork の `make test` を通す)
3. 一時の領域の山が増えないこと (E2 の表と同じ道具・同じ文書で、32 ビット / 64 ビットの山を前後で比べる)。増えるなら止まって返す
4. 時間: ホストで 8KB・32KB の文書の 1 回の要求の時間を前後で比べる。sim Modern とネイティブ版の edit_lat も前後で
5. 案内の中身が変わらないこと: 型推論の試験 (`rake ti:test` など、rakelib/ti.rake の試験) と、E2 の 26 回の `(` `,` の
   案内の文字列を前後で比べる
6. `rake regress`。lib/ を直したら `rake clean` してからビルド

## 触ってよい範囲

- fmruby-core develop の本体の checkout (`git status` でユーザの変更を避ける、`rake clean_all` しない)
- vendor/picoruby-ti (fork の checkout。fmrb-dev ブランチにコミット、push しない)
- 実機は使わない。push しない

## 止まる条件

- 案内の中身 (出る文字列・出る時期) が変わるとき
- 一時の領域の山が増えるとき、内蔵 RAM が増えるとき
- 3 回の解析が別々の文書の版 (打鍵の途中) を見ている等、まとめると壊れる理由が見つかったとき
- 3 時間を超えるとき

## 決まり

- 報告は日本語の常体で doc/editor_overflow/report/e3.md。plan.md には触らない
- コミット: fmruby-core は `perf(editor_ti): ...`、fork は `perf: ...`。英語。トレーラは
  `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>` と
  `Claude-Session: https://claude.ai/code/session_01Ay4JVQtvCrK2E7qBG9KRWK`
- コードのコメントは英語 (fork は ASCII だけ)。起こしたプロセスは自分の PID だけで止める (`pgrep -x 名前 -a`)
