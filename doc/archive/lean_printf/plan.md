# スタックをほとんど使わない snprintf とログ

> 状態: 完了 | 更新: 2026-12-03 | newlib の printf の仲間は 1 回で約 1 KB のスタックを使い、余りの少ないタスク (mruby の VM が深く使ったアプリのタスク、status_led など) の上で呼ぶと溢れる (2026-11-28 の Tab5 の Wi-Fi の画面のリブート)。使う書式だけを小さな作業領域で整形する自前の `fmrb_snprintf` を作り、`FMRB_LOG*` (今は ESP_LOG の vprintf とログのバッファの vsnprintf で 2 回整形している) もそれに通す。出力の中身と形は変えない

## 1. 目的

- アプリのタスクと余りの少ないタスクの上で、整形とログが 1 KB 単位のスタックを使わないようにする。
- `FMRB_LOG*` の 1 回あたりのスタックと手間を減らす (今は同じ書式を 2 回整形している)。
- 内蔵 RAM は増やさない (静的な大きなバッファを足さない)。

## 2. 今の状態 (2026-11-30)

- 自前の C (`main/`・`components/fmrb_*`・`lib/gems`) に `snprintf` などの呼び出しが 364 か所、printf かログを使うファイルが 119 個
  (2026-11-28 の数え)。アプリから呼ばれる C (`lib/gems/picoruby-fmrb-app/ports/esp32/app.c`) にログが 45 か所。
- `FMRB_LOGx` は `ESP_LOGx` (esp_log → vprintf) と `fmrb_log_buffer_printf` (vsnprintf、`components/fmrb_log/fmrb_log_buffer.c`)
  を続けて呼ぶ。ESP32 以外 (Linux・ブラウザ版) は `fmrb_log_port.h` の写しで同じ形。
- 経緯と数字は doc/reference/TODO.md の「スタックをほとんど使わない snprintf とログ」(この計画に移した)。

## 3. 方針

1. **自前の整形**: `fmrb_vsnprintf` / `fmrb_snprintf` と、1 文字ずつ書き出し先に渡す形 (`fmrb_vcbprintf(sink, ctx, fmt, ap)`)。
   対応する書式は一覧 (段 L0) で使われているものだけ (`%s %d %i %u %x %X %c %p %%`、`l`・`ll`・`z` の長さ、桁・0 埋め・左寄せ・
   精度、要れば簡単な `%f`)。作業領域は数十バイト。既存の小さな実装を取り込むか自前で書くかは L1 で決める (取り込むなら MIT 等、
   lib/ の決まりに従う)。
2. **同じ出力**: ホストの試験で、対応する書式の組み合わせを newlib (ホストの libc) と突き合わせ、同じ文字列と同じ戻り値になることを確かめる。
3. **ログ**: `FMRB_LOG*` は 1 回だけ整形し、その文字を ESP の出力 (時刻・レベル・タグ・色の形はそのまま) とログのバッファの両方へ
   流す。レベルによる抑止 (esp_log_level_set、ログのバッファの D) は今と同じに効く。整形のための大きな局所の配列を持たない。
4. **置き換えの範囲**: L0 の一覧のうち、アプリのタスクと余りの少ないタスクの上で呼ばれる所。全部の snprintf を機械的に置き換えはしない。
5. sdkconfig (`CONFIG_LIBC_NEWLIB_NANO_FORMAT`) は触らない (編集しない決まり、全体の printf が変わる)。

## 4. 段

| 段 | 内容 | 状態 |
|---|---|---|
| L0 | **一覧** (済、report/l0.md): アプリから呼べる C (境界の関数・`FmrbSystem`・`FmrbApp` などの手書きの分) から呼ばれる先と、余りの少ないタスク (status_led・fmrb_kernel・system_desktop・Wi-Fi の画面ほか) の中で、printf の仲間とログを使う所。使われている書式の種類 | 済 |
| L1 | **`fmrb_snprintf`** (済、自前で書いた。`components/fmrb_common` の fmrb_printf、浮動小数点は持たない。試験は `rake lean_printf:test`。1 回のフレームは ESP32 で 144〜160 B、report/l1.md): 実装と、newlib と突き合わせるホストの試験 (`rake test` に入れる)。1 回あたりのスタックをホストで測る (-fstack-usage) | 済 |
| L2 | **ログ** (済、1 回の整形で ESP のコンソールとログのバッファへ 1 文字ずつ。浮動小数点を含む書式だけ C ライブラリ。経路のスタックは約 420 B、前は 1 KB 超。sim とネイティブ版で起動ログと Log Viewer を diff して同じ。ESP32 の S3・P4 のビルドは通った (2026-11-30)、report/l2.md): `FMRB_LOG*` を 1 回の整形に。ESP32・Linux・ブラウザ版の 3 つで、出力の形が変わらないこと (起動ログの diff) | 済 |
| L3 | **置き換え**: L0 の所を `fmrb_snprintf` に。Tab5 と P4-Nano で、タスクごとのスタックの残り (10 秒ごとの `fmrb_task:` の Free) を変える前と後で比べる | 済 (L2 を P4-Nano で確認: status_led +688 B・hid_host +864 B・debugd +992 B ほか、起動ログの形は同じ、report/l3a.md。L0 の所の置き換え済 (fmrb_snprintf 22 か所、ESP_LOGx をコンソールだけの FMRB_CONSOLE_LOGx に 38 か所、浮動小数点の `%g` ほかは残した、report/l3b.md)。P4-Nano で status_led がさらに +344 B、他は同じ、crash 0。regress:size は L2 の静的な変数で内蔵 RAM +24 B。status_led のスタックを Modern 4→3 KB・S3 4→3.5 KB にして差し引き減 (ユーザ決定、983f16ce・5ca4511d、S3 でダンプの最中の空き 1,156 B)。3.2.0 に入った) |

## 5. 受け入れ条件

- L1: ホストの試験で、対応する書式の全部の組み合わせが newlib と同じ文字列・同じ戻り値。`fmrb_vsnprintf` の 1 回のスタックが 200 B 以下 (-fstack-usage)。
- L2: 3 つの端末で起動ログの形が同じ (時刻・レベル・タグ・色)。ログのバッファ (Log Viewer) の中身も同じ。`rake regress` が通る。
- L3: Tab5 で、Wi-Fi の画面・status_led・アプリのタスクの最低の残りが増える (数字を報告に)。内蔵 RAM の総量は増えない (`rake regress:size`)。

## 6. 未確定事項

(L0〜L2 で埋まった。決まったこと:)
- 自前で書く (取り込まない)。浮動小数点は持たず、その書式のログだけ C ライブラリで整形する。
- ESP の出力の形は、log V1 と同じ色・レベル・時刻・タグを自前で組み、stdout の lock の中で書く。
- sim とネイティブ版の `%p` の NULL は、実機と同じ `0x0` に揃える (決定 2026-11-30 ユーザ。glibc の `(nil)` から変わる)。
- 内蔵 RAM の静的な +24 B (L2 の変数) は、status_led のスタックの削減で差し引き減として受け入れた (2026-12-02 ユーザ)。
- 完了 (2026-12-03): L0〜L3 済、3.2.0 で公開。Tab5 の Wi-Fi の画面の溢れは 0107a383 (3.1.1) で別に直してある。
