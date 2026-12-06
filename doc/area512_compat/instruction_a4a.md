# A4a 指示: 本体の直し (efont 10 と、スプライトの絵に描く向け先)

計画は plan.md (方針の「文字」と段 A4a)、経過は report/a1〜a3.md (特に a3.md 6 章)。
この段は **fmruby-core と fmruby-graphics-audio の本体**を直す。AREA512 の AREA512 互換層 (family-mruby-apps) は
この段では触らない (A4b で合わせる)。

## 1. efontJA_10 を `:ja` の 10 として足す (全端末)

- 一般のアプリが `set_font(:ja, 10)` で、英字も日本語も efont 10 で描けるようにする。今は 10 を頼むと
  8 (美咲) が選ばれている。8・12・16・太字 12 の動きは変えない。
- 置き場 (区画の表は変えない):
  - Retro: graphics-audio の WROVER のファーム (`main/graphics/graphics_handler.cpp` の SET_FONT。
    `FMRB_FONT_JA_EXTRA` の注釈にある 200 KB の線は、ユーザ決定で約 190 KB まで許す。注釈も直す)。
  - Modern (P4): フォントの区画 font_ja (`fmruby-core/tools/font_ja/font_ja_image.rb`、
    `main/drivers/display_local/fonts/font_ja/`。区画の像の版を上げるなら、版の食い違いの扱いも
    今の作り (doc/flash_layout) に合わせる)。
  - sim・ネイティブ版・ブラウザ版: 今のフォントと同じ置き方。
- Ruby 側の表 `FmrbGfx::FONT_AVAILABLE` と、`sig/fmrb_gfx.rbs` の `set_font` の説明 (大きさの一覧) を直す。
  sig を直したら `rake clean` してからビルド (fmruby-core/CLAUDE.md)。
- 大きさを測って report に書く: WROVER の graphics-audio の bin と区画の残り、P4 の font_ja の像の大きさと
  区画の残り、P4 のファームの大きさ (変わらないはず)、ブラウザ版のバンドルの増え方。

## 2. 「スプライトの絵に描く」向け先を canvas ごとに

- 今は `graphics_handler.cpp` の `g_sprite_image_target` が全アプリで 1 つで、あるアプリが絵に描いている
  間にほかのアプリの描画がその絵に入る (report/a3.md 6 章、sim で時計の字が写り込んだ)。
  向け先を canvas ごとに持たせ、ほかの canvas の描画は自分の canvas に描かれるようにする。
- 絵の透ける色を替える命令を足す (AREA512 の Sprite の `push(x, y, t)` で、t を絵ごとに替えられるように)。
  公開の API (`SpriteImage` ほか、`sig/fmrb_picture.rbs`・`fmrb_sprite.rbs` のどちらか) に置き、sig に書く。
- 線の形 (リンクの命令) を足すなら、ヘッダは `components/fmrb_wire/include` の 1 か所だけ。
  `rake wire:check` が通ること。graphics-audio と core の版の食い違いの扱いは、今の決まりに合わせる。
- 再現の試験を作る: 2 つのアプリ (1 つが絵に描き続け、1 つが自分の canvas に描く) で、
  互いの描画が混ざらないことを sim で確かめる。回帰の道具に足せるなら足す
  (fmruby-core doc/regression/usage.md)。

## 確かめること

- `rake regress` (fmruby-core)。graphics-audio の試験があれば流す。
- `rake regress:size` (内蔵 RAM は増やさない。ファームの大きさの変化を report に)。基準の更新はしない (親がする)。
- sim (Retro と Modern) で `set_font(:ja, 10)` の英字と日本語を撮る。12・16・8 が変わっていないことも。
- ESP32 のビルド: graphics-audio (WROVER) と fmruby-core (P4: TAB5) が通り、大きさを測る。実機には焼かない。
- 2. の再現の試験が、直す前に落ち、直した後に通る。

## 範囲

- 触ってよい: fmruby-core と fmruby-graphics-audio。それぞれ develop から作業ブランチ
  `feature/area512-a4a` を切ってコミットする。push しない。
- family-mruby-apps と AREA512 の写しは触らない。
- sdkconfig は触らない。区画の表は変えない。

## 止まる条件

- 区画の表を変えないと入らないと分かったとき。
- 線の形の変更が、古い graphics-audio・古い core との組み合わせを壊すとき (案を書いて返す)。
- 利用者から見た動きを決める必要が出たとき (今 10 を頼んでいるアプリの見た目が変わるのは決定済み)。
- 見立てと違う事実。

## report (report/a4a.md) に書くこと

大きさの計測、直した所、再現の試験、見立てと違った点、撤回した仮説、残件。終わったら sim_down し、
build-linux を既定 (Retro) に戻す。worktree を作ったら消す。
