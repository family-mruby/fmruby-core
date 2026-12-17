# M1 の指示書: 増え方を測り、原因を特定して直す

> 計画: plan.md

## やること

1. **読む**: doc/scroll_lab/report/r2.md 6 章 (見つけた時の数)、VM の使用量が出るログ (`fmrb_app:` の周期ダンプ・
   `spawn:` の行)、doc/reference/internal_ram_budget.md、`rake regress:run` の測り方 (tools/regress/)。メモリの
   project_vm_pool_headroom (VM プールを使い切ると黙って死ぬ) の話は doc/ の該当の所
2. **sim で再現**: Modern の sim (Spinel のデスクトップ) で、アプリを起こして閉じるのを 20 回以上自動で繰り返し、
   system_desktop の VM の使用量 (と、GC の後の値) を毎回記録する。アプリは rd_engine 系 (/app/usr に置いて、終わったら
   消す。~/fmrb/wt/rpg-editor/apps の rd_engine・star_well) と、同梱の小さなアプリ 1 つ (違いを見るため)。開き方の違い
   (ランチャーから・パスで) でも差が出るか
3. **漏れか育ちか**: 20 回以上で頭打ちになるか、増え続けるか。GC を強制した後の値でも増えるか
4. **原因**: 何が残っているか (Spinel のデスクトップの中の配列・ハッシュ・Window の記録・購読・アイコン・通知など)。
   ヒープの中身を数える手段があれば使い、無ければデスクトップのコードを読んで候補を絞り、1 つずつ外して測る
5. **直す**: 原因が分かり、見た目と動きを変えずに直せるなら直す。直した後に 20 回以上で一定の範囲に収まることを示す
6. sim で再現しない場合は P4-Nano で同じことを測る (P4-Nano は自由に使ってよい。鍵とパスワード (/home/asterism、
   /etc/wifi.toml、secrets) は消さない。音を出す前に tab5_audio で mute。焼くなら
   `FMRB_HW_TARGET=NARYAv4 FMRB_IMU=1 BUSID=<busid> HOST=<tab5_ip の答え> rake flash:app_sync`。MCP の flash は既定の機種が
   違うので使えない。storage の空きはほぼ無い)

## 受け入れ条件

- 回ごとの使用量の表 (直す前・後)、漏れか育ちかの判定、原因
- `rake regress` が通る。VM の使い方に効く直しなら `rake regress:run` も (基準の更新は変化を報告に書いて別コミット、
  更新するかは親が決める)

## 触ってよい範囲

- fmruby-core (develop の本体の checkout。`git status` でユーザの変更を避ける。`rake clean_all` しない)。
  sim の Modern のビルドは tools/regress/build_tree.rb の stash で借り、終わったら Retro に戻す (S0〜R1 と同じ)
- fmruby-graphics-audio は読むだけ。push しない

## 止まる条件

- 直すのに、アプリの側から見た動き (仕様) が変わるとき
- 原因が Spinel のコンパイラや picoruby・mruby の上流にあるとき (案と数で返す)
- 内蔵 RAM が増える直ししか無いとき
- 2.5 時間を超えるとき (途中までを返す)

## 決まり

- 報告は日本語の常体で doc/desktop_vm_growth/report/m1.md に置く。plan.md には触らない
- コミット: `fix(desktop): ...` など。トレーラは `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>` と
  `Claude-Session: https://claude.ai/code/session_01Ay4JVQtvCrK2E7qBG9KRWK`
- コードのコメントは英語。sim は MCP の fmrb ツールで。起こしたものは止める
- 起こしたプロセスは自分の PID だけで止める (`pgrep -x 名前 -a`。`pgrep -f`・`ps | grep` は使わない)
- 測り方の繰り返しは、変えた所が効く道具だけにする (時間も資源)
