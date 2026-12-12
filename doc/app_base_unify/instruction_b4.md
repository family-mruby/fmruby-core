# B4 の指示: FmrbApp の「共通の流れ」を 1 つの module にして両方で使う (目安 90 分)

> 対象: サブ (Opus) | 作業場所: fmruby-core (y8/patchify) | 2026-12-12

plan.md の方針 3 と「B0 の結果と決定」(ユーザ決定: 共通の流れ、約 400 行まで。TOML の純 Ruby 版は作らない。イベントの取り込み・
checkpoint・枠の描き方は実行系ごとに残す)。対象の見立ては report/b0.md の「B4 を止めている物」と方針 3 の節。

1. FmrbApp のうち、両方で同じ (または書き方だけ違う) ライフサイクル・Window の補助・present_window 系などを、gem の共有ファイル
   (例: fmrb-app-common.rb、module) にまとめ、mruby の FmrbApp と Spinel の FmrbApp の両方が include する (Spinel は
   gen_app_combined で取り込む)。両方の基底から同じ物を消す。
2. **Spinel の ivar の並びの不具合** (doc/spinel_aot/reports/editor_ivar_layout_bug.md) に当たらない書き方にする: 共通の module に
   ivar を新しく持たせない。要る ivar は今どおり各基底の initialize で作る。
3. B1 の検査 (rake app_base:check) が通ること。許す一覧を増やさない。

## 決まり

- 動きと公開の API は変えない。既存のアプリ (flash/app・ストアのアプリ) は書き直さずに動くこと。
- 確認はこれだけ: `rake regress`・`rake regress:spinel`。生成された Spinel の C の行数 (デスクトップ・エディタ・カーネル)、
  sp_ の構造体と ivar の並び (特に FmrbApp とその子のクラス)、既定値に落ちる数が前と同じことを report に書く。
  sim・実機・ESP32 のビルドは使わない (親がまとまりの終わりに流す)。
- 止まる条件: 共通にすると mruby か Spinel の動き・型・ivar の並びが変わるとき。生成物が増えるとき (理由を書いて返す)。
- push しない。コミットは英文、件名 `<種類>(<場所>): <要約>`、末尾に
  Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com> と Claude-Session: https://claude.ai/code/session_01Ay4JVQtvCrK2E7qBG9KRWK。
  report は report/b4.md (常体、短く)。plan.md の状態行を B4 済に。
