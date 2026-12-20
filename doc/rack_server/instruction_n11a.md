# N11a の指示書: ブラウザ版・ネイティブ版の VM もページで伸ばし、上限無しの設定を足す

## 前提

- plan.md「ブラウザ版・ネイティブ版の VM のメモリ」(2026-12-21 ユーザ): 既定は Modern と同じ (1 MB のページで途中で伸び、上限も同じ。
  `max_pages` も同じに効く)。加えて、ブラウザ・ネイティブ専用のアプリのために**上限無しの設定**を .app.toml に足す (ESP32 では効かない)。
  上限無しでも全体の予備を残したところで止める (wasm はメモリが尽きるとページごと落ちる)
- 仕組みは doc/vm_mem_pages (plan.md・report/p1〜p4)、doc/reference/app_memory.md。今は FMRB_MEM_PAGED_APP_POOLS (fmrb_mem_config.h) が
  Modern と sim だけで、ブラウザ版・ネイティブ版はアプリの枠ごとの決め打ちのプール (1.5 MB / 3 MB ほか)
- ブラウザ版の wasm は 128 MB から始まり最大 1 GB (wasm/CMakeLists.txt の ALLOW_MEMORY_GROWTH・MAXIMUM_MEMORY)

## やること

1. ブラウザ版とネイティブ版でも FMRB_MEM_PAGED_APP_POOLS を使う。ページの置き場 (アリーナ) と全体の予備の大きさを、ホストのメモリに合わせて
   決める (ブラウザ版は wasm の heap から、ネイティブ版は malloc から)。既定の上限・`max_pages`・`large_memory` の意味は Modern と同じ
2. .app.toml に上限無しの設定 (名前は既存の書き方に合わせて決め、report に理由。例 `max_pages = 0` を「上限無し」にしない、意味が逆になるので
   別の名前が良い) を足す。ESP32 では読んで無視し、ログに 1 行。上限無しのアプリは、全体の予備に当たったら NoMemoryError
3. 文書: doc/reference/app_memory.md の表と、.app.toml の項目の説明
4. **N10 の残件**: compat を使うアプリ (Sinatra ほか) が、Thread を使わなくても mruby-task-thread・mruby-task-monitor の初期化の分
   (VM でおよそ +50 KB の見込み) を払っている (report/n10.md)。Thread を名指ししたときだけ初期化する形 (遅延の gem の仕組み) にし、
   前と後の VM の使用を測って report に (`rake regress:run` の基準との比べ)

## 確認

- `rake regress`、`rake regress:screens` (ブラウザ版・ネイティブ版が上がる)、`rake regress:run` (sim の VM プール。ページの扱いが Modern と
  同じままか)、`rake regress:size` (内蔵 RAM ±0)
- ブラウザ版 (web_up) とネイティブ版 (native_up) で: flash/app/test の page_grow が 4 ページまで、page_grow_limit が 3 ページで止まり、
  閉じるとページが戻る。上限無しの試しのアプリ (写し) が 6 ページを超えて伸び、予備で止まって NoMemoryError、ページは落ちない
- ブラウザ版で既存のアプリ (エディタ・ゲームの 2 本ほど) が今までどおり

## 止まる条件

- 既存のアプリの動きが変わる、ブラウザ版の起動が目に見えて遅くなる、範囲外の大きな変更、利用者から見た動きの選び方が要る。
  report/n11a.md に書いて返す

## 作業の決まり

- fmruby-core の本体 checkout (develop)。push しない。`rake clean_all` はしない。実機は使わない
- コメントは ASCII、PC 固有の値 (手元のパス・IP) を文書にもコミットにも書かない。コミットはファイル名を指定し、規約どおり
- 見つけた不具合は直し、別のコミットにして report に書く (利用者から見た動きが変わる直し方なら止まる)
- report: report/n11a.md
