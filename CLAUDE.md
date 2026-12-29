# Family murby Core firmware

## 基本的な注意事項

- コミュニケーションは日本語
  - ただし指示は英語の場合もある。私の指示が英語の場合も返答は日本語にしてください。
- 勝手にgit操作しない
- ASCII以外の絵文字等は使用しない。✓など使用しない。
- 問題を解決する際に、ソースコードをビルド対象から外すことは本質的ではないので、禁止
- ソースコード上に記載するコメントは英語で記述する
- ソースコードのファイルは勝手に削除しない

### 文章の書き方

- 文書・画面の文・ヘルプ・コメント・コミットの文は、事実を淡々と書く。誇張・強調・
  呼びかけを入れない。
- 定着したカタカナ語・英語を無理に日本語へ直訳しない (version は「バージョン」。
  「版」としない。「ブラウザ版」のような種類の名前は可)。
- 語の表と例は直下のリポジトリの doc/agent_workflow.md の 10 章。コミットの前に
  `ruby ../tools/wording_check.rb .` を流し、自分の書いた行を 0 件にする。

### コミット規約

- コミット・push は求められたときだけ行う。
- **件名は `<種類>(<場所>): <要約>`** (2026-11-11 決定。Conventional Commits の形)。
  一覧で見て、何に何をしたかが一目で分かるようにする。
  - **種類** (この 8 つから 1 つ):
    | 種類 | 使うとき |
    |---|---|
    | `feat` | 機能の追加・変更・削除 (削除は要約を `remove ...` で始める) |
    | `fix` | 不具合の直し (デバッグの結果の直しを含む) |
    | `docs` | 文書だけの変更 (plan・report・instruction・README・コメントだけの変更) |
    | `refactor` | 動きを変えない整理 |
    | `perf` | 速さ・メモリ (内蔵 RAM の削減を含む) |
    | `test` | 試験・回帰の道具と、その基準の更新 |
    | `build` | 組み立て・リリース・CI・依存 |
    | `chore` | 上のどれにも当たらない雑事 |
  - **場所**: 変更した機能・サブシステム・文書のテーマの名前 (editor・desktop・kernel・
    wasm・native・shell・transfer・spinel・tools・kanji_input など。doc/ の
    テーマはそのディレクトリ名)。2 つまでならカンマ区切り (`feat(kernel,desktop): ...`)。
    それより広いときは主なものを書き、残りは本文へ。
  - **要約**: 英語で、何をしたかが具体的に分かる言葉にする。段の略称
    (K3b・T6・W1 など) を件名に置かない。要るなら本文に書く。
  - 例: `feat(editor): kanji candidates in a bottom line`、
    `fix(wasm): IME composition box grew past the screen`、
    `docs(kanji_input): decide where candidates are shown`、
    `feat(shell): remove the move command (renamed to amove)`。
  - 種類が 2 つにまたがるときはコミットを分ける (機能と、その文書の report は
    分けてよい。機能に付く小さな文書の直しは同じコミットでよい)。
- 本文は英文で記述する。要点が伝われば、変更の背景や理由をある程度詳しく
  書いてよい。
- Co-Authored-By トレーラは、Claude が主な作業を行ったコミットに付ける
  (人間が主体で Claude の関与が軽微な場合は付けない)。

### 開発時の注意

- **flash/ は「git 追跡分 = 配布してよいもの」を不変条件とする**。ローカル
  専用の中身 (音楽、個人のデッキ、認証情報の生成物) は flash_local/
  (gitignore) に置く — 実機の storage は flash/ の追跡分 (と rake setup の生成物) +
  flash_local/ の合成 (flash/ の git の外の物、sim の /home・/app/usr・cache などは
  入らない。一覧は rake build:esp32 が build/fmrb_storage_files.txt に作る、2026-12-22)、
  web (wasm) の bundle は追跡分 + config/boards/wasm/system_conf.toml だけをまとめる。
  **/home は空で出荷する** (2026-08-31)。/home はユーザの物だけを置く場所で、
  更新で入れ替わってよいもの (手本・サンプル・案内) は /usr/share/ 配下
  (samples/ services/ doc/) に置く。/home 自体は起動時に file HAL が作る。
- .gitsubmoduleに含まれるディレクトリは直接編集禁止
- .gitsubmoduleに含まれるディレクトリ以下を編集する際は、lib/gems (自作の gem) か lib/upstream (上流への差し込み・patch・replace) 以下にファイルを配置して、 Rakefile で、対象のファイルやディレクトリを追加、上書き、削除する。
- sdkconfigおよびsdkconfig.defaults は編集禁止
  - sdkconfig に関する変更が必要なときは、編集せずに、提案すること
- mrbgem で ESP32やFreeRTOSのヘッダを利用するものは、`components/picoruby-esp32/CMakeLists.txt` の `set(PICORUBY_SRCS` でビルド管理する。
- main/以下のコードの関数の戻り値定義は `fmrb_err.h` を標準とする
- GPIOのPinアサインは、 `fmrb_pin_assign.h` を参照する
- graphics-audio との線の形 (リンクのプロトコル・フレーム・COBS・版・HID イベント・
  sim の共有メモリ) のヘッダは `components/fmrb_wire/include` の 1 か所。
  graphics-audio と sdl2-display はビルドのときにここを直接読む (写しは無い)。
  ここのヘッダは libc だけで閉じる (fmrb.h などを include しない)。入力イベントの
  型を足すときに直すヘッダは `fmrb_hid_event.h` 1 つ (と graphics-audio の中継の
  switch)。`rake wire:check` (`rake test` に入っている) が写しの残り・参照の外れ・
  道具の直書きの数のずれを止める。
- esp_* を直接 include してよいのは、各 fmrb 抽象の esp32 platform 実装と
  実機専用 driver のみ。共有コード (components/ と、linux・wasm もコンパイル
  する main/ の範囲) は fmrb_* 経由 (ログは fmrb_log.h / fmrb_log_port.h、
  時刻は fmrb_hal_time.h、配置属性は fmrb_attr.h。doc/archive/idf_seam/)。
- 素のmallocは使わず、fmrb_mem.h の関数を利用する。もし少量のメモリならファイルスコープのstatic配列変数を利用することを検討する
  - mruby実行タスクでは、fmrb_mallocを利用して、その他のmain/以下のOS関連ではfmrb_sys_mallocを利用する。
- **新しいコードの置き場所**: 一番近いファイルに足し続けない。main/app などで
  受け持ちごとに分けたファイルは、冒頭の 1〜2 行の受け持ちを見て置き、合うものが
  無ければ新しいファイルを作る (fmrb_app.c が 4,300 行に育った反省、2026-12-12)。
  1 ファイルが 1,500 行を超えたら、分けるかどうかを計画に上げる
  (doc/app_framework_split/ が分けた例)。
- シンボリックリンクの仕様は原則禁止
- 編集をした場合、Legacyコードは残さず消す
- Doxygenコメントは、基本的に他のモジュールから参照されるヘッダのみに記載。Cソースには不要。（メンテナンスしきれないため）
- `sig/*.rbs` (エディタの型支援の元) の doc コメントは、**1 行目 (要約) が
  両言語あわせて 111 バイトまで**。超えた分はエディタが黙って切る
  (`ET_DOC_MAX`)。長い説明は 2 行目以降の長文ヘルプに書く。書き方の詳細と
  ビルド時の注意 (**sig を直したら `rake clean` してからビルド**。しないと
  古い型 db がリンクされ続ける) は `sig/README.md`。

## ビルド方法

```
rake build:linux  # Linuxターゲットビルド
rake build:esp32  # ESP32ターゲットビルド
rake -T # その他のコマンドの使い方
```

### 注意

- lib/ 以下のファイルを編集した場合は、ビルド前に `rake clean` を実行すること
- Linux (sim) のビルドは `build-linux/`、ESP32 のビルドは `build/` で別の場所にある。Spinel の生成物も `main/ruby/spinel/gen/esp32`・`linux`・`hosted` (ネイティブ版とブラウザ版) に分かれていて、ビルドの rake タスクがそれぞれ作る (変わっていなければ作り直さない)。切り替えに `rake clean_all` は要らない (`clean_all` は ESP32 の分だけを消す。sim は `rake clean:linux`、ブラウザ版は `rake clean:web`)
- ESP32 のビルドは、結果を変える選択 (`FMRB_HW_TARGET`・エンジン・`FMRB_ASTERISM`・`FMRB_FONT_JA`・`FMRB_IMU`・`FMRB_EDITOR` ほか。.env (この PC の設定、git に入らない)・config/build.env (既定) とボードの既定を足した後の値) を `build/fmrb_build_options.json` に残し、前のビルドと違う選択の `rake build:esp32` と `rake flash*` は、違う名前・前と今の値・直すコマンド (`rake clean_all`、または前の値で流す) を出して止まる (CMake は構成のときしか環境変数を読まず、rake の libmruby と食い違うため)。承知で続けるなら `BUILD_OPTS_OK=1` (rakelib/build_options.rb、doc/regression/usage.md 2.1)
- sim・ネイティブ版・ブラウザ版は、作ったソースの印 (`fmrb_build_stamp.json`) より木が新しいと起動の道具が断る (doc/regression/usage.md 2.1)。断られたら出たコマンドで作り直す
- プログラムの実行確認は、リポジトリルート (family-mruby) の自律検証ツールで headless に行える
  (起動+画面キャプチャ+入力注入。使い方はルートの CLAUDE.md 参照)。音声・実機・操作感の最終確認はユーザが行う。

## テスト

**まず回帰の道具** (doc/regression/usage.md)。コマンドを流し、要約 (通ったら
2〜4 行) を読み、落ちたものだけ見る。画面を撮って見比べるのは、道具が
受け持たない所だけにする。

| コマンド | 確認するもの | 時間 |
|---|---|---|
| `rake regress` | ホストの試験 (`rake test`) + 描画の記録の比較 | 約 35 秒 |
| `rake regress:size` | 内蔵 RAM とファームの大きさ (S3・P4。`ALL=1` で全端末) | 約 4〜8 分 |
| `rake regress:run` | sim のアプリごとの VM プール | 約 4.5 分 |
| `rake regress:screens` | sim (Retro・Modern)・ブラウザ版・ネイティブ版が上がる・エディタの 1 打鍵・アプリが開いて閉じる・落ちていない (画面の中身は見ない) | 約 7 分 |
| `rake regress:live` | 相手のいる通し (卓のゲームホスト・歩数・MIDI・音) | 約 2.5 分 |
| `rake regress:boot BOARD=..` | 実機の起動ログ (つないだ端末だけ) | 焼かずに約 40 秒 |

- **時間の目安の全部の表は doc/regression/usage.md の 0 章**。流す道具は、変更が影響するものとかかる時間の釣り合いで選び、段ごとの確認は 15 分ほどまで、重い道具は最後にまとめて 1 回。
- `rake regress:full` は boot 以外を全部流す (50 分ほど。sim の同じ構成は 1 回だけ作って使い回す)。基準の更新 (`:update`) は、
  変化が意図したものだと人が確認したときだけ。
- 端末を足すときは `tools/regress/targets.rb` に 1 行、揺れの幅は
  `:calibrate` が測る (usage.md)。
- 実機を WSL へつなぐのは `rake attach`。LAN の USB ホスト PC に挿した実機は、
  `.env` の `USB_HOST` で usbip から借り、ポートの電源も切り替えられる
  (`tools/fmrb_remote_usb.rb`、tools/remote_usb/README.md)。

テストの中身は 2 層に分かれている。

- **ネイティブ host テスト**: `rake test` で picoruby-ti / BASIC ゴールデン /
  MicroPython smoke をまとめて実行する。docker も実機も不要で、ランナー
  (ホスト) の gcc/g++/ruby/python で走る。**コード変更後はまずこれ**。
  個別には `rake ti:test` / `rake basic:test` / `rake micropython:smoke`。
  CI (.github/workflows/build.yml の test-host ジョブ) はこれを回す。
  型データベース生成に rbs gem が要る (`gem install rbs`)。
- **sim / 結合テスト**: docker の Linux ビルドを headless で駆動する
  (`tools/dev_run_check.sh` + `fmrb_screenshot` / `fmrb_input`)。画面挙動に
  関わる変更のときに回す。重いので CI では回していない。
  **標準構成 (Spinel カーネル + Spinel エディタ) の sim 検証には、エディタを
  1 回起動して 1 打鍵するところまでを必ず含める**。デスクトップが上がっても
  エディタだけが死ぬ壊れ方が実在する (基底クラスに ivar を 1 個足しただけで
  Spinel の ivar レイアウトが親子で食い違った例:
  doc/spinel_aot/reports/editor_ivar_layout_bug.md)。
- lint (`rake spinel:doctor`) は上記とは別枠 (Spinel コンパイラ checkout が要り、
  pass/fail ではなく指摘を出す)。

## ハードウェア構成

### 本番構成

fmruby-coreは、ESP32-S3で実行する
映像出力(NTSC)と音声出力（APUエミュレータを利用したI2S）は子マイコン（ESP32-WROVER）で実行する
S3とWROVERの間はUART (921600 bps)。SPI の経路も残っているが、手入れの対象にしていない

### 開発環境構成（Linux）

fmruby-coreは、WSL2で動くコンテナで実行する
映像出力と音声出力は、WSL2側で動く別プロセスにソケット通信で通信して実現する。その別プロセスでは、SDL2を動かす

### サポート中断中のターゲット

**ATOM_DISPLAY (M5 AtomS3 + Atom Display, n8r8) はサポートを中断している**
(2026-08-03 時点)。ESP32-P4 対応でハードウェア分岐を再編した際に追随して
おらず、現在はビルドも通らない (`fmrb_pin_assign.h` の ATOM 分岐に
`FMRB_PIN_RESTRICTED_BOOT` / `_JTAG` が無く、pin manager がコンパイル
エラーになる)。

- ATOM のビルドが通らないことを不具合として追わない。再開する時にまとめて
  直す。
- 一方で**ATOM を意図的に除外している箇所は壊さないこと**。WiFi 関連
  (`lib/upstream/family_mruby_esp32.rb` の networking gem、`components/
  picoruby-esp32/CMakeLists.txt` の socket ポート、`FMRB_HAS_WIFI`) は
  ATOM を除外する条件で書いてある。ATOM は WiFi を無効にしたままなので、
  再開時もこの区別は必要。

## 参考情報

- **doc/README.md が索引** (`rake docs:index` で自動生成)。文書の置き方の
  規約 (参照資料は doc 直下 / 企画は doc/<テーマ>/ に plan.md + report/、
  状態行の書式、完結したら doc/archive/ へ) も README 冒頭にある。
- 新しい設計・計画文書はこの規約に従って作り、追加・移動したら
  `rake docs:index` を実行する。
