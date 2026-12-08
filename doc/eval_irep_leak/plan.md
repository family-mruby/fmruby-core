# eval がコンパイルしたコードを GC で返す

> 状態: 進行中 | 更新: 2026-12-07 | 直しを入れ sim・P4-Nano で増え方 0 を確認 (lib/upstream/patch/picoruby-eval)。3.4.0 に入れる。残りは dungeon_tale 側

## 目的

アプリが `eval` で読んだコード (シナリオの DSL など) を、使い終わって捨てたら GC で返す。
大きなゲームが「今いる場面の分だけ」をメモリに置けるようにする。

## 見つかった経緯

dungeon_tale (family-mruby-apps の app/dungeon_tale ブランチ) が、階とイベントを Ruby の DSL で書き、
`eval("proc do\n" + ファイル + "\nend")` で読む。古い階を捨てて `GC.start` しても戻らず、
`eval("1 + 1")` で 1 回 約 0.9 KB、2.3 KB の階のファイルで 1 回 約 11 KB ずつ増えた
(3.3.0 の Linux 版、64 ビット)。往復を速く回すと 1 秒たたずに NoMemoryError。
アプリは回避として「階ごとに 1 回だけ eval して proc を持ち続ける」形にしている
(dungeon_tale doc/eval_leak.md・doc/notes.md 第7c段)。

## 原因

picoruby-eval の `create_proc_from_string` (src/mruby/eval.c):

- コンパイラ (mruby-compiler) が作る irep は `refcnt = 1` (codegen.c)
- `mrb_proc_new` が `mrb_irep_incref` して 2 になる
- 作った側の 1 を誰も返さない (`mrc_irep_free` はコメントアウトされたまま)。proc が GC で消えても
  1 が残り、irep と子の irep・pool・syms・debug_info が VM を閉じるまで残る
- 本家 mruby の codegen は proc を作った直後に `mrb_irep_decref` している。上流 picoruby の
  master (2026-12-07 に確認) も直っていない

## 直し

`mrb_proc_new` の後に `mrb_irep_decref(mrb, irep)` (lib/upstream/patch/picoruby-eval/src/mruby/eval.c、
印は "fmrb: fix"。rakelib/setup.rake の setup_copy で上書き)。

- `mrc_irep` と `mrb_irep` は同じ並び (フィールドの順と型が同じ。VM はそもそも mrc_irep をそのまま実行している)
- コンパイラの確保は `MRC_TARGET_MRUBY` で `mrb_malloc(c->mrb, ...)` (prism_xallocator.h)。
  `mrb_irep_free` の `mrb_free` と同じ口
- 子の irep も `refcnt = 1` で、`mrb_irep_free` が子を decref して 0 で解放する
- eval が定義したメソッド・クラス・proc は、それぞれの proc が子の irep を incref しているので残る
- `eval` の文字列と `binding.eval` が同じ関数を通る (picoruby の `instance_eval` は文字列を受けない)

## 確認 (受け入れ条件)

- 試験のアプリ `flash/app/test/eval_free.app.rb` (ログ `EVALFREE ok|NG ...`):
  - `eval("1 + 1")` と、階の大きさの proc (配列・ハッシュ・lambda・case を作って呼ぶ) のそれぞれで、
    5 回と 45 回の mem_used の差が 2 KB 以内
  - eval が定義したメソッド・クラス・define_method・proc・閉包が、eval を 20 回と
    GC の後も正しく動く。構文エラーの後も eval が使える
- sim (64 ビット) と P4-Nano (32 ビット) で上が通る
- `rake regress` が通る
- dungeon_tale のキャッシュ (`@compiled`) をやめて、往復を繰り返しても増えない (アプリ側、別の作業)

## 結果

sim (Linux、64 ビット、Retro の構成)、`flash/app/test/eval_free.app.rb`。2 回目の 5 回と 45 回の mem_used:

| 繰り返し | 直す前 | 直した後 |
|---|---|---|
| `eval("1 + 1")` | 541976 → 582632 (1 回 約 1016 B) | 457392 → 457392 (0) |
| 階の大きさの proc | 750056 → 887608 (1 回 約 3438 B) | 457576 → 457576 (0) |

P4-Nano (32 ビット、NARYAv4 の開発ビルド、ファームだけ焼いて試験のアプリを送った): 直した後
`eval("1 + 1")` 354912 → 354912、階の大きさの proc 355072 → 355072 (どちらも 0)。

eval が定義したメソッド・クラス・define_method・proc・閉包は、直す前も後も、sim でも P4-Nano でも
GC の後に正しく動いた。`rake regress` (312 件) と `regress:screens` (35 件) が通った。

2026-12-09 (doc/picoruby_sync Y5b): eval は picoruby-eval から mruby-eval に替わり、lib/upstream/patch/picoruby-eval の写しは外した。
mruby-eval でも eval_free.app.rb が通る (doc/picoruby_sync/report/y5b.md)。

## 範囲外

- 上流 picoruby への PR (台帳 doc/reference/picoruby_upstream_pr_candidates.md に載せた)
- `require` (1 ファイル 1 回なので、残るのは最上位の irep だけで増え続けない)

## 未確定事項

- なし
