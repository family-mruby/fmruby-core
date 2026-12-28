# L5 の指示書: 三角形をまとめて描く `fill_triangles` と、3D の形を塗る `fill_mesh`

## 前提

- 読む物: plan.md、report/l1.md (draw_lines の作り。同じ形にする)、report/l23.md・l4.md (形・カメラ・霧・裏の面)、
  doc/arm_pilot_window/report/p3.md (塗りの 1 こまの内訳。機械語にした後は描画の命令が 4 分の 3)、
  doc/reference/gfx_boundary_issues.md の制約 C1〜C6
- 今は三角形 1 枚ごとに 1 つの命令。約 100 枚の図で、描画の命令は Window 18 ms・全画面 32 ms (P4-Nano)

## 作る物

### A. `@gfx.fill_triangles(coords, color)`

1. coords は `[x0,y0,x1,y1,x2,y2, ...]`、color は 1 つか三角形ごとの配列。引数の決まり・上限の扱い・誤りの文は
   draw_lines にそろえる
2. 通信プロトコルに命令 `FILL_TRIANGLES` を 1 つ足す (DRAW_LINES の次の空き番号)。前後に頼らない 1 通の形、座標は
   符号つき int16、色は RGB332 で 1 つか枚ごと。リンクのバージョンは 10 → 11 (10 は 3.8.0 で出た。リリースごとに 1 つ)
3. 描画側は 2 系統とも (display_local と graphics-audio)、ネイティブ版・ブラウザ版・Mini も同じ命令で動く。
   汚れた行の印は 1 通に 1 回。**`fill_triangle` を順に呼んだのと同じ画素**になること
4. m5gfx_task など、DRAW_LINES を扱っている所は全部さがして同じに足す

### B. `@gfx.fill_mesh(mesh, cam, x, y, z, yaw:, pitch:, roll:, scale:, color:, light:)`

1. `Mesh.new(..., faces:)` の面 (表から見て左回り) を塗る。計算は fmrb_gfx3d.c の C の整数で、出てくる 2D の三角形を
   A と同じ命令で送る。描画側には 3D を足さない (2026-12-21 の決定)
2. 面は凸の多角形。裏の面は省く。手前の面で切る (切ると角が増える)。画面の外の面と、外接球が外の形は送らない
3. 形の中の面は、奥から手前の順に送る。形どうしの順は呼ぶ側が決める。そのために `cam.depth(x, y, z)`
   (カメラから見た奥行き) を足す
4. 明るさ: 面の向きと光の向きから段をつける。光の指定の形と既定は、既存の Camera3D の霧の書き方に合わせて決め、report に
   理由を書く。色は RGB332 のまま、どの端末でも同じ画素。霧も線と同じに効く
5. 面ごとの色も渡せるようにする (Mesh の側か引数か、既存の形に合う方)。faces の無い Mesh は ArgumentError
6. 返り値は送った三角形の数

A・B とも mruby と Spinel の両方、sig の説明 (両言語、1 行目は 111 バイトまで)、エディタのヘルプ。使わないアプリの VM と
内蔵 RAM を増やさない。作業場所を大きな配列でスタックに置かない (アプリのスタックは小さい)。

### C. ほかの候補 (測ってから)

A・B の後で、1 こまの時間がどこに残っているかを P4 で分けて測る。はっきり効く手がもう 1 つ見えたら入れてよい
(例: 描画側の三角形の塗りの内側、1 通の大きさ)。効かなければ入れず、数だけ report に書く。
既存の命令の画素が変わる直しはしない。

## 試験

- 描画の記録に場面を足す: fill_triangles (1 色・枚ごと・画面の外・負の座標・1 通を超える枚数)、fill_mesh (回る立方体・
  手前で切れる形・霧・明るさ・裏の面)。ホストの C の試験に、切り方・並び・明るさ
- `fill_triangle` を順に呼んだ絵と fill_triangles の絵が同じ画素になることを sim (graphics-audio) と
  ネイティブ版 (display_local) で 1 回ずつ
- P4-Nano で: 1 通ずつとまとめての時間 (100・300 枚、Window と全画面)、fill_mesh の場面 (arm3d_probe の図に近い 12 個の形)。
  測る台本は 1 分ほど

## 受け入れ条件

1. P4-Nano で、100 枚の三角形を出す `on_update` の時間が、1 枚ずつの半分以下
2. fill_mesh で、機械語 (PicoAOT) なしの普通の Ruby のアプリが 12 個の形を Window で 30 fps で塗れる。届かなければ数を書く
3. 上の画素の一致。`rake regress` が通る。既存の描画の記録の基準は変わらない
4. `regress:size` を最後に 1 回: 内蔵 RAM +0。ファームの増えた分を書く (NARYAv3 は区画の残りが 5%)

## 止まる条件

- 既存の API の動きか画素が変わる直し方しか無いとき
- 内蔵 RAM が増えるとき、NARYAv3 の区画に入らないとき

## 作業の決まり

- 本体 checkout の fmruby-core と fmruby-graphics-audio。どちらもブランチ `feature/gfx-triangles`。push しない
- lib/ と sig を直したら `rake clean`。ESP32 のビルドは NARYAv4 (この綴りのまま。違う綴りだと黙って S3 向けになる。`FMRB_HW_TARGET` を環境変数で)
- 実機は P4-Nano だけ (WiFi は `board: "naryav4"`、焼くのは app_sync、/home は残す、先にミュート)。終わったら
  board_power で電源を切る。ほかのポートの端末に触らない
- 未コミットのまま残す物: `config/boards/stopwatch/...` の変更、submodule の ` m`、`dependencies.tab5.lock`
- 自分が起動した物だけ止める。`fmrb-apps-runtime` には触らない
- コメントは英語の ASCII。IP・ホスト名・手元のパスをコミットと文書に書かない
- report/l5.md に経過・数・撤回した仮説・残件。plan.md は触らない
