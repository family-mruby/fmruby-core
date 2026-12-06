# A2 指示: 部品 (Widget) とデモの骨格、A1 の決定の反映

計画は plan.md、前の段の経過は report/a1.md。A1 の作り (family-mruby-apps のブランチ
`area512-compat`、`apps/area512_runner/area512.rb`) の上に積む。

## 作るもの

1. **A1 の決定の反映** (2026-12-06 ユーザ決定、plan.md の方針):
   - SD の根は `/home/area512/` を全アプリで共用 (今の作りのまま。plan に書いた)。
   - AREA512 ランチャーの画面: 説明と、入っている AREA512 のアプリ (`/app/usr/*/main.manifest` を持つ物) の一覧を出し、
     一覧から選んで起動もできる。
   - 矢印キーは AREA512 と同じく ANSI の並び (`"\e[A"`・`"\e[B"`・`"\e[C"`・`"\e[D"`) で getch に渡す。
     AREA512 の本物が getch で何を返すか (1 回で並び全体か、1 字ずつか) を C の元で確かめて同じにする
     (Writer の `storage/home/tool/writer/` が読む形が手がかり)。ほかの文字の無いキー (Del・Home ほか) も同様。
2. **部品**: Widget (AREA512 の sig の 61 個全部)・WidgetList・WidgetTextView。元は C
   (`components/area512/mrbgems/picoruby-area512-widget/`) なので、見た目 (色・寸法・字の位置) を
   読んで Ruby で書き直す。A1 の Sprite の近似で足りない所 (はみ出しの切り取りなど) が出たら直す。
3. **メモリを部品ごとに分ける**: AREA512 互換層を、AREA512 の `require` の名前ごとのファイル
   (`area512-sprite`・`area512-widget`・`io/console` ほか) に分け、アプリが `require` した物だけ読む。
   A1 の計測で AREA512 互換層だけで +174 KB (64 ビットの sim) と重く、Widget を全部足すとさらに増えるため。
   分けた前と後で、Bomb・Solitair の VM プールを測って比べる。
4. **デモ `area512_tour`** (App Store の新しいエントリ、 AREA512 ランチャーに頼る): AREA512 の API だけで書き、
   Family mruby の API は使わない (本物の AREA512 でも同じものが動くように)。この段では、A1 と A2 で
   移した API (Display・Sprite・BandedSprite・IO・RNG・Machine・SD・Widget・WidgetList・
   WidgetTextView) の場面を、キーで順に進めて見せる。AREA512 の書き方 (main.manifest、自分で回す
   ループ) に合わせる。
5. AREA512 の Gallery (`storage/home/tool/gallery`、部品の見本) も、元のソースのまま
   `apps/area512_gallery/` として動かす。

## 確かめること

- sim (Retro と Modern) で、Gallery の全部の画面と、デモの全部の場面を撮る。Gallery は、AREA512 の
  元の画面 (README・docs の画像、`image/` にあれば) と見比べて、違いを report に書く。
- Bomb・Solitair が A1 と同じく動く (分けたあとも)。
- AREA512 ランチャーの一覧から Bomb を起動できる。
- VM プール: 素のアプリ・Bomb・Solitair・Gallery・デモの使用量を、A1 と同じ測り方で表にする。
- family-mruby-apps の `rake` が通る。

## 範囲

- 触ってよい: family-mruby-apps の checkout (ブランチ `area512-compat` の上でコミット)、
  `fmruby-core/flash/app/usr/area512_*` (git の外、sim の置き場)。
- fmruby-core の本体は触らない。足す物が要ると分かったら止まって返す。
- AREA512 の写し (`tmp/area512`) は読むだけ。AREA512 のアプリのソースは書き換えない。
- push しない。

## 止まる条件

- 見立てと違う事実。
- AREA512 のアプリのソースを書き換えないと動かない所。
- 利用者から見た動きを決める必要が出たとき (案を書いて返す)。
- VM プールが、分けたあとでも Retro の実機に収まりそうにないと分かったとき (数字と案を書いて返す)。

## report (report/a2.md) に書くこと

計測値、受け方の表の足し分、AREA512 の元との見た目の違い、見立てと違った点、撤回した仮説、
残件、画面の写しの一覧。終わったら sim_down。
