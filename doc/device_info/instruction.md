# device_info の指示書

> 計画: plan.md。方針は 2026-12-15 ユーザ決定

## 作るもの

- fmruby-core: `main/drivers/devctl/devctl_http.c` の `/app/list` に数字を足し、端末全体を返す口を足す
  (名前は `/sys/info` を基本に、読んで決める)。数字はシリアルの周期ダンプが計算している所
  (main/app/fmrb_app_pool.c、fmrb_task の stack、`M1|`・`IRAM free:` の出し方) から取る。
  `/fs/df` が既にあるので、ストレージはそれと揃える。plan.md の候補から、取れて安いものを選ぶ
- 文書: doc/dev_remote_ctl の口の一覧と、tools/mcp の tab5_* で使えるなら説明 (使わないなら触らない)
- family-mruby-apps: `tools/fmrb_dev.rb` の `device ps` を表に (列: pid・name・state・used/peak/total・stack)、
  `device info` を足す。MCP (`tools/mcp_server.rb`) の device の ps と info も。README・SKILL・app-guide の
  評価の手順を、シリアルを読まずに済む形に直す。古いファームが数字を返さないときは、空欄で出して壊れない
- 実行環境 (Linux 版の runtime) の `ps`: 今の取り方を読み、同じ数字が取れるなら同じ形で出す。取れなければ
  report に書くだけでよい

## 作業場所

- fmruby-core: 本体の checkout (develop)
- family-mruby-apps: ユーザの checkout (~/fmrb/family-mruby-apps) は触らない。
  `git -C ~/fmrb/family-mruby-apps worktree add /home/kishima/fmrb/wt/device-info-apps -b device-info origin/main`
  で作ってそこで直す。公開リポジトリなのでコメントは ASCII、実在の IP・ホスト名を書かない

## 止まる条件

- 内蔵 RAM が増えるとき、秘密が出る形しか無いとき、見立てと違う事実が出たとき

## 確認 (時間も資源)

- fmruby-core: `rake regress` を 1 回。ESP32 のビルドはしない (親が P4-Nano で見る)
- family-mruby-apps: `rake`。`device ps`・`device info` は、古いファームの答え (今の P4-Nano のもの) を
  手で作った JSON で通すか、test で
- Linux 版 (native) で `/app/list` の答えが作れるなら 1 回

## report

report/p1.md: 出した数字と取り方・かかった時間、口の形、道具の表示、確認の結果、残件。
