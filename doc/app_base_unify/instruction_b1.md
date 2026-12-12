# B1 の指示: sig と両方の基底を照らす検査、足し忘れ 6 件の直し (目安 60 分)

> 対象: サブ (Opus) | 作業場所: fmruby-core (y8/patchify) | 2026-12-12

plan.md の方針 4 と「B0 の結果と決定」、report/b0.md (足し忘れ 6 件と、使い捨てで書いた検査の道具の説明) のとおり。

1. **検査**: sig の公開メソッドを、mruby の基底 (gem の mrblib と app.c・gfx.c の mrb_define_*) と Spinel の基底
   (fmrb_app_base_spinel.rb と境界の生成物) の両方が持つかを確かめる道具 (Ruby。rbs と Prism で読む)。意図した差は許す一覧に
   理由つきで書く (report/b0.md の約 15 件)。`rake test` (= `rake regress` の host) に入れ、1 秒未満。
2. **足し忘れ 6 件を直す**: Spinel の基底に mruby と同じ物を足す (present_window・sync_file・draw_button、set_text_size が self を
   返す、load_image が大きさと CRC32 を見て送り直す、resize で window_gfx に新しい大きさを伝える)。挙動は mruby の側に合わせ、
   仕様は変えない。
3. **sig から draw_scrollbar・scrollbar_hit を消す** (実装は f2d3be4b で外れている)。

## 決まり

- 確認はこれだけ: `rake regress` と `rake regress:spinel`。ほかの重い道具・sim・実機は使わない (親がまとまりの終わりに流す)。
- Spinel の罠 (型が絞れない呼び出しが黙って既定値になる、ivar の並び) に注意し、足した所の生成された C を読んで確かめる。
- 止まる条件: 直すのに既存のアプリの動きや公開の API が変わるとき。検査で 6 件以外の食い違いが見つかり、意図か不具合か
  決められないとき (許す一覧に入れず report に書いて返す)。
- push しない。コミットは英文、件名 `<種類>(<場所>): <要約>`、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。
  検査・直し・sig は別のコミットに。report は report/b1.md (常体、短く)。
