# W3 の指示: 手で書いた当たり判定を FmrbUI に置き換える (目安 60 分)

> 対象: サブ (Opus) | 作業場所: fmruby-core の本体 checkout (y8/patchify)。ストアの写しは worktree
> /home/kishima/fmrb/wt/apps-l1 (feature/bundled-apps) | 2026-12-11

plan.md の方針 2。手で当たり判定を書いている 15 本 (stackchan_remote・avatar・led_matrix・ntsc_color_test・robo_explorer・
last_words・pub_demo・stackchan・dbg_sample・hello_store・paint_pad・area512_runner・weather・encoder8・piano) のうち、
**FmrbUI のボタン・ラベルで同じ見た目と動きのまま書けるもの**だけを置き換える。

## 進め方

1. 15 本を読み、置き換えられるか・見た目が変わるかを 1 行ずつ表にする (W1 で済んだ pub_demo・dbg_sample・hello_store は除く)。
   置き換えない理由の例: 絵を描く面 (paint_pad・piano の鍵盤) で FmrbUI の部品の形に合わない、ゲームの画面、公開済み
   (area512_runner は版と app_min_os が要る)、L6 でストアへ移す物 (stackchan・stackchan_remote は触らない)。
2. 置き換えられるものを直す。**見た目か動きが変わるものは直さずに表に書く** (本数と名前を添えて親に返す。ユーザが決める)。
3. 確かめ: 直したアプリだけ、sim で前後を撮って `fmrb_pngdiff` (起動直後と、ボタンを 1 回押した後の 2 枚)。Modern 専用の
   アプリは Modern、ほかは Retro の 1 つだけ。最後に `rake regress` (描画の記録が変わったら意図した変化か見て、基準は別コミット)。
   regress:screens・regress:run は流さない (親がまとめて流す)。
4. ストアに写しがあるものは `rake from_core` で写し、未公開なら版はそのまま、公開済みなら版を上げずに止めて表に書く。

## 範囲

- 実機・build/ は触らない (別のサブが P4-Nano を使う)。土台 (picoruby-fmrb-app) は変えない。FmrbUI に足しが要るなら止まって返す。
- ユーザの checkout /home/kishima/fmrb/family-mruby-apps は触らない。
- コミットは英文、件名 `<種類>(<場所>): <要約>`、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。push しない。
  report は report/w3.md (常体、短く)。終わったら build-linux を既定 (Retro) で作り直し、sim を止める。用語: callback は「コールバック」。
