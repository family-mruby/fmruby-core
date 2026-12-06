# A4b 指示: 重い所を C に (Widget・WidgetList・WidgetTextView・Dot を本体の mrbgem へ)

計画は plan.md (段 A4b)、経過は report/a1〜a3.md と report/a4a.md。A4a の作業ブランチ
`feature/area512-a4a` (fmruby-core・fmruby-graphics-audio) と、family-mruby-apps のブランチ `area512-compat` の上に積む。

## 作るもの

1. **本体の C の mrbgem `picoruby-fmrb-area512`** (`fmruby-core/lib/gems/picoruby-fmrb-area512/`、
   family_mruby.gembox に入れて全端末のファームに入れる):
   - Widget (AREA512 の sig の 61 個全部)・WidgetList・WidgetTextView・Dot (`.a5d` の読み書き、`push`、
     `overlap?`、`painted_*`、`Dot.edit` の編集器) を C で。手本は AREA512 の本物の C
     (`tmp/area512/components/area512/mrbgems/picoruby-area512-widget`・`-dot`) と、
     family-mruby-apps の Ruby 版 (A2・A3 で書いた見た目の正解)。
   - 描く先は Family mruby の描画の C の API (アプリの描く場所へ送る命令。FmrbGfx の binding が使う物と同じ)。
     AREA512 の Sprite (互換層の Ruby の物、A4a で描画側の絵に描く形) に描けること。
   - C の側の状態 (テーマの色、開いているモーダル、一覧の状態など) は 1 組だけ持つ。AREA512 のアプリは
     同時に 1 本でよい (ユーザ決定)。2 本目が使おうとしたら、分かるエラーを上げる。
   - テーマ (`/home/area512/etc/theme` の読み込み) の扱いは Ruby 版と同じにする。
   - メモリは fmrb_mem.h の関数 (mruby の実行タスクでは fmrb_malloc)。素の malloc を使わない。
     少量なら static の配列。内蔵 RAM は増やさない。
   - mrbgem の書き方・置き場は既存の lib/gems の物と fmruby-core/CLAUDE.md に従う。sig
     (`sig/`) に AREA512 のクラスを書くかは、エディタの型支援に出すかの話なので、書かずに report に案を書く。
2. **App Store の AREA512 互換層** (family-mruby-apps): Ruby 版の Widget・WidgetList・WidgetTextView・Dot を消し、
   C の gem を使う形に直す。`require 'area512-widget'` などの受け流しはそのまま。C の gem が無い古いファームでは、
   分かる言葉のエラー (要るファームの版) を画面に出す。
3. **ライセンスの表記** (2026-12-06 ユーザ指示): C の gem は AREA512 (MIT、Copyright (c) 2026 hamachang、
   `tmp/area512/LICENSE`) の C を元にするので、元の著作権の表示を残す。
   - `fmruby-core/THIRD_PARTY_LICENSES.md` に AREA512 の節 (目次・どこで使っているか・MIT の全文) を足す。
     書き方は既存の節 (同じ作者の picoruby-ti の節など) に合わせる。
   - gem のディレクトリに LICENSE (AREA512 の表示) を置き、C のファイルの先頭に出どころを英語の注釈で書く。
   - family-mruby-apps の AREA512 互換層 (`apps/area512_runner/`) にも、AREA512 の C を読んで書いた物なので
     LICENSE (AREA512 の表示) と README の出どころを足す (ゲームの各エントリには A1 から入っている)。
4. A4a の残件: AREA512 互換層の Sprite を、A4a で足した `SpriteImage#set_transparent` と canvas ごとの向け先に
   合わせる (A3 の「最後に全体を塗った色だけ正しく透ける」制約を消す)。
5. 計測の結果、AREA512 のアプリが Retro の通常の 500 KB のプール (32 ビットの見積もり) に入るなら、
   そのアプリの `large_memory` を外す。入らない物は残し、理由を report に。

## 確かめること

- **見た目**: Gallery の全タブとモーダル、tour の全場面、Bomb・Solitair・Paint・Dot.edit を、sim (Retro と Modern) で撮り、
  A3 の写し (`<scratchpad>/a3_shots/`、
  NAS にも同じ物) と 1 枚ずつ比べる。違いは report に全部書く (画素の差は `tools/fmrb_pngdiff.rb` があれば使う)。
- **VM プール**: A3 と同じ測り方で全アプリ (sim と、ブラウザ版の 32 ビット)。A3 と並べる。
- **速さ**: Gallery・tour・Dot.edit で、1 画面を描く時間 (と、測れるなら VM の命令数) を Ruby 版 (A3 の作り) と比べる。
  比べ方は report に書く。
- **ファームの大きさ**: S3 (NARYAv3) と P4 (TAB5) の bin の増え方、`rake regress:size` (内蔵 RAM は増やさない。
  基準は更新しない)。
- `rake regress` (fmruby-core)、family-mruby-apps の `rake`。

## 範囲

- 触ってよい: fmruby-core と fmruby-graphics-audio (ブランチ `feature/area512-a4a` の上でコミット)、
  family-mruby-apps (ブランチ `area512-compat` の上でコミット)、sim の置き場 (`fmruby-core/flash/app/usr/area512_*`)。
- AREA512 の写しとアプリのソースは変えない。sdkconfig・区画の表は変えない。push・develop へのマージはしない。
- 前からある関係ない作業中の変更 (fmruby-core の doc/area512_compat/・doc/mobile_dev/・doc/README.md・submodule の印・
  micropython の genhdr、graphics-audio の flash/etc/display_conf_linux.txt・flash/home/) はコミットしない。

## 止まる条件

- 見立てと違う事実。C にすると AREA512 の見た目・動きと合わせられない所。
- 本体の別の所 (描画の API、線の形) を変えないと書けない所 (案を書いて返す)。
- 内蔵 RAM が増える、ファームが区画に入らない。
- 利用者から見た動きを決める必要が出たとき。

## report (report/a4b.md) に書くこと

作った物、見た目の比較 (違いの全部)、VM プール・速さ・ファームの大きさの表、見立てと違った点、撤回した仮説、残件。
画面の写しは scratchpad の a4b_shots/ に置き、終わったら NAS
(手元の共有の置き場、`scp` で送れる) にも写す。
終わったら sim_down し、build-linux を既定 (Retro) に戻す。
