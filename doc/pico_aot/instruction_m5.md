# mruby-pico-aot 独立したリポジトリにする 指示書

> 状態: 進行中 | 更新: 2026-12-23 | gem を MIT の独立したリポジトリに切り出し、fmruby-core は submodule で参照する

## 目的

`lib/gems/mruby-pico-aot/` を、Family mruby を知らない人が使える独立したリポジトリにする。fmruby-core は版を固定して
参照し、写しを持たない。機能・最適化は変えない (改善は後。plan.md「区切りまでの順」)。

## ユーザの決定 (2026-12-23)

- ライセンスは MIT。履歴は引き継がず、公開のときは 1 コミットにする。
- 手元で完成させ、ユーザが中身を見てから GitHub に公開で作る。**サブは GitHub に何も作らない・push しない。**

## 段 1: 新しいリポジトリ (場所は親が伝える)

1. 今の gem の追跡ファイルを写し、`git init` (ブランチ main) してコミットする。途中のコミットは何個でもよい (公開前に 1 つにする)。
2. 足す物:
   - `LICENSE` (MIT)、`README.md` (英語が正)、`README.ja.md`。
   - `doc/language.md` (英語): 使える型と書き方、断られる物、mruby と動きが違う所。元は doc/pico_aot/language.md。
   - `ports/esp32/`: 今 `main/app/fmrb_app_native.c` にある、機械語の番地の読み替えとキャッシュの手順
     (`code_runs_at`・`code_ready`・`CODE_LINE`) と、PSRAM から取る割り当て。FreeRTOS のスタックの監視点や
     強制終了など、Family mruby の都合の物は移さない。
   - ソースの一覧を 1 か所に持つ CMake の断片 (`paot_sources.cmake` など)。fmruby-core の `main/CMakeLists.txt` は
     ファイル名を並べる代わりにこれを読む。コンパイルの指定 (paot_emit.c を入れない、など) は今と同じに保つ。
   - `examples/esp32/`: Family mruby なしの最小の見本。素の ESP-IDF v5.5 と PicoRuby (mruby の VM) で、`.rb` を 1 つ
     埋め込み、注釈の付いたメソッドを mruby と機械語で動かして、時間と結果の一致をシリアルに出す。画面・ファイル・ほかの
     OS の機能は使わない。PSRAM が要る。対象は ESP32-S3 と ESP32-P4。
   - Prism に割り当てを差し込む小さな patch が要るなら、同梱して README に理由と当て方を書く。
   - PC の試験を回す GitHub Actions (軽い物 1 つ)。Docker のイメージが要る試験は、無い所では理由を出して飛ばす今の形のまま。
   - **ふつうの mruby-gem (mrbgem) として使える形** (2026-12-23 ユーザの問い): 直下に `mrbgem.rake`・`src/`・`include/` を置き、
     build_config に `conf.gem github: 'family-mruby/mruby-pico-aot'` と書けば入る。今の `mrbgem.rake` は差し替えの部分
     (`src/`) だけを組み立て、コンパイラの本体と ESP32 の部分は fmruby-core の CMake が直接組み立てている。gem だけで
     コンパイラも入るようにする (Prism は、PicoRuby の mruby-compiler2 が持つ物を使う。無い構成では差し替えの部分だけにし、
     README に書く)。fmruby-core は今までどおり CMake から組み立ててよいが、ソースの一覧は 1 か所にする。
     見本はこの gem の形で組み込む。
3. README に書くこと: 何をする物か、向く所と向かない所、最小の使い方、対応する CPU、必要な物 (PSRAM、`MRB_NO_BOXING`・
   `MRB_INT64`、変換に使うメモリの大きさ)、**測った値は良い物も悪い物も条件つきで** (1 こま全体では 1.2〜1.8 倍、短い
   メソッドは速くならない、起動が延びる)、試験の流し方、近い物 (MicroPython の viper ほか)。見出しは中身を表すだけの物にし、
   新しさや「最速」などを主張しない。
4. **公開のリポジトリのコメントとコードは ASCII だけ。** 日本語は `README.ja.md` だけ。
5. 実在の IP・ノード名・手元のパス・USB の番号・ユーザ名を入れない。試作のゲームの名前、`doc/pico_aot`・段の名前 (M3 など)・
   fmruby-core の中だけの話をコメントに残さない。Family mruby は「使っている例」として 1 か所で触れるだけにする。
6. 名前や見た目の都合の整理はよいが、**生成される機械語は 1 バイトも変えない。**

## 段 2: fmruby-core が参照する

- `git rm` で `lib/gems/mruby-pico-aot/` を外し、同じ場所に submodule として置く。URL は
  `https://github.com/family-mruby/mruby-pico-aot.git`。まだ公開していないので、手元の clone から取り込み、`.gitmodules` には
  公開先の URL を書く。
- `main/app/fmrb_app_native.c` から、移した部分を消し、リポジトリの `ports/esp32` を使う。
- `test/pico_aot/` と `tools/pico_aot_poc`・`tools/pico_aot_s3` は Family mruby の側なので残す。参照の外れだけ直す。
- 作業ブランチ `wt/pico-aot-split` にコミットする。develop への取り込みは親が行う。

## 確認 (これだけ)

1. 新しいリポジトリだけを別の場所に clone し、README の手順どおりに PC の試験が通る。
2. gem として PC の PicoRuby (mruby の VM) の build_config に足してビルドが通り、gem の関数が libmruby に入っている。見本が ESP32-S3 と ESP32-P4 でビルドできる (Docker の ESP-IDF)。端末での実行は親が行う。
3. fmruby-core: `rake regress` が通る。
4. fmruby-core: `FMRB_PICO_AOT=1` のビルドが S3 と P4 で通る。試験の題材から作る機械語が、切り出す前と全バイト同じ。
   `FMRB_PICO_AOT=0` は、変えた CMake が効くので S3 だけ 1 回。
5. 公開する中身の検索: ASCII でない文字 (README.ja.md 以外)、上の 5 の物が 0 件。

並べて流せる試験は並べる。sim・ブラウザ版・サイズの基準・画面の比べは要らない。

## 止まって返すところ

- 機械語が変わる、利用者から見た動きが変わる、言語の仕様を変えたくなった。
- 見本に、Family mruby の大きな部分 (HAL・アプリの枠) を持ち込まないと動かない。
- sdkconfig・既存の submodule の変更が要る。

## report/m5.md に書くこと

切り出した線、移した物と残した物、見本の作り (必要だった patch を含む)、確認の結果、見立てと違った点、残り。
外部の資料の名前やページは書かない。
