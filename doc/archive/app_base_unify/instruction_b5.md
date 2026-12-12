# B5 の指示: C とやり取りするバイト列のレコードを sig から生成する (目安 90 分)

> 対象: サブ (Opus) | 作業場所: fmruby-core (y8/patchify) | 2026-12-12

plan.md の B5 の節 (2026-12-12 ユーザ了承)。Spinel の基底 (main/ruby/spinel/fmrb_app_base_spinel.rb) には、C
(main/app/fmrb_spx_app.c ほか、FFI は main/ruby/spinel/fmrb_app_ffi.rb) が詰めたバイト列を決まった位置で読んで
ハッシュ・配列に組む包みが 21 本ある (usb_devices・wifi_info ほか。SpxBytes を使う)。位置が C と Ruby の両方に手で
書いてあり、片方だけずれても何も止まらない。B3 で足した境界の生成 (tools/boundary/gen.rb・templates) の続き。

1. レコードの形 (フィールドの名前・型・長さ・並び、配列なら 1 件の大きさ) を **1 か所だけ**に書く (sig の注釈か、
   tools/boundary の定義。置き場は今の境界の書き方に合わせて決め、report に書く)。
2. そこから **C の詰める側** (書く位置の定数か、詰める関数) と **Spinel の読む側** (今の手書きと同じ形のコード:
   getbyte・SpxBytes の決まった位置の読み、while のループ) を生成し、手書きを置き換える。mruby の側は C が
   ハッシュを直接作っているなら触らない (C を増やさない)。
3. 21 本のうち、形が素直に載る物から移す。載せにくい物 (可変長の入れ子など) は手書きのまま残し、理由を report に書く。
4. FmrbSystem を境界に載せる件 (report/b3.md 5 章) はやらない。B5 の仕組みで楽になるかどうかの見立てだけ report に書く。

## 決まり

- 動きと公開の API は変えない (返すハッシュのキー・型・nil の扱い・並び)。実行時の汎用の読み取り (表をループで読む
  1 つの関数) は使わない。Spinel の型が絞れなくなるため。
- 確認はこれだけ: `rake regress`・`rake regress:spinel`・`rake app_base:check`。生成された Spinel の C の行数
  (デスクトップ・エディタ・カーネル)、sp_ の構造体・ivar の並び、既定値に落ちる数が前と同じか、違うなら何がなぜかを
  report に書く。sim・実機・ESP32 のビルドは使わない (親がまとまりの終わりに流す)。
- 止まる条件: 生成に移すと mruby か Spinel の動き・型・ivar の並びが変わるとき。生成された C が目立って増えるとき
  (理由を書いて返す)。C の詰め方 (バイトの並び) を変えないと載らないとき。
- push しない。コミットは英文、件名 `<種類>(<場所>): <要約>`、末尾に
  Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com> と Claude-Session: https://claude.ai/code/session_01Ay4JVQtvCrK2E7qBG9KRWK。
  report は report/b5.md (常体、短く)。plan.md の状態行を B5 済に。
