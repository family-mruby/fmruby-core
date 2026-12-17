# E1 の指示書: あふれを特定して直す

> 計画: plan.md

## やること

1. **再現**: ネイティブ版 (native_up) でエディタを開き、native_input で `text "line N: ..."` (60 文字ほど) と Enter を 20〜30 回。
   落ちる行数と、落ちたときの backtrace を記録する。sim (Modern・Retro) でも同じ手順で落ちるか
2. **特定**: AddressSanitizer か、それに近い手段 (ネイティブ版を ASan つきで作れるならそれ。無理なら、fmrb_mem の管理の
   領域の前後に見張りの値を置く一時の計装、gdb の watchpoint) で、管理のリストを上書きする書き込みを捕まえる。
   どのバッファ (エディタの行・表示の行・undo・型支援・漢字・描画の命令…) に、どの関数が、何バイト超えて書くかまで
3. **直す**: あふれの元を直す (大きさの確かめ・バッファの大きさ・長さの計算)。動きが変わる直し (行の長さを制限するなど) は
   止まって返す。似た書き方の所が他にもあれば、その一覧を報告に書く (直すのは同じ原因の所だけ)
4. **確かめ**: 同じ手順と、もっと長い行 (200 文字)・多い行 (100 行) で、ネイティブ版・sim で落ちないこと。`rake regress`、
   `rake regress:screens` を 1 回。内蔵 RAM に効くなら `rake regress:size`

## 触ってよい範囲

- fmruby-core (develop の本体の checkout、`git status` でユーザの変更を避ける、`rake clean_all` しない)。一時の計装は
  コミットしない
- 実機は使わない (P4-Nano は電源を落としてある)。push しない

## 止まる条件

- 直すとエディタの動き (仕様) が変わるとき
- 原因が上流 (picoruby・mruby・Spinel) にあるとき (案と再現の手順で返す)
- 内蔵 RAM が増える直ししか無いとき
- 2.5 時間を超えるとき (途中までを返す)

## 決まり

- 報告は日本語の常体で doc/editor_overflow/report/e1.md。plan.md には触らない
- コミット: `fix(editor): ...` など。トレーラは `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>` と
  `Claude-Session: https://claude.ai/code/session_01Ay4JVQtvCrK2E7qBG9KRWK`
- コードのコメントは英語。文書・コミットに IP・busid・ホスト名など実在の値を書かない
- 起こしたプロセスは自分の PID だけで止める (`pgrep -x 名前 -a`。`pgrep -f`・`ps | grep` は使わない)
