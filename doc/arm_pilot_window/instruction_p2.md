# 指示: 全画面から離れるときの止まり方と、ストア用への移動 (P2)

> 2026-12-28 | 計画は plan.md の 3 と 4。sim と代役だけ。実機・実物は使わない

先に読む: plan.md、report/p1.md、instruction_p1.md (範囲と決まりは同じ)。family-mruby-apps の README と、スキル `.claude/skills/fmrb-app/`。

## 1. 全画面から離れるとき

- 今は `park_fullscreen` が先に `suspend_app` でタスクを止めるので、`on_blur` が処理されない。止める前に `on_blur` を送り、処理が終わったら止める。終わりの合図が来なくても、100 ms までで止める。
- 終わったことをどう知るかは、コードを読んで選ぶ (返事のメッセージ、キューの空き、など)。理由を report に書く。カーネルの tick やメッセージの処理を待たせない。
- 待っている間に次の事が起きても壊れないこと: もう一度 Ctrl+Tab、そのアプリが終わる・落ちる、別のアプリの起動、全画面の入れ子、単独で動かす構成 (`keys_park`)。
- 待っている間に、裏へ回るアプリの描いた絵が、切り替わった画面の上に出ないこと。
- 全画面のアプリが上に来て、下の Window のアプリが止められる道 (`enter_fullscreen`) も同じ問題があるかを見る。同じ仕組みで直せるなら直し、直せないなら report に書く。
- mruby と Spinel のアプリで同じに動くこと。ほかの言語のアプリは、今のまますぐ止める。
- 試験: 全画面から離れて止まるまでの時間 (10 回、最悪)、画面が切り替わるまでの時間を直す前と比べる (同じ sim、10 回ずつ)、`on_blur` で固まるアプリ、上の「次の事」の各 1 回。

## 2. ストア用への移動

- family-mruby-apps の `dev/games` の先端から、ブランチ `app/arm-pilot` を worktree で作る (場所は渡された所。元の checkout には触らない)。
- `apps/arm_pilot/` に、本体・分けたファイル・説明の絵・`.app.toml` を置く。`app_env` は `["modern"]`、`app_min_os` は次の版 (3.8.1)、分類は tool。説明に、Asterism の `examples/arm` が要ることを書く (日本語と英語)。
- 置き場所を決め打ちしない (`FmrbApp.app_dir`)。ホストの試験も一緒に移す (ほかのアプリの置き方に合わせる)。
- `rake validate` を通す。登録の一覧 (registry) は更新しない (公開のときに行う)。
- fmruby-core の `flash/app/test/arm_pilot*` と `doc/arm_motion/arm_pilot_test.rb` を消し、今も使う文書の場所の書き方を直す (終わった report は直さない)。
- sim の `/app/usr/arm_pilot` に置いて起動し、Window・全画面・操作・停止を 1 回ずつ見る。sim に置いた物は最後に消す。
- コミットの末尾は、このリポジトリだけ `Co-Authored-By: Claude Code <noreply@anthropic.com>` の 1 行。モデルの名前とセッションの URL は書かない。

## 確認

`rake regress`、`rake regress:size` (S3・P4、基準は更新しない)、エディタの起動と 1 打鍵と全画面の出入り。全部で 60 分ほどを目安にする。Modern と Retro の両方で 1 を見る。

## 止まる条件

内蔵 RAM が増える、100 ms で収まらない、今の全画面のアプリの見え方が変わる、アプリの移動に OS の別の変更が要る。

## report/p2.md

選んだ方法と理由、測った値 (悪い値も)、見立てと違った点、残件。
