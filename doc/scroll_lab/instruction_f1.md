# F1 の指示書: 表示の側が present で合成する・ブラウザ版の待ちの遅れ

> 計画: plan.md。前の段: report/s0.md・s1.md。段の名前は、チップの S3 と紛れないよう直しの段を F で始める

## 決まったこと (ユーザ、2026-12-17)

- **うなりの直し**: 表示の側 (graphics-audio と display_local) を「present が来たら合成する」形にする。通信プロトコルは
  変えない。present をしないアプリや、present の来ない間の画面 (デスクトップの時計・カーソルなど) のために、来なければ
  一定の時間で合成する控えを残す
- **ブラウザ版の待ちの遅れ**: wasm の port の idle で、次の待ちが切れる時刻の手前 (数 ms) だけ眠らずに時計を見る。それ
  以外は今どおり眠る

## やること

1. **graphics-audio** (fmruby-graphics-audio、sim と S3 の WROVER の両方に効く main loop): 合成の拍を「自分の 33ms の時計」
   から「present の到着」へ変える。来なければ今の 33ms で合成する (控え)。1 回の合成に present が 2 つ入る・0 になる、を
   起こさない。present が 33ms より短い間隔で来るときの扱い (間引き・最短の間隔) を決めて書く。WROVER の NTSC (60Hz) への
   出し方と、音の処理の拍を壊さない
2. **display_local** (fmruby-core、P4 の実機とネイティブ版): 今の門 (前の合成から 33ms、ms の tick、5ms ごとに見る) を、
   present の到着で合成する形にする (控えは同じ考え)。S1 で足した `shown:` の行はそのまま使う
3. **wasm の idle** (fmruby-core の wasm の port): 次に起きるべき時刻が近い (例: 3ms 以内) ときだけ、眠らずに時計を見て
   tick を進める。手前の幅は測って決める。何もしていない時の CPU の使い方が今と変わらないこと
4. **確かめ**: scroll_lab の S1 と同じ並び (full・edge・ring、目標 33・40・50ms) で、直す前 (S1 の表) と後を並べる
   - sim Retro・Modern: `tools/scroll_probe.rb` で still・skip・torn。**33ms で still・skip がほぼ 0**。40・50ms は周期の比どおり
     (これは正しい形)
   - ネイティブ版: `shown:` の行で、1 回の合成に present が 1 つずつ。edge・ring でも分かれ・まとまりが出ない
   - ブラウザ版: late の 95% が 2ms 以下を目安に。何もしていない時の CPU (ページの Performance か、tick の回数) を前後で
   - アプリ全体が壊れていないこと: `rake regress`、変更が描画に効くので `rake regress:screens` を 1 回
   - 内蔵 RAM: display_local は P4 に入るので `rake regress:size` (P4) で増えていないこと。graphics-audio は WROVER の
     ビルドが通ること (`rake build:esp32` を graphics-audio で。焼かない)
5. 実機 (P4-Nano・S3) での確かめは S2 として後で (ユーザが目で見るため)。この段では焼かない

## 触ってよい範囲

- fmruby-graphics-audio: main loop と、合成の拍に関わる所。develop にコミット (`fix(display): ...` など、件名の決まりは
  同じ)。flash/etc/display_conf_linux.txt の差分と flash/home/ は触らない・コミットしない
- fmruby-core: display_local、wasm の port の idle、scroll_lab (足す計測)。develop にコミット
- 両方とも本体の checkout。作業の前に `git status`、ユーザの変更を避ける。`rake clean_all` しない (ESP32 のビルドで要ると
  出たら、その理由を書いて止まる)
- 通信プロトコル (fmrb_wire) は変えない。push しない。実機は使わない

## 止まる条件

- 通信プロトコルを変えないと作れないと分かったとき
- 音の拍や NTSC の出し方を変える必要が出たとき
- 内蔵 RAM が増えるとき
- present をしないアプリ・デスクトップの画面の出方が変わる (遅れる・止まる) と分かったとき
- 3 時間を超えるとき (途中までを返す)

## 決まり

- 報告は日本語の常体で doc/scroll_lab/report/f1.md に置く。plan.md には触らない
- コミットのトレーラ: `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>` と
  `Claude-Session: https://claude.ai/code/session_01Ay4JVQtvCrK2E7qBG9KRWK`
- コードのコメントは英語。sim・ブラウザ版・ネイティブ版は MCP の fmrb ツールで。起こしたものは止める
- 起こしたプロセスは自分の PID だけで止める (`pgrep -x 名前 -a`。`pgrep -f`・`ps | grep` は使わない)
