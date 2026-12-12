# B6 の指示: FmrbSystem の「C に渡すだけ」を Spinel 専用の表から生成する (目安 45 分)

> 対象: サブ (Opus) | 作業場所: fmruby-core (y8/patchify) | 2026-12-12 (ユーザ「今やる」)

report/b5.md の FmrbSystem の見立ての続き。Spinel の基底 (main/ruby/spinel/fmrb_app_base_spinel.rb) の FmrbSystem
(約 130 行) のうち、次の形を B5 で作った Spinel 専用の表 (tools/boundary/spx_records.rb。足す表は同じファイルか隣に、
今の書き方に合わせる) から tools/boundary/gen.rb で生成する。

1. C に渡すだけ: 引数を整数のまま、または true/false を 1/0 にして FmrbSpxApp.fmrb_spx_app_* を呼び、結果をそのまま返すか
   nil を返すもの。
2. Spinel のデスクトップでは常に決まった答えを返すもの (linux_apps → ""、linux_launch → -1 ほか)。
3. 中身を持つものは手書きのまま。

## 決まり

- 動きと公開の API は変えない (返り値の型・nil・引数の変換)。C の側 (fmrb_spx_app.c) は変えない。mruby の側は触らない。
- 確認はこれだけ: `rake regress`・`rake regress:spinel`・`rake app_base:check` (rake test の system:check も通ること)。
  生成された Spinel の C の行数 (デスクトップ・エディタ・カーネル)、sp_ の構造体・既定値に落ちる数が前と同じか、
  違うなら何がなぜかを report に書く。sim・実機・ESP32 のビルドは使わない。
- 止まる条件: 生成で Spinel の型・動きが変わるとき。生成された C が目立って増えるとき (理由を書いて返す)。
- push しない。コミットは英文、件名 `<種類>(<場所>): <要約>`、末尾に
  Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com> と Claude-Session: https://claude.ai/code/session_01Ay4JVQtvCrK2E7qBG9KRWK。
  report は report/b6.md (常体、短く)。plan.md に B6 を 1 行足し、状態行を B6 済に。
