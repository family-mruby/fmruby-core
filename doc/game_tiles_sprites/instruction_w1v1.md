# W1・V1 の指示書: 一番下の白い線と、viewport の合成のきっかけ

> 計画: plan.md の W1・V1。決定 (2026-12-15 ユーザ)。背景は family-mruby-apps の
> apps/rpg_demo/doc/notes.md の「白い線」「2回目の声」(読むだけ。family-mruby-apps は触らない)

## W1: 白い線の原因を突き止めて直す

- 描画は fmruby-core main/drivers/display_local/ (P4・Linux 版。graphics-audio の sim は関係しない)
- 先に切り分ける: render_frame の中で、合成した絵の一番下の行 (と、viewport の canvas の下端の行) に
  地の色でない白 (0xFFFF など) が出たら数えてログに出す一時の計装を入れ、Linux 版 (native) で再現する。
  再現の場面は rpg_demo の城で上へ歩く形を、試験アプリで作る (黒い地図の canvas を viewport で上へ
  1 px ずつずらす。TileRing で行を足すと同じ形になる)。出れば合成、出なければ拡大して送る段階
  (backend の present。P4 は PPA、ソフトは pushRotateZoom) を読む。P4 の画面取りが 432x240 で右に
  6 px の黒い帯が出た件 (notes の第8段) も同じ所の扱いかもしれない
- 原因を report に書いてから直す。一時の計装は消す (残すなら常設に値する形で)
- 直したあと、同じ試験アプリで出なくなったことを確かめる。P4 実機は親が見る

## V1: viewport の変更は次の present で効かせる

- 今は SET_CANVAS_VIEWPORT を受けると g_needs_render を立てる。これをやめ、変えた値は覚えておいて、
  その canvas の次の present で合成に入れる (present と同じ合成で、絵と viewport がそろう)
- 使っている所は fmrb-tilemap.rb (TileRing)、fmrb-gfx.rb、fmrb-app.rb、core の rpg_demo と試験 2 本
  (tile_ring_redraw・ring_probe)、apps の rpg_demo。これらが viewport を動かしたあと present を呼んでいるかを
  読み、呼ばずに viewport だけで動かしている所があれば止まって報告する (見え方が変わるため)
- .rbs の set_viewport に「次の present で効く」と書く
- 通信プロトコルは変えない見込み。変えるならバージョンは 9 のまま足す (3.5.3 から既に上げてある)

## 触ってよい範囲

fmruby-core の display_local、lib/gems/picoruby-fmrb-app、sig、flash/app/test、doc/game_tiles_sprites。push しない。

## 止まる条件

- 既存のアプリの見え方が変わる直し方しか無いとき
- 内蔵 RAM が増えるとき、見立てと違う事実が出たとき

## 確認 (時間も資源)

- `rake regress` を 1 回。native で試験アプリを 1 回 (直す前に出ること、直した後に出ないこと)
- ESP32 のビルドはしない (親が P4 で見る)

## report

report/w1v1.md: 白い線の原因と切り分けの経過、直し方、viewport の変更の形、確認の結果、残件。
