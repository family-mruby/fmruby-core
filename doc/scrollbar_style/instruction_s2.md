# S2 の指示書: 角を空けたバーの左の線を下まで、ランチャーとファイル選択の角を丸める

> 計画: plan.md。前の段: report/s1.md

## やること (ユーザの指摘、2026-12-19)

1. **右下の角を空けたスクロールバー**: 大きさを変えられる Window でバーを角の上で止めると、バーの下が開いたままに見えて違和感がある。
   バーの左の線だけは Window の下端 (利用領域の下端) まで伸ばす。角の印 (draw_resize_mark の塗りの三角) と押す判定・▼の位置は今のまま。
   ログビューアのようにアプリが自分で角を空けている場合も、バーの左の線が角の上で切れているなら同じに見えるか確かめ、揃える方法を報告に書く
   (アプリの書き換えが要るなら止まる条件)
2. **ランチャーとファイル選択の Window の角**: 今は直角 (launcher.rb の draw_launcher_frame、file_selector.rb の draw_file_selector が
   draw_rect で描く)。普通のアプリの Window と同じ半径・同じ見た目で角を丸める。普通のアプリの丸め方 (fmrb-app.rb の
   _apply_rounded_corner_regions、CORNER_R、draw_window_frame) を読み、デスクトップの canvas に描いている物で同じに見せる方法を選ぶ
   (角の外は背景の絵が見えること)。Spinel のデスクトップ (sim の Retro) と mruby のデスクトップ (ネイティブ版) の両方。
   ファイルマネージャなど、ほかにデスクトップが自前で描く Window があれば挙げる (揃えるかは親が決める)
3. 確認: `rake regress`。描画の記録の基準が変わるなら、写しを見てから別のコミットで更新する。写し (ネイティブ版と sim の Retro で、
   角を空けたバーの右下の拡大、ランチャーとファイル選択の Window の角の拡大) を作業用の一時の場所 (親が伝える) に PNG で置く

## 触ってよい範囲・止まる条件・決まり

- s1 の指示書と同じ (本体の checkout、`rake clean_all` しない、lib/ を直したら `rake clean`、実機なし、push しない、
  アプリの書き換えが要るとき・内蔵 RAM が増えるとき・VM の量が KB 単位で増えるとき・2 時間を超えるときは止まる)
- 報告は doc/scrollbar_style/report/s2.md。コミットは `feat(ui): ...`・`feat(desktop): ...` など英語、トレーラは s1 と同じ
- 重い回帰のうち、デスクトップの VM が変わりうるので `rake regress:run` は最後に 1 回流す (FlappyDemo が Object の表の境目にいる件は
  doc/lazy_gem_init/report/l4b.md)
