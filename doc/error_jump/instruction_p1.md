# P1 の指示書: エラーの Window から問題の行を開く

正は `plan.md` (決まったこと・作り・受け入れ条件)。ここには進め方だけを書く。

## 触ってよい範囲

fmruby-core の `main/app`・`main/ruby/kernel`・`main/ruby/default_app/editor*`・`components/fmrb_common/include/fmrb_app.h`・
`lib/gems/picoruby-fmrb-app`・`tools/boundary/spx_records.rb`・`sig/fmrb_app.rbs`・`tools/regress` (場面を足すとき)・`doc/error_jump`。
submodule・sdkconfig・ほかのリポジトリは触らない。

## 進め方

1. 親が書いた差分の下書きを当てる (場所は依頼の文にある)。下書きは動かしていない。読んで、誤りがあれば直す。
2. 生成物 (`rake boundary:gen` ほか) を作り直し、ネイティブ版を標準 (Spinel) と全部 mruby の両方で作る。
   デスクトップとエディタは両方のエンジンで動く形で書く。
3. 受け入れ条件 1〜5 を、ネイティブ版で台本と画面の写しで見る。試験のアプリは scratchpad に置き、リポジトリに入れない。
4. `rake regress` を流し、落ちたものだけ見る。描画の記録が変わるのは、場所のあるエラーの Window だけのはず。
   エラーの Window の場面が無ければ、ボタンのある場面を 1 つ足す。

`regress:size`・`:screens`・`:run`、sim、ESP32 のビルドは流さない (親がまとめて行う)。

## 作業場所と後片付け

- 本体の checkout で作業する (この間、親はビルドも sim も触らない)。
- ビルドは `rake native:core` と、エンジンを替えた分だけ。`build/` (ESP32) と `build-linux/` は触らない。
- 自分が起こしたネイティブ版は落とす。試験のアプリと画面の写しは作業用の一時領域に置く。
- 目安は 60 分。超えそうなら、そこまでを report に書いて返す。

## 止まる条件

- 見立て (plan・この指示書) と食い違う事実が出たとき。
- ユーザの作業 (目や耳での確認、実機) が要るとき。
- 既存のアプリがそのまま動かなくなる変更が要るとき (`FmrbApp.last_error` は項目を足すだけにする)。

- 仕様 (plan の「決まったこと」) を変えないと直せないとき。
- 範囲の外の変更が要るとき。
- カーネルかデスクトップのスタックや VM プールが足りなくなる兆しが出たとき。

止まったら report に状況を書いて返す。

## report (`report/p1.md`) に書くこと

受け入れ条件ごとの結果 (何を見て判定したか)、下書きから直した点、見立てと違った点、撤回した仮説、
デスクトップとエディタの VM プールの変化 (分かる範囲)、残件。コミットはしない (親が検収してから)。
