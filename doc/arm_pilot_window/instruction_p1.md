# 指示: 操作先が変わった知らせと、Window の arm_pilot (P1)

> 2026-12-28 | 計画は plan.md。代役 (シミュレーション) だけ。実機・実物は使わない

先に読む: plan.md、上のリポジトリの doc/agent_workflow.md、CLAUDE.md、../arm_motion/plan.md と report/m1.md・m4.md、`flash/app/test/arm_pilot.app.rb`、../arm_motion/arm_pilot_test.rb。アプリの書き方はスキル fmrb-app-new、sim の操作はスキル sim-verify。

## 1. 操作先が変わった知らせ (先に作り、1 つのコミットにする)

- 送る所: `main/ruby/kernel/fmrb_kernel/app_lifecycle.rb` の `tick_focus_notify`。デスクトップへの今の知らせは変えない。前の操作先と新しい操作先に送る。
  - 相手のキューが満杯のとき、`on_blur` を失わないこと (今のデスクトップ向けと同じく、次の tick でもう一度)。待たされてカーネルが止まらないこと。満杯のままの相手 1 つのために、デスクトップへの知らせが遅れないこと。
  - 終わったアプリ・デスクトップ・同じ番号で新しく始まったアプリに、間違って送らない。
- 受ける所: mruby の土台 (`lib/gems/picoruby-fmrb-app/mrblib/fmrb-app-common.rb` と、そこへ渡す C) と Spinel の土台 (`main/ruby/spinel/fmrb_app_base_spinel.rb`)。どちらも `on_focus`・`on_blur` を呼ぶ。既定は何もしない。
- Ruby 以外の言語のアプリに、知らない命令として届いて困らないかをコードで見る。困るなら送らない。
- `sig/fmrb_app.rbs` に説明を足す (日本語と英語、1 行目の長さの決まりは sig/README.md)。ヘルプの生成物が追跡されていれば作り直す。
- 起動したとき、最初の `on_focus` が来るかどうかを決めて説明に書く。

## 2. arm_pilot

- plan.md の 2 のとおり。部品は `FmrbUI` を使い、要る物が無ければアプリの中に書く (土台に足さない)。
- 図は、変わった所だけを描く。手先が動いている間も、jog の送りが遅れないこと (今の 20 ms の更新と、100 ms の描画の分け方を守る)。
- 机の上の物は `arm/motion` の `scene` で得る。毎回は聞かない。
- 長くなるので、分けられるならファイルを分ける (既にある、フォルダのアプリの形に合わせる)。`.app.toml` の大きさ・`resizable`・全画面の高解像度も合わせる。
- 言語の切り替えは、既にあるアプリのやり方に合わせる。
- `arm_pilot_test.rb` を今の形に合わせて直す。

## 3. 確認

- 受け入れ条件 1〜6 を、sim の Modern で。代役は asterism の `examples/arm/sim.sh start --no-view --plan` (端末の sim を**先に**起動する。ポートが同じため)。止まるまでの時間は、手先の位置の記録から測る (3 通りの移り方を各 5 回、最悪の値を書く)。
- Retro の sim では、起動・手先の操作・受け入れ条件 2 を 1 回ずつ。
- 画面の写しを report のために撮る。ファイルは一時領域に置き、リポジトリに入れない。場所を最後の返事に書く。
- 重い道具は最後に 1 回: `rake regress`、`rake regress:size` (S3 と P4)、`rake regress:run`。`regress:screens` は、土台の変更が効くエディタの起動と 1 打鍵の分だけでよければその分だけ。基準は更新しない (増えた分を report に書く)。
- 確認は全部で 60 分ほどを目安にする。

## 範囲と決まり

- 触ってよい: 上に名前の出た物、試験、doc/arm_pilot_window/ (plan.md と指示書は除く)、`rake docs:index` の生成物。asterism は触らない。
- `.env`・sdkconfig・submodule は触らない。ターゲットは環境変数で渡す。既にある ` m` の submodule と `dependencies.tab5.lock` はコミットしない。
- ブランチは今のまま (`feature/arm-motion`)。コミットは意味ごとに分け、push しない。件名と本文は CLAUDE.md の規約。末尾は
  `Co-Authored-By: Claude Opus 5.6 <noreply@anthropic.com>` と `Claude-Session: https://claude.ai/code/session_01Ay4JVQTNZBgB5esMjxJozW`。
- 公開のリポジトリなので、IP・ノード名・手元のパスを書かない。コードのコメントは英語。
- 終わったら、自分が起動した sim・代役・画面を閉じ、sim のビルドを `.env` のターゲットで作り直しておく。

## 止まる条件

今のアプリの動きが変わる、内蔵 RAM が増える、アームの側を変えないとできない、キーの割り当てを変える必要がある、ユーザの作業が要る。状況を report/p1.md に書いて返す。

## report/p1.md

作った物、測った値 (悪い値も)、見立てと違った点、残件。
