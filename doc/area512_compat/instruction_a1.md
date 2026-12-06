# A1 指示: AREA512 ランチャーの骨格と、ゲームが動く最小の互換

計画は plan.md。この段では、AREA512 のゲーム Bomb と Solitair を、ソースを書き換えずに
Family mruby の sim で最後まで遊べるところまで作る。

## 材料

- AREA512 の写し (MIT、読むだけ): `<family-mruby>/tmp/area512`
  - ゲーム: `storage/home/game/bomb`、`storage/home/game/solitair` (`main.manifest` が読む順)
  - API の正: `components/area512/sig/picoruby/*.rbs`。中身は
    `components/area512/mrbgems/picoruby-area512-*/src/*.c` と `components/area512_hal/`
  - 使い方: `PicoRuby.md`、`docs/ruby-api.html`
- App Store の checkout: `<family-mruby>/tmp/family-mruby-apps`
  (書き方は README.md、検査は `rake`)
- Family mruby のアプリの書き方: `.claude/skills/fmrb-app-new/SKILL.md`、描画の API は
  `fmruby-core/sig/fmrb_gfx.rbs`、ファイルを分けたアプリの例は `fmruby-core/flash/app/modern/chat.app.rb`
  (`require "/app/modern/chat/talk"`)、止まる getch の例は `fmruby-core/main/ruby/default_app/shell.app.rb`

## 作るもの

すべて family-mruby-apps の checkout の中 (新しいブランチ `area512-compat`):

1. `apps/area512_runner/`: AREA512 互換層。
   - Display・Sprite・BandedSprite・IO (`STDIN.getch`・`raw` ほか、ゲームが使う物)・RNG・
     Machine の差 (`uptime_us` ほか)・SD (根を端末の置き場に読み替える。置き場は report で提案)・
     `Widget.theme_*`。
   - AREA512 の `require` の名前 (`area512-sprite`・`area512-widget`・`rng`・`io/console`・
     `machine`・`area512-sdfat` ほか) を、 AREA512 互換層が持つ物として受け流す。
   - 色は RGB888 → RGB332。文字は efont の大きさを近い `:ja` に。
   - ゲームのループ (描く → getch で止まる) は、キーの溜まりと別のタスクで回す。
   - これ自体がランチャーに出る必要があるか (説明だけの画面か、出さないか) は案を report に。
2. `apps/area512_bomb/`・`apps/area512_solitair/` (名前は案。store の id の規則に合わせる):
   元の `.rb` をそのまま写し (`.mrb` は写さない)、LICENSE (AREA512 の MIT の表示) と、
   数行の `.app.rb` (AREA512 互換層を require し、manifest の順に元のソースを読む) と `.app.toml`。

## 確かめること

- sim (Modern と Retro) で Bomb と Solitair を起動し、キーで操作して勝ち負けの画面まで行く。
  Solitair の記録が書かれて、次の起動で読まれる。画面は sim_screenshot で撮り、report に添える。
- 終了 (q) で Window が閉じ、落ちない。もう一度起動できる (定数の守りが効く)。
- VM プールの消費を、ゲームの起動中に測って report に書く (周期のダンプの `fmrb_app:`)。
- family-mruby-apps で `rake` が通る (依存の仕組みはまだ無いので、検査に引っかかったら報告)。
- fmruby-core を触った場合は `rake regress`。

store の install 先は `/app/usr/<id>/`。sim でそこへ置く方法は自分で調べて report に書く
(`fmruby-core/flash_local/` は gitignore で、sim の storage に合成される)。

## 範囲

- 触ってよい: family-mruby-apps の checkout (新しいブランチ)、`fmruby-core/flash_local/`。
- fmruby-core の本体は触らない。本体に足す物が要ると分かったら止まって返す
  (例: アプリの VM で止まる getch が作れない、require が install 先から読めない)。
- AREA512 の写しは読むだけ。
- コミットは family-mruby-apps の作業ブランチまで。push しない。

## 止まる条件

- 見立てと違う事実 (Sandbox の require の中でループが止まると回らない、など)。
- ゲームのソースを書き換えないと動かない所が出たとき (書き換えずに済む案を考えてから、それでも要るなら返す)。
- 利用者から見た動きを決める必要が出たとき (SD の置き場など、案を書いて返す)。
- ユーザの作業が要るとき。

## report (report/a1.md) に書くこと

計測値 (VM プール)、受け方の表 (AREA512 の物 → Family mruby の物)、見立てと違った点、
撤回した仮説、残件 (A2 以降に回した API)、sim の画面。
終わったら sim を sim_down で片付ける。
