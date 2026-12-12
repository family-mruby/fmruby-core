# B7 の指示: カーネルの 3 つのレコードを表から生成する (目安 30 分)

> 対象: サブ (Opus) | 作業場所: fmruby-core (y8/patchify) | 2026-12-12

report/b5.md・b6.md の残り。Spinel のカーネル (main/ruby/spinel/fmrb_kernel_base_spinel.rb) と C
(main/kernel/fmrb_spx_kernel.c) は WIN (Window ごと、アプリの数だけ並ぶ)・APP_INFO・LAST_ERROR の 3 つのレコードを
バイト列でやり取りし、位置を C (FMRB_SPX_*_RECORD_SIZE と詰める処理) と Ruby (getbyte・SpxBytes) の両方に手で書いている。

1. 3 つの形を B5 の表 (tools/boundary/spx_records.rb) に書き、gen.rb で C の packed の構造体と大きさの _Static_assert、
   カーネルの読む側 (今の手書きと同じ形) を生成して置き換える。カーネルの生成物の置き場とカーネルの基底への取り込みは、
   今のカーネルの組み立て (tools/spinel の生成) に合わせて決め、report に書く。
2. バイトの並び・動きは変えない。C は構造体のフィールドに書く形にし、offsetof で前の位置と同じことを確かめる。

## 決まり

- 確認はこれだけ: `rake regress`・`rake regress:spinel`・`rake app_base:check`。生成された Spinel の C の行数
  (デスクトップ・エディタ・カーネル)、sp_ の構造体・ivar の並び、既定値に落ちる数が前と同じか、違うなら何がなぜかを
  report に書く。sim・実機・ESP32 のビルドは使わない (C の ESP32 の分岐はコンパイルされていないと report に書く)。
- 止まる条件: Spinel の型・動き・ivar の並びが変わるとき。生成された C が目立って増えるとき。バイトの並びを変えないと
  載らないとき。
- push しない。コミットは英文、件名 `<種類>(<場所>): <要約>`、末尾に
  Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com> と Claude-Session: https://claude.ai/code/session_01Ay4JVQtvCrK2E7qBG9KRWK。
  report は report/b7.md (常体、短く)。plan.md に B7 を 1 行足し、状態行を B7 済に。
