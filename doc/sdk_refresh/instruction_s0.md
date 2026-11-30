# S0 の指示: `file_secret_path` を Ruby だけに出す

先に読む: `doc/sdk_refresh/plan.md` (3 章 1・4 章 S0・5 章)、`tools/boundary/gen.rb` の頭のコメント、`sig/README.md` の
「本体との境界の印」、`doc/app_boundary/plan.md` の印の決め (「印の書き方」「フック・リクエスト・内側」の行)、
`doc/remote_shell/plan.md`。足した元のコミットは `b6bdd821` (feat(file): FmrbFile.secret_path? on the app boundary)。

## 1. 今の形 (調べた結果)

- `sig/fmrb_file.rbs` の `def self.secret_path?: (String path) -> bool` は、`%a{fmrb.boundary}` のモジュール `FmrbFile` の
  ふつうのメソッドなので、境界の関数 `file_secret_path` として**全部の生成物に出る**: mruby の gem (`fmrb_boundary_mrb.inc`)・
  Lua (`_lua.inc`)・MicroPython (`_mp.inc`・`_py.h`)・WAMR の natives (`_wasm.inc`)・Spinel (`fmrb_boundary_ffi.rb`)・
  代わりの本体 (`_stub.inc`、tools/wamr_poc)・ファームのヘッダ (`fmrb_boundary.h`)、コミットする SDK の物
  (`sdk/boundary.json`・`sdk/c/fmrb_boundary.h`)、MicroPython の qstr の表 (`components/micropython/mp_embed/genhdr/
  qstrdefs.generated.h` の `MP_QSTR_file_secret_path`)。
- 印は 3 つだけ (`fmrb.boundary`・`fmrb.internal`・`fmrb.hook`)。**「Ruby だけ」を表す印は無い**。`fmrb.internal` を
  付けると全部の生成物から消え、mruby の gem の C の口も無くなる (手で書き足すことになる)。
- 使い手: 転送のアプリのリモートシェル `main/ruby/default_app/transfer/rshell.rb` (mruby。`mrb/transfer_combined.rb` に
  入る) の 1 か所だけ。Spinel の `FmrbFile` (`main/ruby/spinel/fmrb_app_base_spinel.rb` 1352 行あたり) は手書きで、
  `secret_path?` の包みは**今も無い** (ffi_func の宣言だけが生成で出ている)。
- 試験: `rake rshell:test` (`test/rshell/run.rb`) は自前の Ruby の偽物を使うので境界に依らない。`rake secret:test` は
  C の決まり (`main/kernel/fmrb_secret_path.c`) の試験。`tools/regress/stand_ins.rb` の `FmrbFile.secret_path?` は
  regress の Ruby の代わりで、そのまま。`rake boundary:check` (`gen.rb --check`、`rake test` に入っている) は
  SDK の物と qstr の表が sig と合うかを見る (qstr は**足りない物だけ**を咎め、余った物は咎めない)。

## 2. する事 (いちばん小さい形: Ruby だけの印を 1 つ足す)

1. **印** `%a{fmrb.ruby}` (名前は案。`fmrb.ruby_only` でもよい。決めたら sig/README.md と doc/app_boundary/plan.md の
   印の行に 1 行足す) を `gen.rb` に足す。意味: 境界の関数として作る (C の実体の照合・mruby の gem・Spinel の
   ffi・ファームのヘッダ) が、Ruby 以外の言語と SDK には出さない。
   - `Func` に `ruby_only` を持たせ、`visit` で印を見て立てる (`fmrb.internal`・`fmrb.hook` と同時に付けたら止める)。
   - `render` で、Ruby の型板 (`fmrb_boundary.h.erb`・`fmrb_boundary_mrb.inc.erb`・`fmrb_boundary_spx.inc.erb`・
     `fmrb_boundary_ffi.rb.erb`) には全部、それ以外 (`_lua`・`_mp`・`_py.h`・`_wasm`・`_stub`・`sdk_c.h`) には
     `ruby_only` を除いた物を渡す。`abi_hash` と `manifest` (boundary.json) も除いた物で作る。`--sdk` も同じ。
     `check_qstrs` は `_mp` の型板を描くので自然に合う。
   - 頭のコメント (印の説明と出力の表) に、何がどの出力に入るかを書き足す。`--check` と通常の出力の行に
     「157 functions (1 Ruby only)」のように両方の数を出す。
2. `sig/fmrb_file.rbs` の `secret_path?` に印を付け、9 行目あたりのモジュールの説明に一言 (Ruby だけ・なぜ) を足す。
3. **Spinel の包み**: `fmrb_app_base_spinel.rb` の `FmrbFile` に `path_read_only?` と同じ形で `secret_path?` を足す
   (plan の「mruby・Spinel から呼べる」)。足すと Spinel のアプリの大きさが増えるなら止めて報告 (使わないアプリに
   載らないことを生成 C で確かめる)。
4. 作り直す: `ruby tools/boundary/gen.rb` (または `rake boundary:gen`) → `sdk/boundary.json`・`sdk/c/fmrb_boundary.h` が
   変わる。`rake micropython:gen` で qstr の表から `file_secret_path` を抜く (差分がその 1 行と mpversion.h だけで
   あること。ほかが動いたら止める)。
5. 文書: `doc/app_boundary/plan.md` (印の表)・`sig/README.md` (印の節) に新しい印。ほかに境界の数 157 を書いた
   生きている文書があれば直す (report・archive は直さない)。

## 3. 受け入れ

- `sdk/boundary.json` の関数 157 → **156**、`abi_hash` が `6c83d35f` から変わる (新しい値を report に)。
  `sdk/c/fmrb_boundary.h` の `FMRB_ABI_HASH` も同じ値。
- `file_secret_path` が `_lua.inc`・`_mp.inc`・`_py.h`・`_wasm.inc`・`_stub.inc`・`sdk/` の 2 つ・qstr の表に**無い**
  (`grep -c` の結果を report に)。`_mrb.inc`・`fmrb_boundary.h`・`fmrb_boundary_ffi.rb` には**ある**。
- 生成物の差分は `file_secret_path` の分と ABI の印だけ (ほかの関数の並び・形が変わらない)。
- Ruby (mruby) の `FmrbFile.secret_path?` が今までどおり動く: sim の転送のアプリのリモートシェルで、`/home/wifi.toml`
  を `cat`・`get` できない (今までどおりの断り)、ふつうのファイルは読める。

## 4. 確認

- `rake boundary:check`・`rake rshell:test`・`rake secret:test`・`rake test` の該当部分、`rake regress`。
- sim: `rake build:linux` → リモートシェルで上の 2 つ (手順は doc/remote_shell の report に倣う)。
- **ESP32 のビルド・実機・flash は親がする**。`rake clean_all` を流さない。重い道具 (`regress:run`・`size`) も親。

## 5. 止まる条件

- 印を足さずに済む別の形が見つかり、そちらが明らかに小さいとき (変える前に報告)。
- Lua・MicroPython・wasm の側で、`file_secret_path` を名前で参照している手書きのコードがあったとき。
- Spinel の包みでアプリの大きさ (VM プール・生成 C) が増えるとき。内蔵 RAM の静的な増分が出るとき。
- 範囲の外 (family-mruby-sdk、graphics-audio、`vendor/`・`lib/upstream/`) を変える必要が出たとき。

## 6. コミット・report

- コミットは fmruby-core/CLAUDE.md の「コミット規約」: 件名 `<種類>(<場所>): <要約>` (英語、段の略称を置かない)。
  例: `feat(boundary): a mark for functions only Ruby calls, file_secret_path kept from the SDK`。生成物は同じコミットに。
  push しない。
- report は `doc/sdk_refresh/report/s0.md`: 印の名前と意味、変えたファイル、数 (関数・ABI の印・grep)、試験と sim の
  結果、残り。plan.md の S0 の行と「未確定事項 1」を更新する。
