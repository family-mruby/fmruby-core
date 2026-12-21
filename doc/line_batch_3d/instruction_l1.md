# L1 の指示書: 線をまとめて描く `draw_lines`

## 前提

- plan.md (決まったこと・機種ごとの確認)、report/p0.md の「L1 の形の案」と 1 本の重さの内訳、report/d1.md。
  描画の道筋の図は doc/reference/display_pipeline_p4.html
- アプリと表示は P4 で同じコア 1。まとめる価値は「1 本ごとの決まった手間を消すこと」(アプリ側の C 13 µs、表示側の
  ほどく 29 + 振り分けほか 26 µs)。線を引く所 (約 53 µs) は残る

## 作るもの

1. **API**: `@gfx.draw_lines(coords, color)` と `@gfx.draw_lines(coords, colors)`。coords は `[x0, y0, x1, y1, ...]` の整数の
   配列、color は 1 つ、colors は線ごとの色の配列 (本数と同じ長さ)。返り値は送った本数。上限を超えたら `ArgumentError`
   で数と上限の両方を出す (`draw_lines: too many lines (N, max M)`)。上限は P4・Linux 版・ブラウザ版・ネイティブ版 4096、
   Retro 1024 (Mini は P4 と同じでよいか、メモリを見て決めて report に)。coords の長さが 4 の倍数でない・色の数が合わない
   ときも ArgumentError。今の `draw_line` と同じ座標の切り方・同じ画素になること
2. **通信**: 新しい命令 `FMRB_LINK_GFX_DRAW_LINES`。1 つの gfx_cmd に入るだけ (int16 x4 で 20 本、線ごとの色なら 16 本程度)
   を詰め、前後に頼らない命令として繰り返し送る (続きの状態を持たない)。**通信プロトコルのバージョンを 9 → 10** に上げる
   (3.7.0 の後で初めて。同じリリースのうちに足す命令は 10 に足す)。ヘッダは components/fmrb_wire/include の 1 か所
   (`rake wire:check`)
3. **描く側** (全部): P4 の display_local (Modern と Mini)、graphics-audio (Retro の WROVER と Linux の sim)、ブラウザ版・
   ネイティブ版の描く所。1 通の中の線は LovyanGFX の startWrite / endWrite の間で続けて引き、行の印は 1 通で 1 回
4. **言語**: mruby と Spinel の両方 (Spinel の binding、`sig/fmrb_gfx.rbs`)。picoruby の gem にも要るなら同じに
5. **試験**: 描画の記録 (`rake regress`) に draw_lines の場面 (1 色・線ごとの色・画面の外にはみ出す線・上限)。
   P0 の試験のアプリ (line_batch_probe) に draw_lines の場面を足す

## 受け入れ条件

- P4-Nano 426x240 で、line_batch_probe の draw_lines の場面が draw_line の同じ本数より速い。30 fps に入る本数を
  P0 (約 160 本) と並べて report に (見込みは約 350 本)。640x360 も。Tab5 も同じ場面で 1 回
- `rake regress:underrun BOARD=naryav4` と `BOARD=tab5` で全場面 0 件 (D1 のとおり)
- `rake regress` が通る。sim (Retro・Modern) で draw_lines が draw_line と同じ画素 (描画の記録の比べ)。
  `regress:screens` を最後に 1 回
- WROVER (graphics-audio の esp32 のビルド) が通る。Retro の実機は今つないでいないので、実機の確認は残件に書く
- 使わないアプリの VM と内蔵 RAM が増えない (`regress:boot` の P4-Nano・Tab5、`regress:size` は最後に 1 回)

## 止まる条件

- 今の `draw_line` の画素・動きが変わる直し方しか無いと分かったとき
- 通信の形を、前後に頼る (続きの状態を持つ) 形にしないと成り立たないと分かったとき
- graphics-audio の版の決め方・リリースの順に関わる判断が要るとき

## 作業の決まり

- 本体 checkout の develop と、graphics-audio (fmruby-graphics-audio、develop。未コミットの
  flash/etc/display_conf_linux.txt には触らない)。push しない
- 実機は P4-Nano と Tab5 (busid・IP は親が渡す)。焼くのは rake の CLI と app_sync / keep_home。/home は残す。
  終わったら board_power で電源を切る。StopWatch には触らない
- コメントは ASCII、PC 固有の値をコミットと文書に書かない。コミットはファイル名を指定し、規約どおり (core と
  graphics-audio は別々のコミット)
- report/l1.md (経過・数・撤回した仮説・残件)
