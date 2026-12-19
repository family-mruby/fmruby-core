# P3 の指示書: TLSF の VM (Lua・BASIC・MicroPython・WASM) で、走っている途中にページを足す (sim)

> 計画: plan.md (決定の節まで)。前の段: report/p2.md (ページの一覧・上限と残す決まり・mruby と Spinel の足し方)

## やること

1. TLSF のハンドル (components/fmrb_mem/fmrb_alloc.c) で、`fmrb_malloc`・`fmrb_calloc`・`fmrb_realloc` が失敗したとき、
   P2 と同じ決まり (ユーザのアプリのプールだけ、上限 6 ページ、PSRAM を 2 MB 残す、ほかのアプリが起きられる分を空ける) で
   ページを 1 枚取り、`tlsf_add_pool` で足して取り直す。アプリが終わるときのハンドルの片付けと、ページを返す順を確かめる
2. VM ごとに、失敗したときに GC (や VM の回収) をしてから呼び直す仕組みがあるかを読み、あればその後に足す (P2 の mruby と同じ考え)。
   無ければすぐ足す。どちらにしたかを VM ごとに報告に書く
3. **WASM**: linear memory は連続でなければならない。memory.grow が 1 ページを超える取り直しをするなら、足したページでは
   助からない。何ができて何ができないかを確かめ、できないなら報告に書く (無理に作らない)
4. 確かめ (sim): Lua と MicroPython で、1 ページを超えて使う試験のアプリ (app/test の下) が、途中でページを足しながら動き、
   終わったらページが戻る。BASIC は読んで足りれば試験は 1 本でよい。ログにページを足した・返したことが出る

## 確認

- `rake regress` (直しのたび)。最後に 1 回ずつ `rake regress:run`・`rake regress:screens`・`rake regress:size` (内蔵 RAM +0)

## 触ってよい範囲・止まる条件・決まり

- P2 と同じ (本体の checkout、`rake clean_all` しない、実機なし、push しない、ファイルは名指しでコミット)
- 止まる条件: 内蔵 RAM が増えるとき、既存のアプリの動きが変わるとき、VM の上流 (Lua・MicroPython など) の C に大きな改造が要るとき、
  3 時間を超えるとき
- 報告は report/p3.md。コミットは `feat(mem): ...` など
