# P1 指示書: 最大化ボタンの実装

先に読むもの: 直下の CLAUDE.md、doc/agent_workflow.md、fmruby-core/CLAUDE.md、
この段の [plan.md](plan.md) (動き・見た目・受け入れ条件はそちらが正)。

## 作るもの

1. **共通の C** (main/app に新しいファイル、例 `fmrb_app_layout.{h,c}`)。
   native/backend/native_winops.c の slot_t (gen・layout・saved・set) と apply の中身、
   winops_geom.c の矩形の計算とダブルクリックの判定を移す。口は「最大化の切り替え」
   「並べ方を 1 つ当てる」「今の並べ方を問う」。画面の大きさは全機種で取れる共通の口から
   取る (ネイティブ版の native_frame_base_size は共通側から呼ばない)。状態は
   アプリの世代 (gen) で別のアプリと混ざらないようにする。大きさと位置の変更が片方だけ
   通ったときに、覚えた矩形と実際が食い違わないこと。
2. **カーネルの Ruby** (main/ruby/kernel/fmrb_kernel/input_router.rb ほか)。ボタンの押下と
   離し、タイトルバーのダブルクリックを判定して 1 を呼ぶ。口は Spinel と mruby の両方の
   カーネルに要る。引きずりを始める範囲から、大きさを変えられる Window ではボタンの範囲を除く。
   動かした・大きさを変えた後に、ボタンの絵が戻ること。
3. **枠を描く 3 か所**: main/app/fmrb_app_shell.c、main/ruby/spinel/fmrb_app_base_spinel.rb、
   main/ruby/kernel/linux_window.app.rb。ボタンの位置の定数は 1 か所から取れる形にできるなら
   そうする (できなければ、互いを指すコメントを置く)。
4. **ネイティブ版**: native_winops.c は 1 を使う薄い口にし、自前のダブルクリックの判定を外す。
   `desktop.window_ops = false` の機種で Super + 矢印が切れる今の動きは残す。コンポジタの
   側で閉じるボタンの位置を見ている所 (native/wlr/comp_route.c など) があれば合わせる。
5. **試験**: 1 の計算と状態の host の試験 (既存の winops_geom の試験を移して足す)。
   カーネルの判定も host の試験か regress の場面で見る。
6. **文書**: Window の仕様を書いている文書とヘルプ (flash/help の元)。report/p1.md。

## 確認

- 直しのたびは `rake regress`。大きさを変えられる Window の描画の記録は変わる。
  **差が「ボタンの絵」だけであること**を見て、記録の更新は別のコミットにする。
  大きさを変えられない Window の記録に差が出たら止まる。
- 終わりに 1 回ずつ: `rake regress:screens`、`rake regress:size`、`rake regress:wl`。
  基準 (size・run・sim) の更新はしない。差を report に書く。
- sim (Retro と Modern) で目で見る確認は、plan の「動き」の表と、エディタ・Shell・
  画像ビューアの最大化と戻し、エディタの最大化 → F11 → F11。エディタは起動して 1 打鍵まで。
- 画面の写しは scratchpad に置く (リポジトリに入れない)。終わったら sim とネイティブ版を閉じる。

## 触ってよい範囲

fmruby-core だけ。graphics-audio・submodule・sdkconfig・既存のアプリ (flash/app) には
触らない。実機には触らない (次の段で親が行う)。

## 止まる条件

- 大きさを変えられない Window、または全画面の動きや絵を変えないと作れない。
- 既存のアプリの変更、または API・イベントの値の変更が要る。
- 通信プロトコル (fmrb_wire) の変更が要る。
- 内蔵 RAM が増える。
- plan の「動き」と違う動きを選ぶ必要が出た。

止まったら、状況と選べる案を report に書いて返す。

## report に書くもの

作りの要点、変えたファイル、試験の結果 (コマンドと数)、内蔵 RAM とファームの大きさの差、
最大化で増える画面用のメモリの計算、見立てと違った点、撤回した仮説、残件。

コミットは develop に意味のまとまりで分けて行う。push はしない。
