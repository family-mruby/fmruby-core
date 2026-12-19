# D1 の指示書: system_desktop.app.rb を分ける

> 計画: plan.md

## やること

plan.md の方針どおり、system_desktop.app.rb を受け持ちごとに system_desktop/ の下へ分ける。動きは変えない。
各ファイルの頭に、受け持ちを 1〜2 行の英語のコメントで書く。

## 確認

1. `rake regress` (直しのたびはこれだけ)
2. 最後に `rake regress:run` と `rake regress:screens` を 1 回ずつ。落ちたものだけ見る

## 触ってよい範囲・止まる条件・決まり

- fmruby-core の本体の checkout (develop)。触るのは main/ruby/kernel/system_desktop.app.rb と system_desktop/ の下、
  それとビルドの読み込みの一覧 (要るなら)。*_combined.rb は生成物なので手で直さない
- `rake clean_all` しない。lib/ は触らない見込み (触ったら `rake clean`)。実機は使わない (ユーザは外出中で、ボードは電源を落としてある)。push しない
- 止まる条件: 動きが変わる直しが要るとき、ivar の並びを変えないと分けられないとき、VM の量が KB 単位で増えるとき、2 時間を超えるとき
- 報告は doc/desktop_split/report/d1.md (分けたファイルと行数・受け持ち・試験・数字・launcher.rb の見立て・残り)。
  コミットは英語の `refactor(desktop): ...`、トレーラは scrollbar_style の s1 の指示書と同じ
