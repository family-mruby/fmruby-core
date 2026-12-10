# L4 の指示: BASIC app demo を機能のツアーに作り直す

> 対象: サブ (Opus) | 作業場所: fmruby-core の本体 checkout、ブランチ y8/patchify | 2026-12-10

## 目的

デスクトップの既定のアイコンにある「BASIC app demo」(flash/app/basic/basic.app.bas、今は変数と計算を PRINT するだけの
55 行) を、Family mruby の BASIC で何ができるかを見せる**機能のツアー**に作り直す (2026-12-10 ユーザ)。wasm のツアー
(flash/app/c/tour ほか) の BASIC 版の位置づけ。

## 中身

- メニューから項目を選ぶ (キーボードの数字・矢印と Enter。マウスのクリックで選べるならそれも)。項目の案:
  文字と色 (LOCATE・COLOR・カナ)、絵 (線・四角・円など、使える命令)、スプライト、音 (PLAY・BEEP)、キー入力 (INKEY$・STICK)、
  計算と文字列。各項目は短い実演と、そのとき使った命令を画面に出す。項目の数と並びは BASIC が持つ命令から選ぶ
  (doc/fmrb_basic と、ほかの見本 sample_11〜13 の使い方を読む)。
- Retro (320x240) と Modern (426x240 など) の両方で崩れない。0 か Esc で終わる。
- 注釈 (REM) は英語 (コードの決まり)、画面の文字は日本語のカナでよい (ほかの見本と同じ)。読んで学べる書き方にする。
- .app.toml の名前を合う名前にする (例: BASIC Tour。デスクトップの既定のアイコン・回帰の場面が名指ししているなら付け替える)。

## 確かめ

- `rake basic:test` と `rake regress`。BASIC の golden に足せる部分 (画面に出す文字の確かめ) があれば足す。
- sim の Retro と Modern で各項目を開いて画面を撮る (sim_up / sim_app / sim_input / sim_screenshot、終わったら sim_down)。
  音の項目は `ruby tools/fmrb_audio_probe.rb` で鳴っていることを数値で見る。

## 止まる条件・範囲

- BASIC のインタプリタ自体 (命令) を足したり直したりする必要が出たら止まって返す (このアプリは今ある命令だけで作る)。
- 触ってよいのは basic.app.bas・.app.toml とそれを名指しする所、doc/launcher_curation/report/l4.md。
- コミットは英文 (`feat(basic): ...`)、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。push しない。自分のファイルだけ add。
