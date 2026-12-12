# B3 の指示: C へ渡すだけの包みを sig から生成する (目安 75 分)

> 対象: サブ (Opus) | 作業場所: fmruby-core (y8/patchify) | 2026-12-12

plan.md の方針 2 と report/b0.md の「方針 2」の対象 (約 390 行: FmrbApp・FmrbGfx・FmrbFile・FmrbAudio の、引数をそのまま C に
渡すだけの 5 行以下の包み)。今の境界の道具 (tools/boundary/gen.rb、sig の `%a{fmrb.boundary}`) を読んでから始める。

1. 包みを、手で書いた両方の基底から、tools/boundary の生成に移す。手で書くのは Ruby で中身を持つメソッドだけにする。
   生成物の置き場は今の境界の生成物と同じ扱いにそろえる (plan の未確定事項「生成した包みの置き場」は、今の形に合わせて決め、
   report に書く)。
2. FmrbSystem を境界に載せる (+約 110 行) のは、1 が素直に済んだときだけ。重ければ残りとして report に書く。
3. B1 の検査 (rake app_base:check) が通ること。許す一覧を増やさない。`rake wire:check` など既存の生成の検査も通ること。

## 決まり

- 動きと公開の API は変えない。mruby の側は C の関数 (mrb_define_*) が今あるなら、それを生成の包みで置き換えるか、残すかを
  一貫した規則で決める (C を増やさない)。
- 確認はこれだけ: `rake regress`・`rake regress:spinel`。生成された Spinel の C の行数 (デスクトップ・エディタ・カーネル) と、
  sp_ の構造体・既定値に落ちる数が前と同じことを report に書く。sim・実機・ESP32 のビルドは使わない。
- 止まる条件: 生成に移すと mruby か Spinel の動き・型が変わるとき。生成物が増えるとき (理由を書いて返す)。
- push しない。コミットは英文、件名 `<種類>(<場所>): <要約>`、末尾に
  Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com> と Claude-Session: https://claude.ai/code/session_01Ay4JVQtvCrK2E7qBG9KRWK。
  report は report/b3.md (常体、短く)。plan.md の状態行を B3 済に。
