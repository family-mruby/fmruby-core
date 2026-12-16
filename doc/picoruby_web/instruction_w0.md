# W0 の指示書: 下見 (中身を mruby で流す・canvas の速さ)

> 計画: plan.md。この段は測るだけで、リポジトリのファイルを変えない。

## やること

### 1. エディタの中身の試験を、手元の mruby で流す

- 対象: family-mruby-apps の tools/rpg_editor の lib/ (作業木 ~/fmrb/wt/rpg-editor、ブランチ dev/rpg-editor)。
  試験は test/run.rb (`rake rpg_editor`)
- mruby は fmruby-core の PicoRuby の木にある mruby (components/picoruby-esp32/picoruby/mrbgems/picoruby-mruby/lib/mruby)
  を、**木の外に写して**ホスト用に作る。gem は picoruby.wasm と同じ組み合わせ (build_config/picoruby-wasm.rb を読む) に、
  plan.md の「CRuby に寄せた gem の組み合わせ」(Struct・Set・strftime・Digest 相当・mruby-regexp) を足したもの
- Prism は無いので、Prism を使わない部分 (または Prism の結果を CRuby で作って JSON などで渡す形) で、どこまで通るかを見る。
  やり方は読んで決める。目的は「Prism 以外で落ちる所の一覧」を作ること
- 出すもの: 落ちた所の一覧 (ファイル・行・何が足りないか・直し方: gem を足す / 差し替え / 中身の書き方を寄せる)、
  通った割合

### 2. canvas に地図を描く速さ

- picoruby.wasm (Funicular 入り) をブラウザで動かし、RPG の地図 1 枚 (rpg_demo の field、48x40 マス程度、タイルの絵は
  焼いた .rdb か PNG から) を canvas に描く時間を測る:
  - a. 1 マスごとに Ruby から JS の `drawImage` を呼ぶ
  - b. Ruby で描く命令を溜め、JS へ 1 回で渡して JS の側で描く
- 速さの物差し: 地図 1 枚を描き直す時間 (ms)、10 回の中央値。ヘッドレスの Chromium でよい
- picoruby.wasm は emsdk で作る (`source ~/emsdk/emsdk_env.sh`)。作るのは木の外の写しで
- 出すもの: a と b の時間、比べた結果、作り方の要点

## 触ってよい範囲

- **リポジトリのファイルは変えない** (fmruby-core・PicoRuby の木・family-mruby-apps・作業木)。ビルドも木の外の写しで行い、
  木の中に生成物・シンボリックリンクを作らない
- 一時の置き場は ~/.claude/jobs/287b3437/tmp/w0/ の下。終わったら要らないものを消す (大きいビルドは消す)
- 端末・sim は使わない

## 止まる条件

- 30 分を超えて 1 の mruby のビルドが通らないとき (何が足りないかを書いて返す)
- 2 で picoruby.wasm が作れないとき (同じ)

## 決まり

- 報告は日本語の常体で、本文として返す (ファイルに書かない)
- 起こしたプロセスは自分の PID だけで止める。PID は名前で正確に探し (`pgrep -x ... -a` の行から選ぶ)、`pgrep -f` や
  `ps | grep` のような、自分のシェルの命令行にも当たる形で探さない
- 外のサイトから取るのは、PicoRuby・Funicular の公開のソースと emsdk の範囲だけ。手元の値を外に送らない
