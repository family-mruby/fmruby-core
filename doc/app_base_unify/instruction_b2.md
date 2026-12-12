# B2 の指示: 純粋な Ruby のクラスとメソッドを共有の側へ寄せる (目安 60 分)

> 対象: サブ (Opus) | 作業場所: fmruby-core (y8/patchify) | 2026-12-12

plan.md の方針 1 と report/b0.md の「方針 1」の対象 (約 350 行): FmrbHitMask・FmrbVideo (両方で同じ)、FmrbColors の同じ
12 本、FmrbGfx の Ruby だけで書いた 14 本。

1. 対象を gem の mrblib の 1 本にし、Spinel は gen_app_combined で取り込む (FmrbUI・fmrb-picture/text と同じ形)。
   Spinel の基底から同じ物を消す。クラスの一部 (FmrbColors・FmrbGfx) だけを寄せるときは、共有の側を別ファイル
   (例: fmrb-gfx-common.rb) にして両方が読む形にする。
2. 共有にした Ruby は Spinel が通る書き方にそろえる (記憶と doc/reference の Spinel の罠: 型が絞れない呼び出し、逃げる proc、
   定数の Array・Hash はプールに置かない等)。mruby の側の動きは変えない。
3. B1 の検査 (rake app_base:check) が通ること。許す一覧を増やさない。

## 決まり

- 確認はこれだけ: `rake regress`・`rake regress:spinel`。寄せた所の Spinel の生成された C を読み、既定値に落ちていないこと、
  sp_ の構造体と ivar が増えていないこと、生成物の行数が増えていないこと (デスクトップ・エディタ・カーネル) を report に書く。
  sim・実機・ESP32 のビルドは使わない (親がまとまりの終わりに流す)。
- 止まる条件: Spinel を通すために mruby の側の動きや公開の API を変える必要が出たとき。生成物が増えるとき (理由を書いて返す)。
- push しない。コミットは英文、件名 `<種類>(<場所>): <要約>`、末尾に
  Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com> と Claude-Session: https://claude.ai/code/session_01Ay4JVQtvCrK2E7qBG9KRWK。
  report は report/b2.md (常体、短く)。plan.md の状態行を B2 済に。
