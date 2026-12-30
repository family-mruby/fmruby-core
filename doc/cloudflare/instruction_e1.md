# E1: fiber の移植層と、Node.js での最初の画面

計画は [plan.md](plan.md)。先に `doc/wasm/guide_freertos_port.md`・`doc/wasm/guide_integration.md`・
`wasm/CMakeLists.txt`・`hosted/hosted.cmake`・`hosted/port/port.c`・`rakelib/wasm.rake` を読む。

## 答えを出す問い

スレッドなし・wasm のメモリ 100 MB 以内で、Family mruby のデスクトップの最初の画面が Node.js で出るか。
出るなら、wasm の大きさ (gzip) と CPU 時間はどれだけか。

## 段

順に進め、段ごとにコミットする。

### T1. fiber の移植層と PoC

- `hosted/port/port_fiber.c` を足す。`port.c` は変えない (pthread に依存しない所の共通化も今はしない)。
  Emscripten の `emscripten_fiber_t` (Asyncify) を使い、`-pthread` を付けずにビルドする。
- 切り替わる場所と順、tick の追いつき、critical の数え方、TLS の削除のコールバック、poll / delete の hook、
  `xPortHostedTaskMayBlock` は `port.c` と同じ意味にする。
- スタック: C のスタックは要求の大きさ (下限は今と同じ)、Asyncify のスタックは別に取る。
  あふれを検出できるようにする (番兵の値など)。使った最大を測って大きさを決める。
- 待ち: idle は時計を見て回らない。全タスクが待ちなら、スケジューラの外へ戻り、次に起きるまでの ms を返す。
  `pump()` のような 1 つの入口を JavaScript が呼び、戻り値の時間か入力の到着の後にまた呼ぶ形にする。
  1 回の `pump()` が長くなりすぎないよう、上限の時間でも戻れるようにする。
- 自分を消すタスク・ほかのタスクに消されるタスクの後始末 (動いている fiber のスタックを解放しない)。
- `wasm/poc/poc_main.c` を edge でも通す。スレッドの pool が前提の項目は、同じ数のタスクを作って消す試験として通す。

### T2. libmruby とファームウェア

- `lib/upstream/family_mruby_wasm.rb` をもとに、edge 用の build config を別の名前・別のフォルダで作る。
  ABI に効く定義は CMake 側と揃える。
- `hosted/hosted.cmake` に edge を足し、`edge/` (CMakeLists.txt と backend) と `rakelib/edge.rake` を作る。
  使える所は `wasm/backend/` のファイルをそのまま使い、写しを作らない。
- 省いてよい物は plan.md の 5 章。スイッチで外せる物は外す。外すために共通の所へ `#ifdef` を散らさない。
  外せない物は小さな stub を `edge/` に置く。
- pthread・`emscripten_thread_sleep`・`Atomics`・別スレッドを待って回る所を洗い出し、report に一覧で書く。
- Node.js では NODERAWFS で `flash/` を読む形でよい。

### T3. 最初の画面と計測

- `wasm/tools/framedump.js`・`drive.js` に当たる道具を edge 用に作る (使い回せるなら引数で分ける)。
- 測る物:
  1. デスクトップの画面の PNG (アイコン・メニュー・時計が出ている)
  2. 線形メモリの大きさ (起動直後・アプリを 2 つ開いた後)、`-sMAXIMUM_MEMORY` を 100 MB にして動くこと
  3. wasm の大きさ (そのまま・gzip)。`-O2` と `-Oz`、Asyncify の対象を絞ったときの違い
  4. 起動から画面までの CPU 時間と、何もしないとき・アプリの操作中の 1 秒あたりの CPU 時間。
     今のブラウザ版の Node.js のビルド (`rake wasm:core`) と同じ PC で並べる
  5. タスクの切り替え 1 回の時間
  6. クリックと文字の入力でエディタかシェルが動くこと (`drive.js` と同じ操作)
- mruby の例外を通る操作 (シェルで例外を起こす、アプリが落ちて回収される) を 1 つずつ動かす。
- 時計が止まる環境のまね: `pump()` の間 `Date.now()` を固定する Node.js の試験で、最初の画面が出て、固まらないこと。

## 触ってよい範囲

この worktree の中だけ。足すのは `edge/`・`hosted/port/`・`rakelib/edge.rake`・`lib/upstream/`・`doc/cloudflare/`。
`hosted/hosted.cmake` と共通のソースの変更は、既存の 3 つのビルド (ESP32・sim・ブラウザ・ネイティブ) の
コンパイル結果を変えない形に限る。変えた共通のファイルは report に理由と並べて書く。
`sdkconfig*` と submodule の中は変えない (`rake setup` が当てる patch は別)。

## 受け入れ条件

1. PoC が 5 回続けて全部合格する (時計を固定する試験を含む)。
2. `node` で、スレッドなし・`MAXIMUM_MEMORY` 100 MB のファームウェアが、デスクトップの最初の画面の PNG を出す。
3. クリックでアプリが開き、文字を入力できる。
4. T3 の計測がすべて report にある (悪い値もそのまま書く)。
5. ブラウザ版の `rake wasm:poc` が 1 回合格し、`rake wasm:core` がビルドできる。`rake regress` が合格する (最後に 1 回)。
   `rake regress` は共通のソースを変えなかったら流さなくてよい。
6. `ruby tools/wording_check.rb` が 0 件。

## 止まる条件

- Asyncify と mruby の例外の組み合わせなど、方式そのものが成り立たないと分かったとき。別の方式へ勝手に替えず、
  再現の最小のコードと、考えられる方式を report に書いて返す。
- 既存のビルドの動きを変えないと進めないとき。
- sudo など、ユーザの作業が要るとき。
- 1 つの問題に 1 時間を超えて進まないとき。分かった所まで書いて返す。

## 作業の決まり

- コミットはこのブランチへ。push しない。件名は英語で `<種類>(<場所>): <要約>`、コメントは英語、絵文字なし。
- 文書・コミットに手元のパス・IP・ホスト名・メールアドレスを書かない。
- 時間のかかるビルドは並列で (`JOBS=16` ほど)。同じ確認を繰り返さない。
- 終わったら `edge` のビルドは残し (E2 で使う)、比べるために作ったほかのビルドは消す。
- report は `doc/cloudflare/report/e1.md`。計測値、見立てと違った点、撤回した仮説、省いた物、残件を書く。
