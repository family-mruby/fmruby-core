# S1 の指示書: 画面に出た絵を数える・うなりの確かめ・型をそろえる

> 計画: plan.md。前の段: report/s0.md

## やること (順に)

1. **画面の読み手を道具にする**: S0 の使い捨ての読み手 (/tmp/scroll_probe/shm_probe.py・sum.sh) を tools/ の道具にする
   (言語は CLAUDE.md の決まり: 標準ライブラリで済むなら Ruby)。sim の共有メモリの絵を見回り、出た絵ごとの動いた画素を数え、
   要約の行に shown・still (0 画素)・skip (2 画素以上) を足せるようにする。1 回を 30 秒にするか回数を増やし、うなりの区間が
   入るようにする
2. **late を足す**: アプリが頼んだ待ちと実際の間隔の差を要約に足す。待ちの ms の切り捨てを直す (アプリの側)
3. **うなりの確かめ**: 目標の間隔を 16・33・40・50ms に変え、sim で still・skip の出方が見立てどおり変わるかを見る。
   さらに、アプリのフレームを graphics-audio の合成の拍に合わせた場合 (既にある present の戻り・待ちの口で合わせられるなら
   それで。無ければ、合わせる口の案を書くだけ) に still・skip が消えるかを確かめる。**直しの実装はしない** (アプリの拍の
   決め方は全部のアプリに効く土台の変更なので、ユーザが決める)。案と数を報告に書く
4. **型をそろえる**: 今の RPG の描き方 (TileRing・canvas viewport) と、端だけ描き足す型を足す。文字の行・絵の一覧・GC の重さ・
   640x360 は後でよい
5. **ブラウザ版の待ちの遅れ**: wasm の tick の進み方 (port_clock_wasm.c ほか) を読み、ブラウザ版の 95% 44ms の元を特定する。
   直しが小さく、ほかの環境に効かず、見た目以外の動きを変えないなら直してよい。そうでなければ案を書く
6. **画面に出した時刻**: ネイティブ版 (display_local) とブラウザ版 (main.js) に、出した絵の時刻を数える口を足す。**ログの行を
   足すだけ**で、動きは変えない。リンクのプロトコルは変えない

## 受け入れ条件

- sim で、目標の間隔ごとの still・skip の表 (各 2 回以上)。拍を合わせた場合の数 (できた場合) か、合わせる口の案
- ブラウザ版の待ちの遅れの元 (と、直したなら前後の数)
- 型ごとの要約 (sim Retro・Modern・ネイティブ版・ブラウザ版)
- `rake regress` が通る

## 触ってよい範囲

- fmruby-core: app/test/scroll_lab、tools/ の画面の読み手、wasm の tick (5 の条件のとき)、ネイティブ版の display_local と
  wasm/web/main.js のログの行 (6)。develop の本体の checkout、`git status` でユーザの変更を避ける。`rake clean_all` しない
- fmruby-graphics-audio: 読むだけ。graphics-audio の側にログの行を足す必要が出たら止まって返す。
  flash/etc/display_conf_linux.txt の差分 (起動のときに graphics-audio が自分で書く) は触らない・コミットしない
- 実機は使わない。push しない。コミットは develop (`feat(scroll_lab): ...`・`docs(scroll_lab): ...`・`perf(wasm): ...`)

## 止まる条件

- 拍の合わせ方を全部のアプリに入れる (土台を変える) 必要が出たとき (案と数で返す)
- リンクのプロトコルや描画の経路を変える必要が出たとき
- 内蔵 RAM が増える変更が要るとき
- 3 時間を超えるとき (途中までを返す)

## 決まり

- 報告は日本語の常体で doc/scroll_lab/report/s1.md に置く。plan.md には触らない
- コミットのトレーラ: `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>` と
  `Claude-Session: https://claude.ai/code/session_01Ay4JVQtvCrK2E7qBG9KRWK`
- sim・ブラウザ版・ネイティブ版は MCP の fmrb ツールで。起こしたものは止める
- 起こしたプロセスは自分の PID だけで止める (`pgrep -x 名前 -a`。`pgrep -f`・`ps | grep` は使わない)
