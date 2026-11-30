# S1〜S3 の指示: SDK の境界・つなぎ・見本・文書を 3.1 に合わせる

先に読む: `doc/sdk_refresh/plan.md`、`report/s0.md` (S0 の後に始める)、SDK の `docs/maintaining.md` (生成・版・配布の正)、
`docs/tour.md`、`README.md`、`doc/app_uart/plan.md` (UART の API の決め)、`doc/wasm_apps/plan.md`。
SDK は `/home/kishima/fmrb/family-mruby/family-mruby-sdk` (branch main、origin と同じ、タグはまだ 1 つも無い)。

## 0. 今の SDK (調べた結果)

- 置き場: `boundary/boundary.json`・`c/fmrb_boundary.h` は本体から写す物 (手で直さない)。`tools/gen_bindings.rb`
  (`tools/lib/boundary.rb` と `tools/templates/<言語>/`) が `tinygo/fmrb/raw/`・`rust/src/raw/`・`zig/src/raw.zig`・
  `c/fmrb_sdk_version.h` を作る。手書きの薄い層は `tinygo/fmrb/fmrb.go`・`rust/src/lib.rs`・`zig/src/fmrb.zig`・
  `c/fmrb.h`。見本は `<言語>/examples/{hello,tour}`、作るのは `<言語>/build.rb <名前> [-o 先]`。
- 検査: `tools/check_bindings.rb` (生成物が古くないか・C のヘッダと ABI の印・`--examples` で全言語の見本を作って
  import と版の section を見る)、`tools/test_version.rb` (版の決まり)。今は両方通る (138 関数)。
- 道具 (この機械): TinyGo 0.44.0 (`~/toolchains/tinygo`)、Zig 0.17.1 (`~/toolchains/zig-x86_64-linux-0.17.1`。C も
  `zig cc` で作る)、Rust (target `wasm32-unknown-unknown` 入り)。clang・wasm-ld は無いが要らない。4 言語とも作れる。
- 本体の見本: `fmruby-core/flash/app/{c,rust,tinygo,zig}/{hello,tour}.app.{wasm,toml}`。作る rake は無く、SDK の
  `<言語>/build.rb tour -o <fmruby-core>/flash/app/<言語>` で作ってコミットする (前回は 31ab41a1、SDK f12833f から)。
  `tools/regress/install.rb` が `flash/app/tinygo/hello.app.wasm` を使い、sim_run.rb が `/app/tinygo/hello.app.wasm` を開く。
- 公開リポジトリの決まり: ソースのコメントと文書は ASCII・英語。日本語は `README.ja.md` と `docs/*.ja.md` だけ。

## S1: 境界とつなぎ

1. 本体で `rake boundary:sdk SDK=<SDK の checkout>` (S0 の後なので 156 関数、`file_secret_path` 無し)。
2. SDK で `ruby tools/gen_bindings.rb`、`ruby tools/check_bindings.rb`、`ruby tools/test_version.rb`。
- 受け入れ: SDK の `boundary.json` が本体の `sdk/boundary.json` とバイト単位で同じ (ABI の印も)。足されるのは 18 関数
  (`uart_*` 15・`gfx_draw_tile_scaled_raw`・`gfx_picture_info`・`gfx_write_sprite_image`) と記録
  `fmrb_gfx_picture_info_t`。消える・形が変わる関数・フック・event_buffer は無い (`app_set_text_cursor` の説明の文だけ)。
  4 言語の raw に 156 関数、検査が通る。生成物でない手書きの層はこの段では触らない (raw の追加だけで作れるはず。
  作れなければ止める)。

## S2: 薄い層と見本

- **UART は案 A で足す (決定 2026-11-30 ユーザ)**: 4 言語とも同じ形で足す。番号を持つ値に包む。Go `type Uart int32` と `OpenUart(unit, tx, rx, baud) (Uart, ok)`・
    `Read(buf)`・`ReadLine(buf)`・`Write(data)`・`Available()`・`Close()` ほか (`tinygo/fmrb/fmrb.go` に `// ---- FmrbUart` 節)。
    Rust `pub struct Uart(pub i32)` と `impl Uart` (`rust/src/lib.rs`)。Zig `pub const Uart = struct { unit: i32, ... }`
    (`zig/src/fmrb.zig`)。C は `c/fmrb.h` に C 文字列を取る `fmrb_uart_write_s` だけ (ほかは raw をそのまま)。
    形式 (data・stop・parity) は既定 8N1 の簡単な open と、全部を取る open の 2 つ。
  - どちらでも、描画の 3 つ (`draw_tile_scaled`・`picture_info`・`write_sprite_image`) は今の層の並び (Gfx の sprites and
    tiles の節) に足す見込み (形はユーザに見せてから)。
- 見本: tour・hello を 4 言語で作り直す (中身を変えるかは決めに従う。UART は sim のループバックでしか見せられないので、
  tour に足すなら「開けないときは理由を出す」作り)。`ruby tools/check_bindings.rb --examples` が通ること。
- 本体の見本の差し替え: `<言語>/build.rb {hello,tour} -o <fmruby-core>/flash/app/<言語>` (.app.toml は既にあれば上書き
  しない)。本体のコミットは 1 つ (件名例 `feat(apps): the wasm examples rebuilt with family-mruby-sdk 0.1.1`、本文に SDK の
  コミット)。
- 確認: sim・ブラウザ版で 4 言語の tour の全ページと hello (MCP の sim_* / web_*)、`rake regress:transfer:install`
  (tinygo の hello を使う)。**P4 (実機) は親がする**。

## S3: 文書と版

- 版: タグが無いので `tools/version.rb` は「VERSION のまま」と言う。前回の境界との比較は
  `git show c265586:boundary/boundary.json > /tmp/old.json; ruby tools/version.rb --base /tmp/old.json --from 0.1.0` で、
  足しただけなので**ツールの答えは 0.1.1**。**版は 0.1.1 (決定 2026-11-30 ユーザ)**。 `VERSION`・`rust/Cargo.toml`・`build.zig.zon` を揃える
  (`--write` が自動で決める番号と違うときは手で)。
- 文書 (英語と `.ja.md` の両方): `README*` (tour の大きさの表は作り直した値)、`docs/getting_started*` (新しい関数・
  UART の節、`122 boundary functions` の古い例の行)、`docs/tour.md`、`docs/maintaining*` (S0 の Ruby だけの関数は
  SDK に来ないこと)。CHANGELOG は今無い: 作るなら `CHANGELOG.md` (英語、0.1.0 と新しい版の 2 節)。
- サイト (`tmp/family-mruby.github.io` の `docs/languages/wasm.md`・`wasm.ja.md`): 版の番号は今書いていない。UART が
  wasm から使えること (ブラウザ版では使えない) と SDK の版を一言。サイトの push・配置は親。

## 触ってよい範囲・確認・止まる条件

- SDK の checkout と、本体の `flash/app/{c,rust,tinygo,zig}` と `doc/sdk_refresh/`。本体の sig・境界の道具は触らない
  (S0 で済み)。push・タグはしない (S4、ユーザの指示で)。
- 止まる: 生成物の作り直しで手書きの層が壊れたとき、関数の名前・形を変えたくなったとき (本体と同時に変える話なので
  ユーザに返す)、見本の .wasm が wasm のプールの上限 (getting_started の 256 KB・ページ数) を超えるとき。
- コミット: SDK も本体も `<種類>(<場所>): <要約>` (英語)。SDK は段ごとに分ける (S1 生成物、S2 層・見本、S3 文書・版)。
- report: `doc/sdk_refresh/report/s1.md`・`s2.md`・`s3.md` (数・大きさ・確認の結果・残り)。plan.md の表を更新。
  古い SDK で作ったアプリとの互換は確かめない (plan 3 章 4)。
