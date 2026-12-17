# L1 の指示書: regress:screens で Lua の案内のアプリだけが落ちる

> scroll_lab F1 で見つけた、F1 より前からある失敗 (report/f1.md)

## 背景

`rake regress:screens` が 33 passed / 5 failed。5 つは同じ 1 場面で、
`/app/lua/tour.app.lua's Window: nothing changed in [24,48,100,60]`。retro・modern・modern-480・web・native の 5 構成すべて。
display_local を F1 の前に戻したネイティブ版でも落ちたので、F1 の前からある。失敗の画面では Lua tour は開いて描かれている。

## やること

1. `ONLY=`・`SCENE=` などで絞って、この場面だけを流す (doc/regression/usage.md)。場面の中身 (何をして、どの範囲の変化を
   待つか) を tools/regress/ で読む
2. **どちらが変わったか**: アプリ (flash/app/lua/tour.app.lua) が変わって範囲 [24,48,100,60] が変わらなくなったのか、場面の
   期待が古いのか、Lua の実行 (Window の描き方・入力) が壊れたのか。git log で、場面とアプリと Lua の関わるコードの最近の
   変更を見る。いつから落ちるかは、要るなら git bisect で (sim のビルドが重いので、まずログと差分を読んで当たりを付ける)
3. **直す**: アプリか Lua の実行が壊れていたなら直す。場面の期待が古いだけなら場面を直す (どちらかは報告に理由を書く)。
   アプリの見た目・動きが変わる直しは止まって返す
4. 直した後、この場面を 5 構成で流して通ること。`rake regress` が通ること。regress:screens 全部は最後に 1 回

## 触ってよい範囲

- fmruby-core (develop の本体の checkout、`git status` でユーザの変更を避ける、`rake clean_all` しない)
- fmruby-graphics-audio は読むだけ。flash/etc/display_conf_linux.txt は触らない・コミットしない
- 実機は使わない (P4-Nano は電源を落としてある)。push しない

## 止まる条件

- 直すとアプリの見た目・動きが変わるとき、仕様を決める必要があるとき
- 原因が上流 (Lua の処理系・picoruby) にあるとき (案で返す)
- 2 時間を超えるとき (途中までを返す)

## 決まり

- 報告は日本語の常体で doc/scroll_lab/report/l1.md に置く
- コミット: `fix(lua): ...`・`test(regress): ...` など。トレーラは `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>` と
  `Claude-Session: https://claude.ai/code/session_01Ay4JVQtvCrK2E7qBG9KRWK`
- コードのコメントは英語。sim・ブラウザ版・ネイティブ版は MCP の fmrb ツールか回帰の道具で。起こしたものは止める
- 起こしたプロセスは自分の PID だけで止める (`pgrep -x 名前 -a`。`pgrep -f`・`ps | grep` は使わない)
