# L2・L3 の指示書: 3D の形とカメラ、点の投影

## 前提

- plan.md の「決まったこと」: 3D の形と回転・投影の計算はアプリ側 (core の C の整数)。描画側へは計算後の 2D の線を
  L1 の draw_lines と同じ命令で送る。描画側・WROVER・通信プロトコルには何も足さない (バージョンは 10 のまま)
- report/p0.md (esp-dsp より素の C の整数が速い、1 本の重さの内訳)、report/l1.md (draw_lines の作り、1 通 17 本)
- 依頼の元: アプリのリポジトリの vector_wing の core_request_wire3d.md (dev/games ブランチ。読むだけ。family-mruby-apps の
  checkout は別のセッションが使っているので、`git -C <apps> show dev/games:apps/vector_wing/doc/core_request_wire3d.md`
  で読む)。汎用であること (形・カメラを決め打ちしない、どの canvas にも、全端末で同じ命令) が要求

## 作るもの

1. `FmrbGfx::Mesh.new(points, edges, color = nil)`: points は `[x, y, z, ...]` の整数 (または Float を固定小数に)、edges は
   `[i0, j0, i1, j1, ...]`、color は 1 つか線ごとの配列。core の側に C の配列で持つ (アプリの VM のメモリ。作るときに 1 回だけ
   確かめる)。点と線の上限を決めて report に
2. `FmrbGfx::Camera3D.new(x:, y:, z:, yaw:, pitch:, roll:, focal:, cx:, cy:, near:, far:)` と、それを変える setter
3. `@gfx.draw_mesh(mesh, cam, x, y, z, yaw: 0, pitch: 0, roll: 0, scale: 1, color: nil)` (形の置き場所と向き。返り値は描いた
   線の数)。手前の面で切った線は切った所まで描く。画面の外の線は送らない
4. `@gfx.draw_lines3d(coords, cam, color)`: その場の 3D の線 (`[x0,y0,z0,x1,y1,z1, ...]`)
5. L3 `cam.project(x, y, z)` → `[sx, sy]` か nil (手前の面より手前)。同じ計算のコードを使う
6. 計算は固定小数の整数 (sin/cos は表)。Float を受けたら変換する。mruby と Spinel の両方、sig も
7. 試験: 描画の記録に 3D の場面 (回る立方体、手前で切れる線、画面の外)。ホストの C の試験で投影と切り方の数を確かめる。
   試験のアプリ (line_batch_probe か新しいもの) に、vector_wing に近い場面 (地面のグリッド + 形いくつかで約 250 本) を作る

## 受け入れ条件

- P4-Nano 426x240 で、上の約 250 本の場面が 30 fps に入るか、入らないなら何本までか。依頼の表 (246 本で 18 fps、Ruby で計算して
  draw_line) と並べて report に。Ruby で計算して draw_lines で送る場合も 1 回測って並べる (C に移した効き目を分けるため)
- Tab5 で同じ場面を 1 回
- sim (Retro・Modern)・ネイティブ版で同じ画素 (描画の記録)。`rake regress` が通る。`regress:screens` を最後に 1 回
- 使わないアプリの VM と内蔵 RAM が増えない (`regress:boot` の P4-Nano、`regress:size` は最後に 1 回)

## 止まる条件

- 描画側や通信プロトコルに何か足さないと成り立たないと分かったとき
- 今ある API (draw_line・draw_lines ほか) の動きが変わる直し方しか無いとき

## 作業の決まり

- 本体 checkout の develop (graphics-audio は変えない見込み。変えるなら止まる)。別の worktree wt/mini-slim では別のサブが
  Mini の storage とファームを直している (config/boards/{sticks3,atoms3r,stopwatch}・storage の CMake・build_options の
  Mini の部分) ので、そこには触らない。push しない
- 実機は P4-Nano と Tab5 (電源は切ってある)。焼くのは rake の CLI と app_sync。/home は残す。終わったら board_power で
  電源を切る。StopWatch には触らない
- コメントは ASCII、PC 固有の値をコミットと文書に書かない。コミットはファイル名を指定し、規約どおり
- report/l23.md (経過・数・撤回した仮説・残件)、plan.md の状態行
