# L2 の指示書: 候補の 16 gem を遅らせ、使うときに初期化する

> 計画: plan.md。前の段: report/l1.md・numbers.md

## やること

1. **遅らせる**: report/l1.md の候補 16 gem (Asterism 3・MIDI 3・ネット 5・PicoRabbit・JSON・fft・raycast・spinel-hello) を
   `lazy_init` にする (mruby の VM のアプリのビルド全部: ESP32・sim・ネイティブ版・ブラウザ版。設定の置き場は build_config /
   gembox を読んで決める)。eager の gem が lazy の gem に依存して `gems.check` が落ちるなら、その依存を報告に書いて止まる
2. **きっかけ**: X2 の const_missing (picoruby-fmrb-app の lazy_mrblib.c) を、名前 → gem の表から `mrb_gem_init_by_name()` を
   呼ぶ形に広げる。名前を分け合う gem (`Net`・`Fmrb`・`Asterism` の C と mrblib) は、その名前で要る gem を全部初期化する。
   `Fmrb::` の下の名前のように入れ子の定数は、`Fmrb` の const_missing で拾えるか読んで決める。JSON は `Object#to_json` を
   きっかけにする小さな入り口を置く (呼ばれたら JSON を初期化して本物を呼ぶ)。X2 の sprite・tilemap の irep の読み込みは
   そのまま残すか、gem の lazy に揃えるかは、量と作りの簡単さで選んで報告に書く
3. **checkpoint**: 初期化済みの記録 (`__mrbgems_lazy__`) が運ばれ、移った先でも同じ gem が初期化済みになること。
   遅らせた gem を使ったアプリ (Asterism を使うものなど) を移す試験 (`rake regress:checkpoint`)
4. **測る** (numbers.md に、L1 と同じ測り方で):
   - 最小のアプリ (L1 hello)・使わないアプリ (Kamon・MML)・使うアプリ (Asterism のアプリ・shell・system_desktop・転送・
     ストア・MIDI のアプリ・JSON を使う rd_engine の star_well) の前後
   - 端数: 使うアプリで、遅らせた形と「起動時に初期化する」形の差 (X2 と同じ分け方)
   - 初めて使うときの初期化の時間 (gem ごと、ネイティブ版の実測と P4 の見込み)
5. 動き: 使うアプリが前と同じに動くこと (ネイティブ版で起動して見る。Asterism はループバックのルータで、ネットは
   届く範囲で)。`rake regress`

## 触ってよい範囲

- fmruby-core develop の本体の checkout (`git status` でユーザの変更を避ける、`rake clean_all` しない、lib/ を直したら `rake clean`)
- family-mruby-apps の作業木は読むだけ (動かす元)。実機は使わない。push しない

## 止まる条件

- 既存のアプリの書き換えが要るとき (本数と名前を添えて)
- 名前だけでは初期化のきっかけが取れない使い方 (メソッドだけで使い始める) が、JSON のほかに見つかったとき
- checkpoint で、遅らせた gem を使ったアプリが移せなくなるとき
- 内蔵 RAM が増えるとき
- 3 時間を超えるとき

## 決まり

- 報告は日本語の常体で doc/lazy_gem_init/report/l2.md、数字は numbers.md に足す (構成・コミット・測り方を表の上に)。plan.md には触らない
- コミット: `perf(mruby): ...` など英語。トレーラは `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>` と
  `Claude-Session: https://claude.ai/code/session_01Ay4JVQtvCrK2E7qBG9KRWK`
- 文書・コミットに PC 固有の情報を書かない。起こしたプロセスは自分の PID だけで止める (`pgrep -x 名前 -a`)
- 重い回帰 (`regress:run`・`:size`・`:screens`) は L3 で親が流す。ここでは `rake regress` と `regress:checkpoint`
- 親は試験を流し直さないので、流したものと結果を正確に書く
