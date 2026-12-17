# R2 の指示書: P4-Nano だけに残る 1 マスごとのつまずき

> 計画: plan.md。前の段: report/r1.md

## 背景

rd_engine 1.3.2 (R1、マスの終わりのフレームでも present する) の後、ユーザの目で (2026-12-17):
- ブラウザ版: ほぼ問題なくなった
- **P4-Nano: 1 マスごとに少しつまずく感じが残る**

P4-Nano には rd_engine 1.3.2 と star_well を /app/usr に送ってある (ファームは F1 の入った develop)。P4 の表示の側は
ネイティブ版・ブラウザ版と同じ display_local (PPA)。違いは CPU の速さと、PPA・パネルへの出し方。PC ではアプリの仕事が
中央値 0.5ms・最大 6ms だったが、ESP32-P4 の mruby/Spinel ではずっと重い見込み。マスの境目のフレーム (1 歩の終わりの判定・
人の動き・出入口や出会いの確かめ・入ってくる列の描き足し・viewport の折り返し) が 34ms を超えている、が第一の見立て。

## やること

1. **P4-Nano で測る**
   - シリアル: MCP の serial_start (`port: "usbhost:<busid>"`。P4-Nano は USB ホスト PC にローカルで挿してある)、serial_log で読む
   - 操作: MCP の tab5_app (`board: "naryav4"`) で /app/usr/star_well/star_well.app.rb を起動。タイトルから村まで進め、
     tools/fmrb_rd_input.rb の `keydown right sleep 5000 keyup right` などで押し続けて歩かせる (MCP の tab5_input が keydown を
     渡せるならそれで)
   - アプリの側: R1 と同じ一時の計装 (フレームごとの時刻・仕事の時間 (できれば区間ごと: walk・people・world の確かめ・
     描画・present)・待ち・位置・マスの境目か) を rd_engine に入れ、tab5_fs で送る。ログはシリアルへ (量が多すぎるなら
     マスの境目の前後だけ)。計装はコミットしない。終わったら 1.3.2 の元のファイルを送り直す
   - 表示の側: display_local の `shown:` の行 (F1 で足した、5 秒ごと) と `frame:`・`render:` の行。足りなければ一時の計装
     (ファームを焼き直すなら app_sync。`FMRB_HW_TARGET=NARYAv4 FMRB_IMU=1 BUSID=<busid> HOST=<tab5_ip の答え> rake flash:app_sync`
     ── MCP の flash は既定の機種が違うので使えない。計装はコミットしない。終わったら develop のファームを焼き戻す)
2. **見立て**: マスの境目のフレームで何が何 ms かかっているか、画面に出た絵の間隔がどう伸びているかを数で示す
3. **直す**: rd_engine の中で、見た目と遊び方 (歩く速さ・操作) を変えずに直せるなら直す (apps の worktree、`rd_engine: ...`、
   版は 1.3.3)。例: マスの境目の重い確かめを次のフレームへ回す・描き足しを数フレームに分ける・使い回せる物を作り直さない。
   P4-Nano に送って前後を測る。core・display_local の直しが要るなら案と数で止まって返す

## 受け入れ条件

- P4-Nano で、マスの境目の前後のフレームの記録 (仕事の内訳・間隔) と、表示の側の数
- 原因を数で言えること
- 直した場合は P4-Nano での前後の表。apps の worktree の `rake rpg_editor` が通る

## 触ってよい範囲

- P4-Nano は自由に使ってよい (消す・送る・焼くは聞かずに)。**鍵とパスワード (/home/asterism、/etc/wifi.toml、secrets) は
  消さない**。音が出る前に tab5_audio で mute にする
- ~/fmrb/wt/rpg-editor (dev/rpg-editor): rd_engine の計装 (コミットしない) と直し。~/fmrb/family-mruby-apps は触らない
- fmruby-core: 一時の計装だけ (コミットしない)。報告を doc/scroll_lab/report/r2.md に置いてコミット (develop)。
  `rake clean_all` はしない。ESP32 の build/ は今 NARYAv4 で作ってある
- push しない

## 止まる条件

- 直すのに core・display_local・Spinel の変更が要るとき (案と数で返す)
- 歩く速さ・操作が変わる直ししか無いとき
- P4-Nano が応答しなくなり、board_power でも戻らないとき
- 2.5 時間を超えるとき (途中までを返す)

## 決まり

- 報告は日本語の常体。plan.md には触らない
- コミットのトレーラ: `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>` と
  `Claude-Session: https://claude.ai/code/session_01Ay4JVQtvCrK2E7qBG9KRWK`
- コードのコメントは英語。起こしたプロセスは自分の PID だけで止める (`pgrep -x 名前 -a`。`pgrep -f`・`ps | grep` は使わない)
- 終わりに、P4-Nano には直した (か 1.3.2 の) rd_engine を置き、develop のファームの状態で返す
