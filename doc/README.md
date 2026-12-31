# doc の歩き方

fmruby-core の設計・計画文書の索引と、文書の置き方の規約。
索引部は `rake docs:index` が doc/ の実態から自動生成する
(手で編集してよいのはこの規約の節だけ)。

## 規約

- **doc 直下に置くのはこの README.md だけ**。他のファイルは必ず下のどれかに入れる。
- 文書は 2 種類に分ける:
  - **参照資料** (doc/reference/): 現状を記述する文書。常に最新へ更新する
    (例: reference/task_priority.md、reference/internal_ram_budget.md)。
  - **企画文書** (doc/<テーマ>/): 時系列で進み、いつか終わる文書。
    入口は plan.md か README.md。フェーズごとの作業指示は
    instruction_pN.md、経過と気づきは report/pN.md に書き、
    **計画 (plan) には確定した結果だけを反映する**。
- plan.md の章立ての目安: 目的 / 方針 / スコープ / 受け入れ条件 /
  未確定事項 (実例: wasm/plan.md)。
- 入口ファイルの先頭 (タイトル直後) に状態行を置く:
  `> 状態: 構想|計画済|進行中|完了|凍結 | 更新: YYYY-MM-DD | 一行要約`
  索引はこの行を拾う。無いものは "-" と表示される (追加は任意だが推奨)。
- テーマが完結したら doc/archive/ へ `git mv` する。参照している側の
  パス (doc 内・ソースコメント・memory) も同時に直す。
- 文体は常体。参照した外部資料の名前・ページ番号は書かない。
- 文書を足した/動かしたら `rake docs:index` で索引を更新する。

## 測定・評価の報告の書き方

性能や効果を伝える報告 (HTML のレポートを含む) は、論文のように誠実に書く (2026-12-23 ユーザ)。

- **構成**: 概要 / 背景と目的 / 方式 / 測定の方法 / 結果 / 考察 / 制約と妥当性への注意 / 今後。
- **見出しは中身を示すだけ** (「結果」「Spinel との比較」)。結論を言い切る見出しと、説明の無い大きな数字は使わない。
- **何と何を、どの条件で比べたかを先に書く**: 端末・設定・題材・回数・ファームの版。条件がそろっていない比較は、そう書く。
- **良い値も悪い値も同じ大きさで並べる**。変わらなかった物、遅くなった物、代償 (起動・メモリ・大きさ) を省かない。
- 確認したこと・推測・測っていないことを分ける。少ない題材から一般化しない。
- **関連技術は、どこまで調べたかを書く**。系統立てて調べていなければそう書き、新しさや位置づけを主張しない。
- **性能の差は、数字の表だけにせず図で見せる**。題材ごとに棒を並べ、値と倍率を添える。棒は 0 から始め、縮尺の決め方を書く。
- **処理の流れ・仕組み・データの並びは、文より分かりやすくなるなら図にする**。矢印には何が渡るかを書き、本文から図の番号で指す。
- **色は比べる相手を見分けるために使う**。1 つの報告の中では、同じ相手はいつも同じ色にする。色だけに頼らず名前と値も書く。飾りの色は使わない。

<!-- INDEX:BEGIN (rake docs:index で生成。手で編集しない) -->

## 参照資料 (doc/reference/)

- [TODO](reference/TODO.md)
- [アプリのメモリ (VM プール)](reference/app_memory.md) — **完了** (2026-12-21) mruby アプリの VM プールの大きさ (機種別)、Retro 以外のページ (起動時・途中で足す・上限・`.app.toml` の `max_pages`・ブラウザ版とネイティブ版だけの `unlimited_memory`)、`large_memory`・`task_stack_kb` との関係、何が尽きると NoMemoryError になるか (総量ではなく一続きの空き)、ログでの見方、コンパイルの山の実測 (麻雀の卓)
- [APU の 2 つの音源がフィルタの状態を共有していた (60 Hz のビリビリ)](reference/apu_shared_filter_state.md) — **解決** (2026-10-19) 内蔵の音源 (nofrendo の APU) の低域フィルタが「直前のサンプル」を関数の中の `static` 1 つに持っていて、BGM 用 (MAIN) と効果音用 (SUB) の 2 つの音源で共有していた。1 コマごとに相手の最後の値を引き継ぐので、1 秒に 60 回の段差が出る。BGM だけの音量 (MJ12) を足して BGM を小さくしたら、それが「ビリビリ」として聞こえるようになった。値を音源ごとの構造体へ移して直した
- [音の出力: ミュートと音量 (使い方と仕組み)](reference/audio_output.md) — **完了** (2026-10-19) 本体の音を一括で消すミュートと 0-10 の音量。音源は動かしたまま、出力の最後の段で無音・倍率をかける。全機種・sim・ブラウザ版で同じ。経緯は archive/audio_mute/。APU の MAIN 側 (BGM) だけの音量も一節 (MJ12)
- [Tab5 (ESP32-P4) BLE有効化 — Web コンソールの Modern 対応](reference/ble_c6_web_console.md)
- [ブート時間の実測とコストモデル](reference/boot_performance.md)
- [無線チップ (C6) の更新と、起動しなくなったときの戻し方](reference/c6_update.md) — **完了** (2026-12-29) Tab5 と P4-Nano (NARYAv4) の無線チップ ESP32-C6 を esp-hosted 2.12.13 に更新する手順 (画面・SD カード)、開発者向けの storage のイメージの作り方、C6 が起動しなくなったときの戻し方。経緯は doc/c6_update/
- [Ruby のコンパイルを動かすスタック](reference/compile_stack.md) — **完了** (2026-12-23) ESP32 (P4・S3) では、mruby のコンパイル (アプリの読み込み・require・eval) を、システムのプールに取った PSRAM の 32 KB のスタックの上で動かす (3.5.1 から)。入れ子が深くて 32 KB に入らないソースは、あふれる前に構文エラーで断る。途中の例外・強制終了でも鍵とスタックの範囲は戻る。エディタの色付け・型の検査も同じ仕組みで守る。仕組み・守ること・測った値。経緯は doc/picoruby_sync/report/y7.md
- [fmruby-core のビルド構造とコンパイル定義のスコープ](reference/core_build_structure.md)
- [CPU の使用率 (P4、タスクごと・場面ごと)](reference/cpu_usage.md) — **計測済** (2026-10-03) P4-Nano (NARYAv4) の実測。どの場面でも core 1 は最大 55%、core 0 は配信中を除き 17% 以下で、両方とも余っている。表示の描画の長さの大半は PPA の完了待ち (眠っている時間)。core の割り振りは変えない (2026-10-03 決定)。経緯は archive/core_alloc/report/c1.md
- [表示の 1 フレームの時間 (P4、場面ごと・区間ごと)](reference/display_frame_time.md) — **計測済** (2026-11-18) P4-Nano (NARYAv4) の実測。表示の合成に 3 つの手当てを入れ、426x240 のデスクトップは 1 フレーム 27.4 → 約 20 ms、640x360 は 41.5 → 約 25.5 ms になった (640x360 が、手当ての前の 426x240 より速い)。残りの 2/3 は拡大して出す処理 (SRM、約 17 ms)。区間ごとの時間は 5 秒周期のログ `display_local: frame:` で読める
- [DSI (DPI) フレームバッファの置き場所と走査のアンダーラン](reference/dpi_frame_buffer_alignment.md)
- [Flash の割り付け (機種ごと)](reference/flash_layout.md)
- [全画面の高解像度モード (使い方と仕組み)](reference/fullscreen_hires.md) — **完了** (2026-12-07) P4 系 (Tab5 / NARYAv4)、ブラウザ版・Modern の Linux sim・ネイティブ版で、属性を持つアプリの全画面だけ 640x360 になる。画面そのものが 640x360 のとき (P4-Nano の既定、ほかは Config で選ぶ) は逆に、426x240 向けの全画面のアプリ (属性なし) の間だけ 426x240 になる (ネイティブ版の 640x360 とブラウザ版の 640x360 のページも同じ) (どの大きさでも描けるアプリは `fullscreen_any_size` で外す)。アプリの書き方、エディタのフォント、遠隔の道具での見え方
- [GC の観測と調整 (mruby アプリ VM)](reference/gc_monitoring.md)
- [描画境界 (FmrbGfx ↔ 描画側) の課題と方針](reference/gfx_boundary_issues.md) — **随時更新** (2026-11-21) 課題 4 件、いずれも未着手。仕様変更が落ち着いてから順に
- [次期基板 HDMI 映像出力方式 検討資料](reference/hdmi_video_output_study.md) — **凍結** (2026-08-29) 次期基板 (NARYAv4) の HDMI 方式比較。LT8912B が最有力、基板が動くまで保留
- [ESP-IDF v6.0 移行メモ（IDF6対応で判明した課題と回避策）](reference/idf6_migration_notes.md)
- [内蔵 RAM 削減計画](reference/internal_ram_budget.md)
- [ランチャーの再走査でデスクトップが落ちる (NARYA v4, 2026-09-02)](reference/launcher_rescan_desktop_stop.md)
- [mruby-task と Fiber](reference/mruby_task_fiber.md) — **確定** (2026-12-09) Family mruby の全端末に mruby-fiber・mruby-enumerator・mruby-enum-lazy を入れた (2026-12-09)。アプリの本体は Task なので Fiber は「Task の中の Fiber」になる。新しい mruby (f601369b9) の mruby-task はこれを支え、前に入れない理由だった 3 つの壊れ方は sim と Retro の実機で起きない。今も禁止なのは 1 つの context を Task と Fiber で共有させること
- [変わった所だけを描く (部分描画の仕組みと決まり)](reference/partial_present.md) — **完了** (2026-12-29) 画面は、前のフレームから変わった矩形だけを合成して出す。P4-Nano・Tab5・StackChan は fmruby-core の display_local、Retro と sim は graphics-audio が行う。合成の入力を足すときは前のフレームの控えにも足す (忘れると古い絵が残る)。検査のビルドの使い方、`partial_present` の設定、IDF の非公開のヘッダ
- [高速な PicoRuby アプリを書くための知見](reference/picoruby_performance_notes.md)
- [picoruby 上流PR候補メモ (ネットワークAPI検証で発見したバグ)](reference/picoruby_upstream_pr_candidates.md)
- [ESP32-P4 PPA と LovyanGFX の RGB565 描画パイプライン知見](reference/ppa_lgfx_notes.md)
- [P4-Nano (NARYAv4) の PSRAM 32 MiB の内訳](reference/psram_budget.md)
- [置き場の名前の変更の対応表](reference/renamed_paths.md) — **完了** (2026-12-12) doc/codebase_tidy の T6 (2026-11-15) で置き場の名前を変えた。今の文書・CLAUDE.md・skill・memory は新しいパスに直したが、doc/archive/ と各企画の report/ は当時の記録なので古いパスのまま。読むときはこの表で読み替える
- [Ruby ネットワークAPI 設計書 (Net::HTTP / WebSocket / TLS)](reference/ruby_network_api_design.md)
- [画面の小物の使い分け (FmrbGfx・FmrbText・FmrbUI)](reference/screen_helpers.md) — **完了** (2026-12-21) アプリが Window の中を描くときの 3 つの道具の分け方。FmrbGfx = 描く (文字の詰め FmrbText とボタンの絵 draw_button を含む)、FmrbUI = 操作 (作ったら残る部品と、毎回描く画面の押せる範囲 HitAreas)。経緯は app_refactor の R5・R6
- [sig の書き方と数え方](reference/sig_writing_and_coverage.md)
- [Linux sim がまれに固まる: ログロックの優先度逆転](reference/sim_log_deadlock.md)
- [動きの滑らかさ (かくつき・つまずき) を調べる手順](reference/smoothness_investigation.md)
- [C のスタックを節約する (アプリと mrbgem を書く人へ)](reference/stack_saving.md) — **完了** (2026-12-23) アプリのタスクの C スタックは 16 KB で、普通に動いているだけで約 9 KB 使う。残りは C から Ruby を呼び返す入れ子の 2 段分しかない。スタックを積む書き方・積まない書き方の実測 (P4)、mrbgem の C と mrblib の注意、溢れたときの調べ方
- [stdio Design Limitation: Global $stdout/$stdin in Sandbox Execution](reference/stdio_design_limitation.md)
- [ESP32-P4対応指針](reference/support_esp32p4.md)
- [Tab5 内部 I2C バスの制約と設計ルール](reference/tab5_i2c_bus_notes.md)
- [Tab5: SPI 液晶へのミラー映像出力 (計画)](reference/tab5_spi_mirror_plan.md) — **凍結** (2026-08-29) 机上設計済み・実装未着手・被参照なし
- [タスク優先度の全体設計](reference/task_priority.md)
- [VM の速さの測り方 (ホストの時間は信用しない)](reference/vm_speed_measurement.md) — **計測済** (2026-11-02) mruby の `vm.c` を変えたときの速さは、ホスト (PC) では実行時間でなく命令数で比べる。ホストの時間は、命令が 1 つも変わらなくても、コードの番地だけで +30% まで動く。時間は本番の端末 (ESP32) で測る
- [VOICEVOX の声を使うときの決まり (調べた記録)](reference/voicevox_terms.md) — **調査済** (2026-10-20) 無料の日本語の音声合成 VOICEVOX の声を、Family mruby や asterism-games で使うときの決まりと、配り方の考え方。麻雀の実況 (doc/commentary/) のために調べたが、ほかの読み上げにも使える。規約は変わりうるので、使う前にそのキャラクターの最新の規約を確認する

## テーマ別

- `ai/` [OpenAI API 活用の構想メモ](ai/ideas.md) — - 〔1 files〕
- `ai_app_dev/` [AI で Family mruby のアプリを作る環境](ai_app_dev/plan.md) — **進行中** (2026-12-07) D0〜D4 済、3.3.0 とともに family-mruby-apps の main で公開 (2026-12-07)。D5 は先行の確認のみ (公開の .deb を Ubuntu 26.04 のコンテナで動かし、family-mruby-apps の MCP サーバ fmrb-apps と skill fmrb-app でアプリを作って画面で確かめられる。ランタイムは 3.3.0、画面は 320x240・426x240・640x360)。family-mruby-apps を clone して 1 つのコマンドで準備すれば、Claude Code がアプリを書き・公開済みの Family mruby で動かして確かめ・端末へ送るまでを回せる。ファームのビルドは要らない。スマホからは Remote Control で同じことができる 〔13 files〕
- `ai_coding/` [端末だけで AI と一緒にアプリを作る (AI 連携)](ai_coding/plan.md) — **進行中** (2026-11-22) P4-Nano・Tab5 だけを持つ人 (子どもなど) が、端末の AI 連携アプリから AI に質問し、ヒントをコメントでもらい、丸ごと作ってもらえるようにする。AI は親が外に用意した独立した gem の Ruby アプリで、Asterism のルータ経由で端末と話す。試作 A0〜A3 済 (sim と P4-Nano で通し、本物の LLM で作ったアプリが動いた。report/a0〜a3b.md)。gem は asterism-tutor (GitHub の ruby-asterism の下、非公開)、端末のアプリは flash/app/modern/ai_helper。ブランチ editor-multi-file、develop へは未取り込み。P4-Nano でユーザが基本の動きと漢字の入力を確認 (2026-11-18)。残り: UI の細かい改善 (別途相談)、A4・A5、Tab5 での確認 〔19 files〕
- `ai_tutor_vps/` [AI ホスト (asterism-tutor) を VPS のコンテナで動かす](ai_tutor_vps/plan.md) — **進行中** (2026-11-19) asterism-tutor を、Asterism console の隣の Docker コンテナとして VPS で常時動かす (麻雀のゲームホスト asterism-games と同じ流儀)。V0〜V2 済 (asterism-tutor 0.2.0 と console 0.4.2 を公開、VPS の手順と scripts を用意)。V3 済 (2026-11-19、VPS で動いている。P4-Nano から質問が通った)。残りは V4 の通し (ヒント・作成・修正、上限、ブラウザ版・ネイティブ版) 〔5 files〕
- `api_fixes/` [sig の作業で見つかった API の不具合を直す](api_fixes/plan.md) — **進行中 (実機の確認待ち)** (2026-11-26) sig を書くために実装を読んで見つけた不具合の疑い (doc/reference/TODO.md) のうち、書いてある意図と動きが食い違っている物を直す (F1)。利用者から見た動きを決め直す物はユーザに選択肢で聞く (2 章の B) 〔17 files〕
- `app-distribution/` [アプリ配布プラットフォーム 計画](app-distribution/plan.md) — **完了** (2026-09-26) **P1-P3 完了 (Retro 実機も確認済)**。**1 本の Ruby が sim とブラウザで店になり、一覧にスクリーンショットも出る** (report/p3.md)。picoruby の実バグを 2 つ修正。**NARYA v4 で通し確認 + 速度の作り直し済** (report/p4_device.md, p5_perf.md)。**解析 7.6 秒 → 0.12 秒**。**2026-09-03: 店を default app へ移した** — **起動 10.0 秒 → 0.45 秒**、`large_memory` も不要に (report/builtin_move.md)。Retro 実機も 2026-09-26 に確認済み。 〔15 files〕
- `app_assets/` [アプリの asset を引き連れて運ぶ](app_assets/plan.md) — **構想** (2026-11-10) `.app.toml` に使う asset (画像・音など) を宣言すると、`amove` (checkpoint) のときにそれも相手へ運び、相手で同じ姿のまま続ける。運ぶのは doc/asterism_file_transfer の仕組み (片・再送・SHA-256)、許可は受け手の checkpoint の許可。着手はユーザの指示で 〔1 files〕
- `app_boundary/` [アプリの境界と型定義からの生成 計画](app_boundary/plan.md) — **進行中** (2026-11-16) アプリと本体の間の境界を、型定義 `sig/*.rbs` の 1 か所から全エンジン (mruby・Spinel・Lua・MicroPython・wasm の各言語・C のヘッダ) のつなぎを生成する形に整え、Window の枠と一生の処理を本体の C の殻に置く。doc/wasm_apps から W3 (殻) と W4 (生成) を分けたテーマ (wasm_apps の決定 16)。W3・W4a を wasm_apps の W1b より先に進める (決定 15)。W3 完了 (殻と Lua)。W4a 完了 (印と規則を道具に入れ、FmrbGfx をクラスごと境界に載せて全エンジンのつなぎを生成に、report/w4a.md)。W4b-1・W4b-1b 済 (描き手、`present` を C に戻す、描き手の上限の例外、版の違う mrblib の checkpoint を断る、report/w4b_1.md・w4b_1b.md)。W4b-2 済 (音・ログ・クリップボードと時計を境界に。ファイルは書き方の選択を返した、report/w4b_2.md)。W4b-3 済 (FmrbApp と新しい FmrbFile を境界に、フックを C のヘッダに、MicroPython の長い整数、report/w4b_3.md)。W4b-4 済 (画像とスプライト・動画・画面の書き出しを境界に、report/w4b_4.md)。**W4b 完了** (7 つのまとまりが全部境界に載った) 〔15 files〕
- `app_exit/` [アプリの終了の後始末 (mrb_close と、同じ Spinel アプリの同時起動)](app_exit/plan.md) — **進行中** (2026-10-03) E1 (mrb_close) と終了時の競合の修正は完了。E2 で入れた同じ Spinel アプリの同時起動の制限は、ユーザ未確認の仕様の変更 (退行) だったので E3 で外す。根本の直し (Spinel の変数をインスタンスごとに) は doc/spinel_multi_instance で計画 〔5 files〕
- `app_framework_split/` [fmrb_app.c を分ける (アプリの土台の C の整理)](app_framework_split/plan.md) — **進行中** (2026-12-12) S1 済 (fmrb_app.c を 6 ファイル + 内部ヘッダ、report/s1.md、内蔵 RAM +0)。次は S2: task を実行系ごとに分け、main/app をサブディレクトリに整える 〔3 files〕
- `app_model/` [FmrbApp の基底クラスを締める (計画)](app_model/plan.md) — **完了** (2026-09-26) 継承は変えない。契約 1 つと予約名 15 個を 〔3 files〕
- `app_requires_version/` [依存のアプリに版の下限を書けるようにする](app_requires_version/plan.md) — **完了** (2026-12-15) `app_requires_min = { id = "x.y.z" }`、TSV の Q 行、店は古い依存を先に更新 (report.md) 〔3 files〕
- `app_state/` [アプリの状態を覚える共通の口](app_state/plan.md) — **完了** (2026-10-29) S1 検収済 (20c8bae6)。 アプリが小さな状態 (最後に開いたフォルダなど) を覚える共通の API。最初の利用者は File Manager。置き場所はどの端末でも /tmp/<アプリ>.state.toml 〔3 files〕
- `app_theme/` [Window の枠とアプリ配色をテーマに繋ぐ](app_theme/plan.md) — **完了** (2026-09-02) A・B・C + D 実装済。Window の枠は 4 か所あり Python と Lua も繋いだ (report/guest_languages.md)。壁紙はテーマ追従 + パス指定 (report/wallpaper.md) 〔3 files〕
- `app_uart/` [アプリから使える UART (doc/hw_resources の H5 を先に)](app_uart/plan.md) — **進行中** (2026-11-26) 上流の PicoRuby と同じ書き方の `UART` クラスを自前で持ち、ピンの台帳を通してアプリに開放する。ESP32 の全機種、実機の確認は Tab5 と P4-Nano。見本にシリアルのターミナルのアプリ。できたら 3.1.0 としてリリースする。段は U0〜U4、U0 (調査)・U1 (API)・U2 (見本と文書) 済 (report/u1.md)、次は U3 (実機) 〔4 files〕
- `app_writing_feel/` [アプリの書き味を上げる (描画の後始末・UI 部品・キーの扱い)](app_writing_feel/plan.md) — **進行中** (2026-12-11) W1・W2 済 (見本 3 本・操作キーを scancode に・present_window・KEY_KP_ENTER)。 利用者が書く mruby のアプリで、手で書かされている描画の後始末・当たり判定・キーの読み分けを土台と FmrbUI に寄せ、見本をその形に書き直す。着手の時期は未定 〔9 files〕
- `appstore_dirs/` [App Store でディレクトリつきのアプリを配る](appstore_dirs/plan.md) — **進行中** (2026-12-07) S1 済 (feature/appstore-dirs、family-mruby-apps の道具は main に公開)。3.4.0 で端末へ 〔3 files〕
- `area512_compat/` [AREA512 のアプリを Family mruby で動かす](area512_compat/plan.md) — **進行中** (2026-12-07) A1〜A5 済、A6 は P4-Nano と Retro の実機で確認済 (残りは 3.3.0 のリリース)。 AREA512 (Cardputer の PicoRuby の OS) の Ruby の API を全部移し、そのアプリを書き換えずに動かす。 AREA512 互換層は App Store の AREA512 ランチャー 1 本が持つ。店にはランチャーと tour、ゲームは AREA512 から写したフォルダをランチャーが出す 〔16 files〕
- `arm_motion/` [ロボットアームを、MuJoCo の中で試してから動かす](arm_motion/plan.md) — **進行中** (2026-12-28) 柱は 2 つ。端末の操作で手先がリアルタイムに動く機能と、A から B への移動を計画して実行する機能。どちらも MuJoCo の中で試してから実物を動かす。M1 (代役でのリアルタイムの操作)・M2 (ROS 2 への橋渡しと RViz)・M3 (先に試す仕組み)・M4 (A から B への移動、MoveIt を使う) 済。すべて代役だけ。次は実物 (M5) 〔9 files〕
- `arm_pilot_window/` [アームの操縦アプリを Window にする (操作先が変わった知らせを足す)](arm_pilot_window/plan.md) — **進行中** (2026-12-28) P1 (操作先が変わった知らせと、Window の `arm_pilot`)、P2 (全画面から離れたときの止まり方、family-mruby-apps への移動)、P3 (3D の線と塗り、PicoAOT を採用) 済。P4-Nano から PC の代役のアームを操作できた。P4 (3D の図を本物の形に近づけた。`fill_meshes` を足し、PicoAOT は外した)、P5 (塗りの計算を手書きの C と比べた)、P6 (塗りの計算を動かしながら切り替える、反応の改善) も済。残りは、jog の間隔 (下) と、次の OS のリリースに合わせた公開 〔13 files〕
- `arm_twin/` [ロボットアームと MuJoCo の双子 (Asterism の例)](arm_twin/plan.md) — **進行中** (2026-12-27) myCobot 280 (Jetson Nano 版、グリッパー付き) の実機と MuJoCo の双子を、同じ名前・同じ呼び方の Asterism オブジェクトにする。A1 (双子)・A2 (実機の側)・G1 (メーカーのリンク式グリッパーの形) を実装し、模擬の相手で確認。残り: 実機での確認 A3 〔5 files〕
- `asterism_chat/` [Asterism のチャットルーム (チャットホストと端末のアプリ)](asterism_chat/plan.md) — **進行中** (2026-11-21) Asterism の上に、部屋で文字とスタンプをやり取りするアプリを作る。履歴と部屋を持つチャットホスト (gem asterism-chat 0.2.0、公開、VPS のコンテナで稼働) と、端末のアプリ (Modern・ブラウザ版・ネイティブ版)。C0〜C4 済: P4-Nano・ブラウザ版・GPD の 3 つで VPS の部屋に入って話せることをユーザが確認 (2026-11-21)。残りは見本のスタンプのパック (App Store)、仕上げ (C5) 〔16 files〕
- `asterism_file_transfer/` [Asterism でファイルを運ぶ汎用の仕組み (再送つき)](asterism_file_transfer/plan.md) — **進行中** (2026-11-10) T7 済、T8 (ブラウザの名乗りをルータで確かめる) 済・VPS 公開済 (console 0.3.18・ブラウザ版 w26・nginx、2026-11-10)。T7 (receive.toml の enabled、アプリ「受け取り」、Shell の areceive) (report/t7.md、console は Unreleased)。 T0〜T5 済 (report/t0〜t5.md、gem 0.12.0・console 0.3.14)、T6 (受け相手を console で管理) は実装済・検収待ち (report/t6.md、console 0.3.16 の Unreleased。console からの写しは今は ESP32 の端末だけに届く: ネイティブ版と sim に TLS が無い)。残りは ESP32 の実機の確認。仕組みは asterism gem の data/transfer、ネイティブ版どうしの試験 `rake regress:transfer`、要点の試験 `rake regress:transfer:quick` (regress:full)、ESP32 は手順だけ)。 checkpoint の F5 で作った転送のアプリ (片に分けて運ぶ受け口) を、どんなファイルでも運べ、片の取りこぼし・重なり・接続の切れ目から続きを送り直せる汎用の仕組みに仕上げる。段は T0〜T5。仕組みは asterism gem の共通の部品に、再開は接続の切れ目まで、照合は全体の SHA-256、protocol 2 より先 (2026-11-06 決定)。未確定事項は 2026-11-08 に決定 (受け手の空き・相手 1 つ・/home/inbox/、同じ名前は送り手が上書きか名前を変えるかを選ぶ) 〔24 files〕
- `asterism_protocol2/` [Asterism protocol 2 の実装](asterism_protocol2/plan.md) — **完了 (公開済み、2026-11-14)** (2026-11-14) Asterism wire protocol 2 を部品・本体・ゲーム・console・ファーム・ブラウザ版に入れ、公開した。残り: ファーム (Tab5・S3) のリリースと実機の確認、自前の置き場の index.html の Cache-Control 〔18 files〕
- `asterism_recording/` [Asterism: アプリから頼むキーの記録](asterism_recording/plan.md) — **構想** (2026-10-21) console の記録 (V4、今は管理者が画面で手で始める) を、Asterism のオブジェクトとしてアプリから始め・止め・一覧できるようにする。誰が何を録れるか (権限) は未確定で、案を並べて決める 〔2 files〕
- `boot_splash/` [起動の演出 (ロゴと音)](boot_splash/plan.md) — **完了** (2026-11-15) B1 (ブラウン管の電源 ON) と B2 (FMSQ の和音、MAIN と SUB) をユーザが採用。 起動のロゴの出し方と音を、ブラウン管の電源 ON の見せ方と、完全 5 度で上がって響く和音に変える。今の菱形のアイリスとハ長調の進行 (約 2.7 秒) を、短くて締まった演出 (約 1.2 秒) に置き換える 〔5 files〕
- `browser_webapp_dev/` [ブラウザ版で Web アプリを作って試す場所にする](browser_webapp_dev/plan.md) — **構想** (2026-12-21) ブラウザ版で動くようになった Sinatra の Web アプリ (rack_server N11b) を、作って試して実機へ送るまで使いやすくする。W1 Cookie、W2 保存で起動し直し、W3 実機へ送る 〔1 files〕
- `c6_update/` [Tab5 の C6 の更新と、esp-hosted 2.x へのそろえ](c6_update/plan.md) — **進行中** (2026-12-29) リリースを esp-hosted 2.12.13 にそろえ、古い C6 は端末の画面から更新する。C6 用のファイルは Tab5 の storage に付け、要らなくなれば自動で消す 〔9 files〕
- `ca_bundle/` [端末の証明書の束から信頼できないルートを外す](ca_bundle/plan.md) — **完了** (2026-10-22) ESP32 の端末の HTTPS が使う ESP-IDF の証明書の束 (全部入り) に、eMudhra の件 (2026-10、中間認証局 8 つの秘密鍵が誰でも計算できた) の大本 emSign ECC Root CA - G3 が入っている。IDF の束から外す一覧を除いた自前の束を作って使う 〔3 files〕
- `camera/` [Family mruby カメラ対応 検討メモ](camera/README.md) — **進行中** (2026-12-27) 2026-08 の検討メモ。実装の計画は plan.md (Tab5 だけに標準で入れる gem) 〔6 files〕
- `checkpoint/` [mruby-checkpoint の持ち込み (動いているアプリの状態を運ぶ)](checkpoint/plan.md) — **進行中** (2026-11-07) F0・F1 検収済、Ff (基準の表をビルドで作ってリンクし、VM ごとには名前のアドレスだけ) 検収済、F6 (P4 の実機に gem を入れる) は P4 で検収済 (2026-11-06、P4-Nano で実機の場面が全部通った。S3 は実装済・検収待ち、実機は未確認、report/f6_s3.md)、公開のブラウザ版に gem を入れた (2026-11-06、実装済・検収待ち、report/web_public.md)、F1b 実装済・検収待ち、F5 (Asterism で移す。受け口は転送のアプリ、段取りはカーネル、止める前に相手に聞く) 検収済、F2 (同じビルドのネイティブ版 2 つの間で、書いて止めたままにし、イメージを分けて運び、着いた側が起動できたと返してから閉じる。断られた・返事が無いときは続ける) 検収済。F3 (Window のあるアプリ。Window は基底クラスが作り直し、描いた絵はアプリが `on_restore` で描き直す。移すために止めている間は Window に「移動中」の印) 検収済。F4 (sim ⇔ ネイティブ版、ブラウザ版 ⇔ ネイティブ版。画面の大きさが違えば `on_resize` の後に `on_restore`。呼ぶメソッドの名前をイメージに入れ、着いた側は足りない名前を教えるだけで、`.app.toml` の `requires` に書いた名前だけで断る) 検収済。mruby の VM で動くアプリを止めて状態をイメージに書き、別の VM・別のプロセス・別の端末で続ける。原理検証は別リポジトリ mruby-checkpoint で済み、ここはそれを Family mruby に入れる段。アプリを書く側の決まりは `movable_apps.md` 〔29 files〕
- `cloudflare/` [Cloudflare の Durable Object で Family mruby を動かす](cloudflare/plan.md) — **進行中** (2026-12-31) ブラウザ版の土台を分岐させ、スレッドなし (fiber) の wasm で OS を丸ごと動かす試作。E1 済 (Node.js でデスクトップとアプリが動いた、report/e1.md)。E2 済 (別のプロセスで続きから動く、report/e2.md)。E3 済 (手元の workerd の DO で動き、2 つのブラウザから操作できた、report/e3.md)。G1 済 (2 人が 1P・2P の席に着いて対戦できる、report/g1.md)。S1 済 (誰も開いていなくても `sleep` の時刻に起きて続く、report/s1.md)。S2 済 (Linux 版で動いているアプリが、`sleep` の途中でクラウド側へ行き、留守番をして帰ってくる、report/s2.md。Tab5 の実機でも往復した、report/s2_tab5.md)。G2 済 (「音を出す」を押したブラウザで鳴る、report/g2.md)。E4 (Cloudflare に置く) はユーザの判断を待つ 〔17 files〕
- `codebase_tidy/` [アプリの書き方とリポジトリの置き場の整理](codebase_tidy/plan.md) — **完了** (2026-11-15) アプリの決まった書き方 (末尾の起動コード・座標の足し算・FmrbApp のクラスメソッドの混在・古い契約の残り) と、二重管理のヘッダ、置き場の名前 (tool/tools・試験用アプリ・prebuild_scripts・lib/add・config) を整える。段ごとに、利用者に見える選択は選択肢で決めてから進める 〔14 files〕
- `commentary/` [麻雀の実況 (PC の実況アプリ、宣言の声、AI のひとこと)](commentary/plan.md) — **計画済** (2026-10-23) ゲームホストの観戦用の様子 (GS14、手牌入り) を読んで、麻雀を実況する。まず PC の実況アプリ (ブラウザで卓を見る、決まりの実況、声)、つぎに AI のひとこと、端末の麻雀アプリの宣言の声 (WAV)。観戦者が増えたら、文章づくりをサーバへ移す 〔17 files〕
- `config_layout/` [config/ を機種ごとの dir にまとめる](config_layout/plan.md) — **完了** (2026-12-12) C1 済 (report/c1.md): 機種ごとの物は config/boards/<機種>/ へ。区画の表は sdkconfig.defaults が名前で指すので config/ 直下に残した 〔3 files〕
- `console_terminal/` [asterism-console の Terminal (ブラウザから CLI で操作する)](console_terminal/plan.md) — **進行中** (2026-11-08) VT1・VT2 に着手 (instruction_vt1_vt2.md)、未確定事項は 2026-11-08 に決定。 console のページに端末を置き、asterism gem の CLI と同じコマンドを、console のログインと権限と記録の下で打てるようにする。サーバの OS のシェルは出さない。段は VT1〜VT4 〔3 files〕
- `corep4x/` [M5Stack CoreP4X を Modern の仲間に足す](corep4x/plan.md) — **進行中** (2026-12-10) C0〜C3 済。develop に取り込み (リリースはまだ)。次のリリースで Web Installer から焼ける (installer とサイトは作業ブランチ feature/corep4x を、リリースのときに main へ)。残り: SD の抜き差しの検出の向き、マイク、Asterism 〔9 files〕
- `desktop_icons/` [デスクトップにアプリのアイコンを並べる](desktop_icons/plan.md) — **進行中** (2026-10-24) 代表的なアプリをデスクトップの背景にアイコンで並べ、ダブルクリック (タップ) で起動する。DS1 で実装 (sim・ブラウザ版で確認済)。DS2 (2026-10-24、report/ds2.md) で既定の先頭にランチャー、既定の組をランチャー・エディタ・Shell・File Manager・FlappyDemo・BASIC app demo・Breakout.py・NSF Player に、ランチャーの「デスクトップに置く / 外す」はアイコンの右クリックのメニュー (D) へ、読み直しはタイトルバーのボタン (F5)、右上に閉じるボタン。残りは Tab5 のタップ確認と実機の内蔵 RAM 比較 〔4 files〕
- `desktop_vm_growth/` [デスクトップの VM がアプリの起動・終了ごとに増える](desktop_vm_growth/plan.md) — **進行中** (2026-12-17) M1〜M3 済。案 A を入れ、基準の関係のない増えはスプライトの新しい API の代価 (VM ごと +0.5〜0.8KB、残す) とスプライト 1 つごとの ivar (減らした)。残りは戻るたびの約 33KB のごみの出どころ 〔7 files〕
- `dev_remote_ctl/` [WiFi 経由の開発用リモート制御(アプリ起動 / kill / 一覧)実装計画](dev_remote_ctl/plan.md) — - 〔3 files〕
- `device_check_backlog/` [実機の確認が溜まっているもの (Tab5 / Retro)](device_check_backlog/plan.md) — **計画済** (2026-12-31) Tab5 は全部済 (2026-10-18)、残りは Retro (3.9.0 での結果は [report/retro_20261231.md](report/retro_20261231.md))。 P4-Nano (NARYAv4) と sim で確認した変更のうち、Tab5 と Retro (S3) の実機でまだ動かしていないものの一覧。実機をつないだ日にまとめて確認する (ユーザ決定: 後日) 〔3 files〕
- `device_info/` [端末の状態を WiFi で読む (メモリ・ストレージ・版)](device_info/plan.md) — **実装済、実機の確認待ち (report/p1.md)** (2026-12-15) `/app/list` にアプリごとのメモリ、`/sys/info` に端末全体。AI 開発の道具の device ps・info で表に出す 〔3 files〕
- `direct_boot/` [まっすぐ起動する (ロゴ・BGM を省く / 全画面アプリへ直行)](direct_boot/plan.md) — **完了** (2026-09-03) `boot_splash` と、全画面の `startup_app` 〔1 files〕
- `editor_debug/` [FM-EDITOR オンデバイスデバッガ検討・実装方針](editor_debug/design.md) — - 〔3 files〕
- `editor_ja/` [エディタ日本語対応計画: 子供が使える編集環境](editor_ja/plan.md) — - 〔7 files〕
- `editor_multi_file/` [エディタで複数のファイルを同時に開く](editor_multi_file/plan.md) — **進行中** (2026-11-18) エディタは Spinel の制約 (同じプログラムは 1 つだけ) で同時に 2 つ起動できない。代わりに 1 つのエディタの中で 5 つまでのファイルを開き、タブの行で切り替える。外 (ファイルマネージャ・デスクトップ) から開いたファイルは、動いているエディタに渡して追加で開く。AI 連携 (doc/ai_coding) がエディタを外から読む・書く口も M3 で作る。M1〜M3 済 (ブランチ editor-multi-file、develop へは未取り込み。report/m1〜m3.md)。P4-Nano でタブの行と切り替えを確認。仮決めは 2026-11-18 にユーザが確定 (6 章)。P4-Nano でユーザが基本の動きと Alt のキーを確認 (2026-11-18)。残り: develop への取り込み、UI の細かい改善 (別途相談) 〔7 files〕
- `editor_overflow/` [エディタに長く打つと、メモリの管理のリストが壊れて落ちる](editor_overflow/plan.md) — **完了** (2026-12-18) 落ちる件はプールのハンドルの回り込み (E1)。大きい文書で案内が出ない件は空きの断片化 (E2)、待ちは解析を 1 回にし行番号を 2 分探索にして元の約 1/3 (E3・E3b)。上限 32KB はそのまま (ユーザ決定) 〔7 files〕
- `editor_serious_mode/` [エディタ本気モード計画: 全画面・高解像度・高速化](editor_serious_mode/plan.md) — **完了** (2026-09-28) 段階 1-4・6 完了。段階 5 (640x360 全体切替) は、全画面のアプリだけを 640x360 にする doc/fullscreen_hires で置き換えて閉じた 〔11 files〕
- `editor_ti/` [エディタ型推論統合 (picoruby-ti) 計画](editor_ti/plan.md) — - 〔21 files〕
- `error_jump/` [エラーの表示から、問題の行をエディタで開く](error_jump/plan.md) — **完了** (2026-12-24) Ruby のアプリがエラーになったとき、エラーの Window に「問題の箇所を見る」ボタンを出し、押すとエディタがそのファイルのその行を開く。P1 (実装)・P2 (P4-Nano) 済。P3 (エラーの Window が開いている間のキーフォーカス) もネイティブ版と P4-Nano で確認済み 〔6 files〕
- `eval_irep_leak/` [eval がコンパイルしたコードを GC で返す](eval_irep_leak/plan.md) — **進行中** (2026-12-07) 直しを入れ sim・P4-Nano で増え方 0 を確認 (lib/upstream/patch/picoruby-eval)。3.4.0 に入れる。残りは dungeon_tale 側 〔1 files〕
- `file_helpers/` [File.read・File.write・File.foreach などを足す](file_helpers/plan.md) — **進行中** (2026-12-09) F1 済 (8 メソッド、本体 54 か所を置き換え、内蔵 RAM 0・VM +264〜400 B、report/f1.md)。develop に取り込み済み (2026-12-09)、出すのは次のリリース 〔2 files〕
- `file_selector/` [ファイル選択を使いやすくする](file_selector/plan.md) — **完了** (2026-12-26) アプリが頼んで出すファイル選択 (Open / Save) と File Manager を使いやすくする。段 1・段 2 は実装済みで P4-Nano でも確認、段 3 (左に場所の欄、report/f2.md) も実装し、P4-Nano で目視まで済み。Tab5 にも書き込み済み 〔5 files〕
- `flash_layout/` [storage を減らし、日本語フォントを専用の区画へ移す計画](flash_layout/plan.md) — **実装中** (2026-11-16) F0〜F4・F2b 済、P4-Nano での確認待ち (F4 でファームの区画の空き 8% → 21%)。P4 の 16 MB はファームの区画 (7.94 MB、空き 8%) と storage (8 MB、使用 6.3 MB) で埋まっていた。試験用のアプリを storage に入れず WiFi で送る形にし (F1)、画像と音を小さくし (F2・F3)、空いた分で storage を縮めて日本語フォントの専用の区画を作る (F4)。ファームから約 1.2 MB が抜け、焼く時間とファームの区画の空きが良くなる 〔9 files〕
- `flash_write_flicker/` [フラッシュへの書き込みで画面が青くちらつく件 (P4)](flash_write_flicker/plan.md) — **完了 (NARYAv4)** (2026-10-02) 原因はアンダーランではなく、4 KB の消去の間 (33-49 ms) キャッシュと割り込みが止まり、DPI の送り出しを 1 フレームごとに再開する割り込みが動けないこと。CONFIG_SPI_FLASH_AUTO_SUSPEND で抜けたフレーム 0、静的な D/IRAM +76 B。ユーザの目視で解消を確認し採用。Tab5 はチップの確認待ち 〔3 files〕
- `fmrb_basic/` [FMRuby BASIC 実装プロジェクト 共通指示書](fmrb_basic/00_common.md) — - 〔31 files〕
- `followups_2026_12/` [12 月の調べで残った 5 件の片付け](followups_2026_12/plan.md) — **完了** (2026-12-18) 5 件を片付けた。id の一周・.deb のパス・歩き始めの 0 px は直した。tour は全部同じ位置のまま (ユーザ決定、Lua のずらしは戻した)。sprite・tilemap の mrblib は使うときに読む (使わないアプリ -3.5KB、使うアプリ +1.1〜1.5KB を受け入れ) 〔5 files〕
- `frameless_window/` [枠なしの GUI アプリ (アバターのような形のある Window)](frameless_window/plan.md) — **進行中** (2026-11-10) W0 済、次は W1 (ユーザ: 指示なしで行けるところまで。未確定事項は親の仮決めで進め、後でユーザが見直す)。 枠とタイトルバーを持たず、透ける地の上に絵だけを見せるアプリを、FmrbApp の決まった口で書けるようにする。カーネルの「上の 11 行はタイトルバー」の扱いを toml のフラグで変え、どこを掴んでも動かせるドラッグをカーネルが受け持つ。着手はユーザの指示で 〔11 files〕
- `fs_kill_hang/` [ファイル操作中のアプリの kill でファイル操作が止まる件](fs_kill_hang/plan.md) — **完了** (2026-09-29) K1: 強制 kill でファイル・registry・MicroPython の錠を持ったまま消し、終わったアプリの開きっぱなしのファイルを閉じる。K2: Spinel の File と Lua の io も file HAL 経由にして同じ守りを効かせ、強制 kill で Lua の lua_close を呼ばない (二重解放の修正)。sim と P4-Nano で確認 〔5 files〕
- `fullscreen_hires/` [全画面の高解像度モード (P4 系とブラウザ版)](fullscreen_hires/plan.md) — **進行中** (2026-10-16) **H0-H4 完了・ユーザの目視で合格 (NARYAv4 とブラウザ版)**。H5 で Modern の Linux sim も対象にした (report/h5_sim.md)。全画面の高解像度の自動切り替え、入力の追従、エディタのフォント 8/12/16、遠隔デスクトップの追従、表示側の守り。残りは Tab5 の実機確認のみ。切り替えの瞬間の一瞬の乱れは保留 (report/h1.md 6 章) 〔12 files〕
- `game_tiles_sprites/` [ゲーム向けのタイルとスプライトの改善](game_tiles_sprites/plan.md) — **進行中** (2026-12-15) 見下ろし型 RPG (family-mruby-apps の rpg_demo) を TileMap・TileRing・スプライトで作って当たった本体の制限と、その改善案 〔11 files〕
- `gfx/` [Canvas Viewport スクロール (SET_CANVAS_VIEWPORT) — P4/PPA 活用](gfx/gfx_canvas_viewport_scroll.md) — - 〔2 files〕
- `gfx3d_gpu/` [3D の塗りを PC とブラウザで GPU に描かせる](gfx3d_gpu/plan.md) — **構想** (2026-12-28) `fill_mesh`・`fill_meshes` などの 3D を、PC 版では OpenGL、ブラウザ版では WebGL でも描けるようにする案。カメラに `renderer: :gpu` を付けて選ぶ。高い解像度の 3D を見せたいアプリが出るまで作らない 〔1 files〕
- `headless_s3/` [Mini: デスクトップなしの単一アプリ構成 (ESP32-S3、AtomS3R・StickS3・StopWatch)](headless_s3/plan.md) — **進行中 (H3・M3s・S1 まで完了)** (2026-11-25) 画面と操作卓を持たない市販の小型機 (最初は M5Stack AtomS3R) を、単一のアプリだけを動かす Family mruby として Asterism の網に参加させる。開発は WiFi 越し (遠隔のファイル転送・起動) と Asterism の system オブジェクト 〔23 files〕
- `hosted_mempool/` [ESP-Hosted の転送バッファの溜め込みをやめる](hosted_mempool/plan.md) — **完了** (2026-10-06) P4 の WiFi の通信で内蔵 RAM が戻らなくなる件。ESP-Hosted の mempool を切った (CONFIG_ESP_HOSTED_USE_MEMPOOL=n、採用済)。内蔵 RAM は戻り、細切れも減り、速さは変わらない。Tab5 の確認は device_check_backlog 〔3 files〕
- `html_export/` [アプリを 1 つの HTML に書き出す](html_export/plan.md) — **進行中 (P1 まで完了)** (2026-12-31) 自作のアプリを入れた HTML を作り、開くとそのアプリが始まる。P1 (手元のコマンドでの試作) の結果は report/p1.md、P2 (スタジオの画面) はユーザの判断待ち 〔3 files〕
- `hw_resources/` [HW の資源をアプリに開放する (GPIO・I2C・ADC・PWM・UART) 計画](hw_resources/plan.md) — **計画済** (2026-11-14) ピンとバスの持ち主の管理を本体の C の 1 か所に作り直し、GPIO・I2C・ADC・PWM・UART を、PicoRuby の上流と同じ書き方のクラスで Ruby から使えるようにする。端子は基板ごとの TOML で名前を付ける。型定義からの生成 (doc/wasm_apps の W4a) の後に全言語へ出す。H0 (調べ) 済、実装はアプリの API の整理 (doc/codebase_tidy) の後 〔2 files〕
- `idf6_migration/` [ESP-IDF v6 への移行 (sim をネイティブ版に置き換えて進める) 計画](idf6_migration/plan.md) — **構想** (2026-11-04) IDF 6 の Linux 版 (preview) の上流の不具合が移行の最大の壁だったので、ESP-IDF の Linux 版で作る sim をやめ、IDF を使わないネイティブ版を sim の代わりに位置づけてから、実機のビルドだけを IDF 6 へ移す。着手の時期は未定 〔1 files〕
- `imu/` [P1: six-axis sensor (BMI270) on Modern](imu/report/p1.md) — - 〔1 files〕
- `iot_demo/` [ゲーム以外の IoT 連携のデモ (アイデア)](iot_demo/ideas.md) — **アイデア** (2026-10-19) Asterism の認証の仕組み (証明書・ACL・役割・期限つきの招待・部屋) がしっかりしてきたので、ゲーム以外の IoT 連携のデモを強くしたい (ユーザ)。「誰が・いつまで・何をできるか」が目に見えるデモが映える。まだ計画ではない: 進めるときに plan.md を書く 〔1 files〕
- `iram_reduction/` [内蔵 RAM の削減 (第 2 弾)](iram_reduction/plan.md) — **進行中** (2026-10-01) **R1・R2 完了** (TAB5 / NARYAv4 約 -48KB、S3 -16KB)。**R3 完了** (2026-09-29 検収): 静的な D/IRAM は TAB5 -2,312 / NARYAv4 -2,384 / S3 -1,832。sdkconfig の見積もり表は report/r3.md 3 章 (条件の軽い組で P4 -5.5KB / S3 -14.0KB、heap と FreeRTOS まで足すと P4 約 -23.6KB / S3 -28.1KB)。SPINEL_PIN は fmrb-ext 654c9fd5 に更新済み。sdkconfig は RMT だけ採用 (2026-10-01) 〔7 files〕
- `kanji_input/` [漢字変換 (辞書を SD に置く)](kanji_input/plan.md) — **進行中** (2026-11-17) K0〜K6 済、4 MB の辞書を優先 (2026-11-17)、残りは実機の確認とリリースへの添付 (ユーザの指示で)。 ユーザ: 指示なしで行けるところまで (未確定事項は親の仮決め、後でユーザが見直す)。 ESP32 (S3・P4) の端末で、かな入力から単語ごとに漢字へ変換する。辞書は配りやすいライセンスのデータから生成して SD に置き、flash の書き込みを増やさない。候補は端末のフォントで出せる字だけにし、フォントにある漢字はどれも変換で出せるようにする。ブラウザ版はブラウザの IME、ネイティブ版は Linux の IME (L12b) 〔16 files〕
- `lazy_gem_init/` [gem の初期化を使うときまで遅らせる (mruby #8066 の取り込み)](lazy_gem_init/plan.md) — **完了** (2026-12-25) #8066 を取り込み、16 gem を初めて名前を使ったときに初期化する。最小のアプリの起動時の VM は 450,720 → 218,384 B (−51.5%)、sim でも各アプリ −0.17〜0.24MB。端数は揺れの範囲。移せるアプリは全部を先に初期化する (今はこのまま、ユーザ決定) 〔9 files〕
- `lean_printf_all/` [自前の C の printf の仲間を全部 fmrb_snprintf に寄せる](lean_printf_all/plan.md) — **計画済** (2026-12-12) 自前の C に残る newlib の snprintf / vsnprintf (351 か所) を fmrb_snprintf に置き換え、使ったら止める検査を足す。浮動小数点は別の関数に分け、他の呼び出しのスタックを増やさない 〔1 files〕
- `line_batch_3d/` [線をまとめて描く・3D の線画](line_batch_3d/plan.md) — **進行中 (P0・D1・L1〜L5 済)** (2026-12-28) 線をまとめて 1 つの命令で描く draw_lines と 3D の線画。P0 で、アプリと描画側が同じコア 1 で動くこと、esp-dsp より素の C の整数が速いことが分かった (report/p0.md)。D1 で P4-Nano と Tab5 の消去と present の写しを PPA にし、on_update の上乗せが約 11 ms → 0.1〜0.6 ms (report/d1.md)。L1 で draw_lines を足し、P4-Nano の 426x240 で 30 fps に入る線が約 160 → 約 300 本 (report/l1.md)。L2・L3 で 3D の形・カメラ・投影を core の C の整数で足し、vector_wing に近い約 250 本の場面が P4-Nano・Tab5 で 30 fps に入る。30 fps に入る線は P4-Nano 約 1000 本、Tab5 約 800 本 (report/l23.md)。L4 でカメラの霧・面の裏の線を省く・外接球で形ごと画面の外を省くを足した (既定は今のまま、描画側と通信プロトコルは変えていない。report/l4.md) 〔13 files〕
- `linux_native/` [Linux 機で動く Family mruby (Cardputer Zero・HDMI・小型 PC のコンポジタ)](linux_native/plan.md) — **進行中** (2026-10-30) L16 (行数の多い Linux のファイルを節ごとに分ける、動きは変えない) 検収済 (46310f17)。L15b (L15 の残件: 角を空ける・MicroPython の印・アイコンの一覧の hidden) 検収済 (2d38a5f5)。L15 (VM の確認で見つけたものの直し: 既定のアプリ・Window の切り抜きの補強・残る記録・リサイズの三角・Flappy・Linux のショートカット) 検収済 (b63175b0)。L14 (PC の Wi-Fi・Bluetooth・音量・通知・画面の共有・落ちたときの起こし直し) 完了 (1999c103)。L13 (PC の最大化・Super + 矢印・画面ロック。全画面・鏡・明るさはユーザ判断でやめた) 完了 (8558f302)。L12b (PC は Family mruby のアプリにも Linux の IME、コンポジタは input-method-v2・text-input-v3、sdl は SDL の IME、無ければ今のかな入力) 完了 (7b60baa7)。L12a (全端末に共通のクリップボード、PC は Wayland の選択と SDL、ブラウザ版はブラウザのクリップボードとつなぐ) 完了 (326ab3b4)。L11 (知らない種類は Linux の既定のアプリ、右クリックの「Linux のアプリで開く」、関連付けの表に `linux`・`linux:<id>`) 完了 (b3e0d804)。L7d (File Manager と /mnt の小さな直し) 完了 (9713c082)。L9e (PC の全画面: エディタは画面の大きさ、`fullscreen_hires = true` のアプリは 640x360 を整数倍で真ん中に、コンポジタの小さな直し) 完了 (4842976f)。 L1・L2・L2n・L3a・L3c・L4・L5a・L6・L7・L7b・L7c・L10・L8 完了 (x86_64・SDL で起動、hosted/ に wasm と共有の土台、ファイルの振り分け、機種の定義と fbdev・DRM・evdev・ALSA、MCP の native_* と回帰の道具、ネットワークと Zenoh、.deb とパッケージ版の決まり、320x170 のキーボード専用のデスクトップ、OS のサービス、PC のログイン画面の入口 (cage) と /mnt の Linux のファイル)。L7 の VM (Kubuntu) での確認はユーザ。次は実機が来たら L0・L3b・L5b、L9b (ランチャーの「Linux」の区分、一覧からの起動、Xwayland の遅延起動、ログイン画面の入口をコンポジタに) も完了: VirtualBox の Kubuntu 26.04 でユーザ確認済 (2026-10-27: ログイン画面の入口から起動、Linux の区分、Konsole、重なり、xeyes、Exit でログイン画面へ。VMSVGA では GLES で画面が黒く、設定ファイルに pixman と矢印のソフト描画を書いて動いた。親の Window に付いたダイアログが枠なしで一番上に出て絵の外へはみ出す不具合あり)。L9c (親を持つダイアログを枠つきで親の上の真ん中に、メニューを絵の矩形の中に収める、VM と分かれば session が自分で pixman と矢印のソフト描画に切り替える) も完了: VM で見た枠なしの Window はダイアログでなくメニューで、制約の箱が無かったのが原因。L9d (コンポジタでは Family mruby の画面を「出力 ÷ 2」にして出力を埋める (1280x800 なら 640x400、縦長と小さい出力は 426x240)、全画面のアプリは 426x240 を最大の整数倍で真ん中に、Linux の Window の四隅を透かす、「Linux」の区分はペンギン・共通の印は Window の絵、keyboard_layout = "auto" で Linux の配列に合わせる) も完了: 高解像度の全画面 (640x360) を広い画面で 2 倍で出すかはユーザの判断待ち (今は 426x240 で出る)。続けて L9e (PC の高解像度の全画面はデスクトップと同じ解像度の全画面に、コンポジタの小さな直し)・L7d (File Manager と /mnt の小さな直し、特殊なファイルは出すが開かない)・L11・L12a・L12b を順に進める (2026-10-28 ユーザ決定、実装中)。その後 L11 (Linux のファイルを Linux のアプリで開く)。その先に、毎日使える環境 (Omarchy と並ぶ所) を目標に L12 (日本語入力とコピーと貼り付け、ESP32 の端末との共存を相談してから着手)・L13 (Window と画面)・L14 (設定と丈夫さ) を置く (2026-10-27 ユーザ)。L9a (Linux の Window を代役のアプリで Family mruby の Window として扱う、自由に前後、終えるときは閉じるよう頼んでから止める、`rake regress:wl` を regress:full に) も完了。L8 (コンポジタの試作、linux_pc_wl) も完了: GPU の描画 (GLES) は WSL2 で試せず、GPU のある Linux 機で確認が要る。L10 (Shell の `!` で Linux のコマンド、pty の口は fmrb_platform_sys に) も完了。L7b (右上の電源ボタン、確認のダイアログは Enter・Esc で答える) は NARYA v4 の実機でも確認済 (HDMI の印の見た目もユーザ確認済、Retro の NTSC は未確認)。L7c (File Manager の削除の前に確認、mouse はダイアログ、keys は下の 1 行) も完了。Linux の上で動く Family mruby を 3 つの形で作る: (1) Cardputer Zero 単体 (320x170・キーボードだけ)、(2) Cardputer Zero の HDMI 出力 (USB のマウス・キーボード)、(3) Linux PC のコンポジタ (GPD の UMPC)。(1)(2) は公式の App Store で配る。1 つの土台と受け口の組み合わせで作り分け、形ごとの独自開発をしない 〔64 files〕
- `mic_spectrum/` [計画書: Tab5 マイクの周波数分析デモ + FFT エンジン比較](mic_spectrum/plan.md) — - 〔5 files〕
- `micropython/` [MicroPython ゲスト VM 取り込み計画](micropython/README.md) — - 〔24 files〕
- `midi/` [Family mruby MIDI 対応 検討メモ](midi/README.md) — - 〔23 files〕
- `modern_resolution/` [P4-Nano の画面を 640x360 にする (解像度を切り替えられるようにする)](modern_resolution/plan.md) — **進行中** (2026-11-18) P4-Nano (NARYAv4、HDMI) のデスクトップを、今の 426x240 (3 倍) から、エディタの全画面で使っている 640x360 (2 倍) を既定にする。Tab5 は 426x240 のまま。解像度は簡単に切り替えられるようにする。R0 (調査と計測) 済: 640x360 はデスクトップだけで 1 フレーム約 42 ms (426x240 は約 27 ms)。合成の手当て (R0b) 済: 426x240 は 27.4 → 約 20 ms、640x360 は 41.5 → 約 25 ms で、既定にする線 (手当ての前の 426x240 より遅くならない) は場面 1〜4 の平均で合格 (report/r0b.md)。残りの時間の 2/3 は拡大して出す SRM (16.7 ms)。さらに速くする調査は今は行わず課題に残した (doc/reference/TODO.md、成果の一枚は doc/reference/display_frame_time.md)。R1a 済: Config の「画面の解像度」で 426x240 / 640x360 を選べる (既定は 426x240)、Shift を押したまま起動すると 426x240 (report/r1a.md)。R1b 済: 640x360 のデスクトップで、属性の無い全画面のアプリの間だけ 426x240 に切り替わる。どの大きさでも描けるアプリは `.app.toml` の `fullscreen_any_size = true` で外す (report/r1b.md)。ユーザが P4-Nano の HDMI で 640x360 を確認 (問題なし。戻り道の Shift は押しっぱなしでは効かず連打で効いた)。R2 済: P4-Nano の既定は 640x360、戻り道は起動中の Shift の連打 (押しっぱなしを読む作りも入れたが、ユーザの実機確認では連打だけが効いた。この形で受け入れ。report/r2.md)。R0〜R2 済 〔11 files〕
- `mouse_wheel/` [マウスホイール対応 検討と計画](mouse_wheel/plan.md) — **進行中** (2026-12-31) **W1 完了** (ブラウザ・sim で実測)、**W2 完了・NARYA v4 実機で確認済** (report/w2.md)。W3 完了 (report/w3.md)、W5 (HID Inspector) は実装済みで実物のマウスは未確認。残りは W4 (nsf/smf と修飾キー) 〔5 files〕
- `multivm_app/` [多重 VM アプリ構想: 巨大 Ruby アプリをマイコンで動かす](multivm_app/plan.md) — - 〔3 files〕
- `naryav4/` [NARYA v4 (ESP32-P4 + HDMI 出力) 対応計画](naryav4/plan.md) — **進行中** (2026-12-25) P0-P4 完了。**P6 完了: 青ちらつき (DSI アンダーラン) は DSI フレームバッファの先頭を 4KB 境界に揃えて解消** (report/p6.md、ユーザ目視で確認)。帯域ではなく揃いが原因だった。**最終の基板は Stamp-P4 + Stamp-AddOn C6 で作る** (2026-12-25 ユーザ。無印 ESP32 の案は取りやめ)。古い版のチップでも映像の信号は作れた (report/p7_rev1_signal.md)。残り = ユーザ確認とモニタ相性 〔12 files〕
- `native_lib/` [C のライブラリを後から入れる gem (QR コードの読み取り quirc から)](native_lib/plan.md) — **進行中** (2026-12-27) C のライブラリを機械語にして gem に入れ、SD か内蔵の storage から PSRAM に読み込んで、薄い Ruby のラッパーから呼ぶ。最初の題材 quirc が sim・P4・S3 の端末で動いた (L1〜L3 済、report/l1l2.md・l3.md)。`gem install` で入る (L4)。残り: develop への取り込みと公開 〔4 files〕
- `nsf_player_v2/` [NSF プレーヤの改修 (フォルダ・切り替え・曲の終わりで次へ)](nsf_player_v2/plan.md) — **進行中** (2026-11-08) N1・N2 実装済・develop に取り込み、GPD でユーザ確認済 (2026-11-08)。残りは Retro の実機 (WROVER の CPU) の確認 (report/n1_n2.md)。 開くフォルダを選んで覚える、演奏中の別の曲は止めて鳴らす、曲の終わり (無音・ループを数周・時間の上限) で次へ。ループの検出は音源の側 (graphics-audio) 〔2 files〕
- `p4_display_flicker/` [計画書: Tab5 (ESP32-P4) 表示ちらつきの根本修正](p4_display_flicker/plan.md) — - 〔6 files〕
- `p4_transfer_crash/` [P4 でファイル転送の直後に core 0 が落ちる件](p4_transfer_crash/plan.md) — **完了** (2026-10-07) 原因は P4 での CONFIG_SPI_FLASH_AUTO_SUSPEND の既定の方式 (中断の完了を固定の時間で待つ)。消去・書き込み中のキャッシュの取り込みがときどきバスのエラーになり、どちらのコアでも access fault になる。**CONFIG_SPI_FLASH_AUTO_CHECK_SUSPEND_STATUS=y を NARYAv4 の defaults に採用 (ユーザ承認、6fe8f050)**。計装なしで 64 KB の put 15 回・352 KB 3 回とも 0 回。保存のちらつきが戻っていないことをユーザが目視で確認 (2026-10-07) 〔3 files〕
- `p5/` [P5 — Processing/p5.js 互換描画 API](p5/README.md) — - 〔2 files〕
- `partial_present/` [画面の変わった所だけを合成して出す (調査)](partial_present/plan.md) — **完了** (2026-12-25) P4 の表示で、変わった矩形だけを合成・拡大して出す形。試作 (ブランチ proto/partial-present) は、P4-Nano の試した場面で全面の拡大と全画素一致し、時計・打鍵は 27 ms から約 2 ms (report/s2.md)。もとの実装とその場で切り替えられ、Tab5 でも違い 0 (report/s3.md)。Retro の描画側の試作も違い 0 で、操作なし 25.9 → 0.4 ms (report/r1.md)。3 機種とも部分描画を既定にすると決まり、develop に組み込んだ (report/d1.md)。3 機種とも、この形を実機でユーザが見て確認した (2026-12-25)。決まりは doc/reference/partial_present.md。しくみの図解は explainer.html 〔12 files〕
- `pico_aot/` [mruby-pico-aot: 数値計算のメソッドだけを端末の上で機械語にする](pico_aot/plan.md) — **進行中 (独立したリポジトリ・Modern の既定オン・アプリとゲームへの反映まで済。改善はこれから)** (2026-12-23) 印を付けた Ruby のメソッド (整数・float32・配列だけを使う計算) を、書き込みなしで機械語にして mruby から呼ぶ。P4 が先、次に S3。Spinel は改造せず小さなコンパイラを新しく作り、最後は独立したリポジトリにする。M0 で、PSRAM の機械語が P4 で動き、検査ありの FFT が mruby の約 110 倍と確認。言語の仕様は language.md。M1 (PC のコンパイラ) も済み、手書きの C とほぼ同じ速さで、題材 3 つと乱数 2,400 本が mruby と一致。M2 (mruby とのつなぎ) で、P4-Nano の vector_wing の写しの計算が 33.8 → 10.7 ms。M3 の 1 段目 (検査を減らす最適化) で FFT Q15 が 1.89 → 1.17 ms。2 段目で、GCC を使わない自作の生成部が言語の全部を機械語にし、P4-Nano で FFT Q15 が 1.20 ms、float32 のレイキャストが 14.1 → 0.11 ms。3 段目で、端末が起動のときに自分で機械語を作る (PC で作った物と同じ、vector_wing で起動が 159 ms 延びる)。実際のゲーム 3 本では 1 こまが 1.2〜2.4 倍速く (raycaster 31.8 → 13.3 ms)、照合の違いは 0。`require` した先の印も効く (report/require.md)。S3 でも PSRAM の機械語が動き (report/m4a.md)、次は Xtensa の生成部 〔24 files〕
- `picorabbit/` [PicoRabbit (Tab5) の拡張計画](picorabbit/plan.md) — **完了** (2026-09-26) P0-P4・P6-P9 完了 (P8 = 動画 .mjpg、Tab5/wasm/sim 検収済。P9 = 背景 PNG + 行サイズ、Tab5 実機も確認済)。P5 (見せ場) は任意として残す 〔19 files〕
- `picoruby_sync/` [上流の picoruby・mruby に追従する](picoruby_sync/plan.md) — **進行中** (2026-12-10) Y1〜Y6 済、3.5.0 で公開 (2026-12-09)。Y7 (3.5.1): Prism 2 でアプリのコンパイルがスタックを溢れさせた件を直して公開。一連で得た知見は「追従で得た知見」の章。残件 (低優先度) は末尾 〔35 files〕
- `picoruby_web/` [PicoRuby で、ブラウザだけで完結する環境](picoruby_web/README.md) — **凍結** (2026-12-16) 別のリポジトリ fmruby-web (同じ family-mruby の下、手元は ~/fmrb/family-mruby/fmruby-web) へ移した。計画はそちらの doc/plan.md 〔1 files〕
- `pictures/` [絵の扱いの汎用化 (読む・書き直す・拡大して描く・置き場の管理)](pictures/plan.md) — **進行中** (2026-11-21) アプリごとに書かれている絵の処理を、描画側・絵の gem・FmrbGfx の 3 つの層の汎用の部品に移した。P0〜P4 済 (透明を 0x01 に、拡大と縮小の命令、画素からスプライトの絵、`BMP332.info`・`to_png`、`draw_picture` の置き場、チャット・ビューワー・スプライトエディタ・App Store を移した。link 7・GA 3.2.0)。develop に取り込み。残りは実機 (Retro は S3 と WROVER の焼き直しが要る) と、アプリの書き方の skill への追記 〔10 files〕
- `present_pacing/` [present が描く側の遅れを待つ](present_pacing/plan.md) — **進行中** (2026-12-23) canvas ごとに 2 こままで。終わった回数を描く側の返事に載せ、全機種で同じ動きにする。Retro の実機でも遅れがたまらないことを確認。残りは Retro の軽いアプリの間隔の前後 〔3 files〕
- `psram_lazy/` [PSRAM を使うときに取る](psram_lazy/plan.md) — **完了** (2026-12-19) L1 済。P4-Nano の起動後の PSRAM free +3.1 MB、Window は大きさの分だけ取る 〔3 files〕
- `rack_server/` [端末で Rack の Web アプリを配る (fmruby-web の R5)](rack_server/plan.md) — **進行中** (2026-12-21) N1〜N14 済 (gem を公式の一覧に、アプリの依存で自動インストール、アプリも SD 優先、置き場の API、mqtt を上流の mruby-task-thread の上で、ブラウザ版・ネイティブ版の VM もページで、ブラウザ版で gem と Web アプリ、SD に隠れたアプリの片付け・ストアの分割、ストアのボタンを役割ごとに、スレッドとソケットのつなぎを picoruby-fmrb-thread-io に)。残りは実機の SD の抜き差しの確認と TLS の mqtt。 Modern の端末で config.ru と public/ のまとまりを配り、同じ LAN のブラウザで開けるようにする。まず sim で作り、実機はユーザが戻ってから 〔34 files〕
- `raycast_spinel/` [Raycaster の計算を Spinel gem 化する実装計画](raycast_spinel/plan.md) — - 〔2 files〕
- `rbs_types/` [RBS で型情報を言語と端末の間で共有する 構想](rbs_types/plan.md) — **構想** (2026-11-14) RBS の型定義を、端末の中の言語の間 (境界のバイト列)、端末の間 (Asterism の型の宣言)、ROS 2 の型に共通の元にする。整数と小数の幅の別名は決定済み。最初の試作 (RBS の記録型から Asterism の宣言、C の解析器) が通った。次の段は未定 〔1 files〕
- `regress_remote_board/` [実機の回帰の道具を USB ホスト PC の板でも動かす](regress_remote_board/plan.md) — **進行中 (R1 済、焼く形の確認が残り: report/r1.md)** (2026-12-09) regress:boot と regress:checkpoint の板の場面が、この PC に挿した板 (と usbip で借りた板) しか読めない。USB ホスト PC の上で動く local モードの板でも、道具どおりに流せるようにする 〔2 files〕
- `regression/` [回帰の確認を、安く・コマンド 1 つで](regression/plan.md) — **完了** (2026-11-17) RG1-RG6 と RG5 の案内 (CLAUDE.md・fmrb-dev-flow) まで済、最終報告は report/final.md。RG7 (2026-11-17): 画面の回帰 (regress:screens) を画素の全面比較から「上がる・エディタの 1 打鍵・アプリが開いて閉じる・落ちていない」の確認に絞った (report/rg7.md)。使い方の正は usage.md (この企画は閉じたが、usage.md は使い続けるのでこの場所に残す)。全部の道具を使った段の実測は次のリファクタリングで同じ集計を取る。| リファクタリングや機能の直しのたびに、サブエージェントが sim・ブラウザ版を立ち上げて画面を撮り、ゲームホストを手で動かして前後を見比べている (app_refactor の R4〜R6 で 1 段 30〜45 万トークン、その多くが確認の往復)。確認を「コマンド 1 つ、結果は短い要約」にして、トークンと人の手間を減らす (2026-10-25 ユーザ) 〔26 files〕
- `release_3_1/` [3.1.0 のリリース](release_3_1/plan.md) — **進行中** (2026-12-02) 3.0.0 (2026-11-07) の後の develop 全体を 3.1.0 として全機種に出す。きっかけは、Tab5 に入れた利用者が WiFi の設定とアプリからの UART を求めたこと。出す前に入れる直しの一覧と、確認の順。発火はユーザの指示を待つ。小さい直し 5 つ (UART の開き直しを含む) は report/r1.md 〔7 files〕
- `remote_debug/` [PicoRuby VM リモートデバッグ検討 (Bluetooth / VSCode)](remote_debug/vm_remote_debug_design.md) — - 〔9 files〕
- `remote_desktop/` [リモートデスクトップ機能 設計書 (ESP32-P4 / Modern)](remote_desktop/design.md) — - 〔1 files〕
- `remote_guard/` [WiFi の遠隔操作に制約を付ける計画](remote_guard/plan.md) — **進行中** (2026-11-16) G0・G1・G2 実装済 (G2 は 2026-11-16 の決定の追従まで済: スイッチは閉じるまで残る、登録は「PCを登録」の間だけ、OFF で接続を切る、トークンはハッシュで保存、`/mnt/sd` も書ける)・実機の確認待ち (report/g0.md、report/g12.md 8 章)。開発用の遠隔操作 (アプリの起動・終了、ファイルの読み書き、画面と入力) は今は無認証で、同じ LAN の誰でも使える。開発のビルドは読み書きを自由のままにし (鍵の読み出しも許して /home の退避を WiFi でできるように)、リリースのビルドでは書ける場所を絞り (G1)、端末の上で許可したときだけ開く (G2)。正式な経路は Asterism の認証に寄せる (G3)。SDK の利用者がリリースのファームでも端末で許可すれば wasm のアプリを送って試せる形にする 〔4 files〕
- `remote_shell/` [Console から端末に入るリモートシェル](remote_shell/plan.md) — **進行中** (2026-11-26) asterism-console の Terminal から、Asterism 越しに Family mruby の端末 (Tab5・P4-Nano・ブラウザ版) に入り、行ごとのコマンドでファイルの確認・出し入れとアプリの一覧・起動・停止をする。遠くにいる利用者のサポート用。段は R0〜R6、R0〜R4 済 (見る・変える・補完・権限・get・put。sim で全部通過)。TLS で大きい呼び出しが切れる通信の gem の不具合は直して取り込んだ。R5 は、重い回帰・ブラウザ版の通し・console 0.4.5 の準備・利用者向けの説明まで済 (report/r5.md)。残りは公開と、ESP32・VPS での通し 〔11 files〕
- `retro_store_fix/` [Retro の実機で見つかった不具合 (App Store と起動)](retro_store_fix/plan.md) — **完了 (A・B)。C は保留** (2026-12-25) App Store がメモリ不足で止まる件と、WiFi が切のとき端末ごと落ちる件を直し、Retro の実機で確認した。起動中に USB を挿すと落ちる件は、挿す時機が難しく再現の試験をしないと決めて保留 (2026-12-25 ユーザ) 〔2 files〕
- `robo_explorer/` [ロボットエクスプローラー: Pub/Sub で操作する二人羽織パズル](robo_explorer/plan.md) — - 〔3 files〕
- `ruby34/` [Ruby を 3.4 系の最新に上げる](ruby34/plan.md) — **進行中 (R5 だけ)** (2026-10-22) 手元 (WSL の rbenv) と asterism-console・asterism-games の image が、サポートの終わった Ruby 3.2.6 のまま。3.4 系の最新に上げる。手元とリポジトリはまとめて一気に、公開と VPS は許可を得て 1 回で 〔3 files〕
- `ruby_asterism/` [Asterism: 計画](ruby_asterism/plan.md) — **進行中** (2026-10-16) 異なる Ruby・機体・Web を一つのオブジェクトの網として扱う構想の実装計画。Z1 (sim)・Z2 (P4 実機、WiFi 越し)・Z3 (問い合わせ・生存の監視・ルータなしの直接の接続) 完了。A1 (遠くのオブジェクトの代理)・R1 (ROS 2 の最小の疎通)・R2 (ROS 2 のサービス)・R3 (メッセージ型の変換器)・C1 (CRuby 版) 完了 〔193 files〕
- `scroll_lab/` [スクロールの滑らかさを測るアプリ (scroll lab)](scroll_lab/plan.md) — **進行中** (2026-12-17) 端末とブラウザ版で残るスクロールの引っ掛かりを、条件を切り替えて数で測る試験のアプリで層ごとに切り分ける。F1・R1・R2 済 (表示の側の拍、ブラウザ版の待ち、rd_engine のマスの境目と描き足し)。残りは P4 のアプリの起き遅れ 〔13 files〕
- `scrollbar_style/` [スクロールバーの見た目を整える](scrollbar_style/plan.md) — **進行中** (2026-12-19) つまみの左右の隙間 (1 と 2 ドット) と、△の箱の右の線が Window の枠線と並んで太く見える件を直し、角ばった形を丸める。4 案を描き比べ、ユーザが C (箱なし・丸いつまみ・塗りの三角) を選んだ 〔7 files〕
- `sdk_refresh/` [family-mruby-sdk を 3.1.0 の境界に合わせて作り直す](sdk_refresh/plan.md) — **進行中** (2026-11-30) SDK (family-mruby-sdk、0.1.0) の境界の定義は 11/16 のもので、本体 (3.1.0) より関数が 19 少ない (UART 15・描画 3・file_secret_path 1)。file_secret_path をアプリの境界から外したうえで、SDK の境界の定義・4 言語のつなぎ・見本を作り直し、SDK の版を上げる。3.1.1 の後に着手 〔5 files〕
- `shell_input_lag/` [Shell のキー入力が遅い件](shell_input_lag/plan.md) — **完了** (2026-10-02) 主因は estalloc の ESTALLOC_DEBUG の解放ごとの全走査と、それが隠していたアプリ終了時の二重解放 (mrc_irep_free)。二重解放を直し (不正な解放 510 → 0)、統計だけを残して全走査を止めた。Shell の打鍵で 50 ms 超え 52% → 2%、負荷時 98% → 10%。Spinel にも効く。残りはエディタの同時 2 つ起動での abort (別段階) 〔9 files〕
- `sim_boot_eintr/` [sim の起動が、ソケットの準備の割り込み (EINTR) で失敗する件](sim_boot_eintr/plan.md) — **完了** (2026-10-05) Linux の sim で、graphics-audio のソケットの bind / listen が EINTR で失敗して起動しない。FreeRTOS の POSIX ポートの SIGALRM が系統呼び出しを割り込むのが原因の見込み。E1 で原因を確かめて直す 〔3 files〕
- `smalruby_bridge/` [スモウルビーとつなぐ](smalruby_bridge/plan.md) — **進行中** (2026-12-21) M1 済: スモウルビーの作品で、端末の画面のキャラクタが動く・話す・色が変わる・鳴る。端末のキーでスモウルビーのネコが答える (report/m1.md)。次の段は未定 〔7 files〕
- `smalruby_runtime/` [スモウルビーのコードを端末で動かす](smalruby_runtime/plan.md) — **構想** (2026-12-21) スモウルビーがブロックから作る Ruby のコードを、Family mruby の端末でそのまま動かす。まず端末側に命令の土台 (A)、のちスモウルビーから端末へ送る (B) 〔1 files〕
- `softap_remote/` [WiFi AP モードと携帯端末からの遠隔画面 (SoftAP + 認証 + iPhone ビューア)](softap_remote/plan.md) — **計画済** (2026-08-31) 機体が自分で WiFi を張り、PC も家の WiFi も無い場所で iPhone のブラウザから遠隔画面を使えるようにする。設定だけで切替、共通鍵で守る 〔1 files〕
- `spinel_aot/` [Spinel AOT 化プロジェクト 共通指示書](spinel_aot/00_common.md) — - 〔38 files〕
- `spinel_multi_instance/` [Spinel: 同じプログラムを 2 つ同時に動かせるようにする](spinel_multi_instance/plan.md) — **進行中 (C・G1-G4 を実施、A2 は保留)** (2026-10-04) 同じ Spinel プログラムの 2 つ目は断る (C)。gem は持ち主以外が遅い版 (G1)、FFT アプリと spinel_hello は .app.toml で同時起動禁止 (G2)、断られた後のキー入力の行き先を戻す (G3・G4)。根本の A2 は計画だけ保留 〔13 files〕
- `spinel_upstream_ext/` [Spinel 上流の ext 機構でフォークを置き換えられるか](spinel_upstream_ext/plan.md) — **進行中** (2026-09-27) **P0-P3 完了、develop に入った**。フォーク固定点は `fmrb-ext` (`4faa22b4`、kishima/spinel)。gem と VM は上流の ext 機構で生成し FFI の迂回を撤去、全生成 `--no-inline-hot`。内蔵 RAM は取り込み前より約 6.8KB 少ない。速度の退行 (P2b-2) は許容、P3 で一部回復。今後の上流追従は様子見、単純なバグの PR は続ける 〔24 files〕
- `sprite_batch_create/` [スプライトをまとめて作る](sprite_batch_create/plan.md) — **計画済** (2026-12-21) `@gfx.batch do ... end` の中のスプライトの生成を溜め、1 つの命令で描画側へ送り、描画側が N 個の番号を 1 回で返す。画面の切り替え (ゲームの場面の準備) の待ちを減らす。番号は今までどおり描画側が決める 〔1 files〕
- `stackchan/` [スタックチャン (M5Stack K151) を Family mruby で動かし、HTTP で操作する](stackchan/plan.md) — **進行中** (2026-12-29) CoreS3 を Mini の 4 台目として足し、顔・首振り・LED・文字・画像・音・カメラを HTTP で操作できるようにする計画。サーボのクランプと HTTP の受け口は C、顔と API の中身は Ruby。段は S0〜S8。S7 まで作った。S6 (音) までは実機でユーザも確認した。S7 (カメラ・録音・タッチ) は実機で動き、タッチと録音中の印もユーザが確認した。録音も聞き取れた。S8 (Asterism) はインターネットのルータを通して Ruby から操作でき、タッチの通知も届いた。仕様の決めは 9 章 (2026-12-28 ユーザ) 〔18 files〕
- `stamp_p4/` [Stamp-P4 ヘッドレス機 (切符サイズの Modern)](stamp_p4/README.md) — **構想** (2026-08-31) M5Stamp-P4 + Stamp-AddOn C6 を殻に入れたヘッドレス Family mruby。まず殻 (case_design.md)、ファーム分岐は後続 〔2 files〕
- `stopwatch_timer/` [M5Stack StopWatch でプレゼンタイマー](stopwatch_timer/plan.md) — **進行中 (W0〜W3 済、W2 の追加 (設定のファイル・音・起動の画面) 済、検収待ち)** (2026-12-21) 丸い AMOLED の M5Stack StopWatch (ESP32-S3) に Mini の Family mruby (デスクトップの無い単一アプリの構成、doc/headless_s3) を入れ、発表の残り時間を出すタイマーを 1 本のアプリとして作る 〔5 files〕
- `store_on_sd/` [ストアのアプリと漢字の辞書を SD に入れる](store_on_sd/plan.md) — **構想** (2026-12-10) ストアで入れる先に SD を選べるようにし、漢字の辞書もストアから SD へ入れる。まず読み込みの速さを測る (S0) 〔1 files〕
- `store_pictures/` [ストアの絵: 一覧の 32x24 をやめ、押したときだけ大きな絵を見せる](store_pictures/plan.md) — **完了 (P1、regress の基準の更新待ち)** (2026-12-15) 一覧はサムネイルなしで 1 行の説明 (日英)。スペースか [Pictures] で選んだアプリの絵 (create_image で、入らなければ縮める)、左右で最大 4 枚。Retro は出さない。report/p1.md 〔3 files〕
- `store_stream_ja/` [App Store: 大きいアプリのインストールと日本語化](store_stream_ja/plan.md) — **進行中** (2026-12-27) S1 (届いた分ずつ書く)・S2 (日本語化)・S3 (進み具合の行だけ描き直す)・S4 (タブの切り替えでも消した画面を出さない) を実装。P4-Nano で明滅が無いことをユーザが確認。残り: Retro の端末での確認 (report/s1s2.md) 〔3 files〕
- `uart_log/` [UART に出すログを設定で選ぶ](uart_log/plan.md) — **完了** (2026-12-24) つないでいない UART へのログの送り待ちをなくす。周期の統計は既定で出さず最新の値だけを持ち (`uart_stats`)、リリースのファームの UART は警告とエラーだけにする (`uart_log`)。ログアプリが読むバッファには今までどおり残る。U1・U2 済 (P4-Nano で確認、report/u1_u2.md)。リリースのビルドで `"auto"` が効くことも確認 (2026-12-24) 〔2 files〕
- `ui_widgets/` [汎用 UI 部品 (FmrbUI) の計画](ui_widgets/plan.md) — - 〔29 files〕
- `usb_gamepad/` [無線ゲームパッド (ELECOM JC-GP40S) と、使えない USB HID 機器の扱い](usb_gamepad/README.md) — **進行中** (2026-12-31) ELECOM の無線パッドを P4-Nano で認識・登録した。使えない HID 機器は閉じずに読み捨てる。残りはボタンの番号・スティックの向きとゲームでの確認 〔4 files〕
- `user_extension/` [ユーザによるシステム拡張の余地 (構想の棚卸し)](user_extension/ideas.md) — - 〔18 files〕
- `vm_mem_pages/` [アプリの VM のメモリを 1 MB のページで配り、走っている途中でも足す](vm_mem_pages/plan.md) — **完了** (2026-12-20) P1〜P4 済 (P4-Nano で確認)。 Modern のアプリのプール (1 MB / 2 MB の決め打ち) を、PSRAM の 1 MB のページを配る簡単な割り当てに置き換え、足りなくなったら途中でもページを足す 〔10 files〕
- `wasm/` [wasm (ブラウザ) 対応の検討と計画](wasm/plan.md) — **完了** (2026-09-26) P1-P5 完了。**自前の nginx で公開中** (置き先を選んだ経緯と nginx 設定は report/hosting.md)。音の可聴確認とスマホでの実操作も確認済み 〔28 files〕
- `wasm_apps/` [wasm のアプリ (WAMR で TinyGo・Rust・Zig) 計画](wasm_apps/plan.md) — **進行中** (2026-11-17) WAMR (インタプリタ) を本体に入れ、TinyGo・Rust・Zig などで作った wasm のアプリを P4・sim・ブラウザ版で動かす。この文書は WAMR と SDK に絞り、アプリの殻 (W3) と型定義からの生成 (W4) は doc/app_boundary に分けた (決定 16)。W0・W1a 済 (emscripten の上で WAMR が動いた)。次は doc/app_boundary の W3・W4a、その後に W1b (決定 15)。W1a の後の決定 (18 個) は「W1a の後に決まったこと」の章にあり、本文に織り込み済み 〔20 files〕
- `web_crt/` [CRT 風の表示 (ブラウザ版・ネイティブ版のコンポジタ)](web_crt/plan.md) — **進行中** (2026-11-08) C6 (ブラウザ版の C2 を含む) 実装済・3 回目の見比べ済 (report/c6.md)、組のボタン「標準」「強め」(C6b) も GPD でユーザ確認済 (2026-11-08)。C6 完了。 ブラウザ版は C1・C3 検収済・公開済 (2026-11-05)。ネイティブ版のコンポジタ (GPD) は C4・C5 完了 (2026-11-07、C5 は PC の設定の Window の「画面」のページで入り切りと強さ、画面の値が --set に勝つ。C4 は、画面全体に CRT、シェーダーはブラウザ版と共通、GPD の画面で動画が滑らか・文字が読める・画面ロックにもかかるとユーザが確認)。次は C5 (設定の画面で入り切りと強さ)。元の絵と画面写しはそのまま 〔13 files〕
- `wifi_latency/` [P4 の端末の WiFi の受け取りが遅い件](wifi_latency/plan.md) — **進行中** (2026-12-29) P4 の端末への ping が中央値 60 ms 前後になる。WiFi の省電力と、C6 で動く Bluetooth の 2 つが原因と CoreP4X の測定で分かった。両方を止めると 2 ms 台。省電力の入・切を設定に足した (P4-Nano・CoreP4X は既定で切)。P4-Nano 1 台の C6 を 2.12.1 に更新し、Bluetooth なしで中央値 3 ms になった (2026-12-29)。esp-hosted 2.x の端末では Bluetooth を設定から再起動なしで入・切できる。C6 と P4 側のバージョンの系統が合わないときは画面で知らせ、無線を始めない。出荷時の既定と、ほかの端末の更新は未定 〔7 files〕
- `wifi_settings/` [ESP32 の Wi-Fi の設定画面 (探してつなぐ、複数を覚える)](wifi_settings/plan.md) — **進行中** (2026-11-12) WS0〜WS3 実装済 (NARYAv4 で確認、2 つの実在の AP の間の切り替えはユーザの確認待ち、report/ws0_ws3.md)。ネイティブ版 (GPD) の設定アプリの Wi-Fi のページと同じ画面を、ESP32 (P4・Tab5・S3) でもデスクトップの Network の画面から開けるようにする。近くのネットワークを探して選び、キーボードでパスワードを入れてつなぐ。覚えたネットワークを複数持ち、見えている中でいちばん強い、覚えているものに自分でつなぐ 〔2 files〕
- `window_arranger/` [Window を並べるアプリ (Ruby で書くタイル型の Window 管理)](window_arranger/plan.md) — **計画済** (2026-10-28) 他のアプリの Window を動かす API を、宣言したアプリ 1 つにだけ開く。利用者が .app.rb 1 本でタイル型の Window 管理を書ける。主な対象は Linux 版 (コンポジタ) とブラウザ版 〔1 files〕
- `window_menu/` [Window のメニューと「送る」](window_menu/plan.md) — **進行中** (2026-11-11) M1・M2 済 (report/m1_m2.md)、M3 は構想。 Window のタイトルバーの右クリック (枠なしの Window は右クリックと長押し) でメニューを出し、「送る ▸」で網の上の端末を選んでアプリを移す (amove と同じ動き)。今の右クリックの動き (枠つきは読み直し、枠なしはすぐ閉じる、枠なしの長押しは閉じますかの問い) はメニューの項目にまとめる 〔2 files〕

## アーカイブ (完結したテーマ)

- `archive/app_base_unify/` [mruby と Spinel のアプリの基底の二重を減らす](archive/app_base_unify/plan.md)
- `archive/app_kill_fix/` [fmrb_app_kill 到達不能問題の診断と修正](archive/app_kill_fix/README.md)
- `archive/app_refactor/` [Asterism を使うアプリの共通部分を切り出す](archive/app_refactor/plan.md)
- `archive/audio_mute/` [ミュート (音を出さない設定)](archive/audio_mute/plan.md)
- `archive/core_alloc/` [P4 の core の割り振り](archive/core_alloc/plan.md)
- `archive/desktop_split/` [system_desktop.app.rb を受け持ちごとに分ける](archive/desktop_split/plan.md)
- `archive/focus_switch/` [Ctrl+Tab フォーカス切替 / フルスクリーン退避 - 実装と検証状況 (P1)](archive/focus_switch/report/p1.md)
- `archive/gfx_unification/` [GFX 送出・組み立ての一本化 (App/Gfx 実装分散の解消)](archive/gfx_unification/README.md)
- `archive/idf_seam/` [ESP-IDF 依存の継ぎ目整理 (idf_seam)](archive/idf_seam/plan.md)
- `archive/launcher_curation/` [初めから入れるアプリを絞り、ほかはストアから入れる](archive/launcher_curation/plan.md)
- `archive/launcher_tabs/` [ランチャーのタブを category で決め、左右に送れるようにする](archive/launcher_tabs/plan.md)
- `archive/lean_printf/` [スタックをほとんど使わない snprintf とログ](archive/lean_printf/plan.md)
- `archive/mic/` [Family mruby マイク入力 検討メモ](archive/mic/README.md)
- `archive/p4_cursor_lag/` [P4 でアプリを多く動かすとマウスの反応が遅くなる件](archive/p4_cursor_lag/plan.md)
- `archive/serial_fs/` [シリアルでファイルを読み書きする (/home を flash の前後で保つ)](archive/serial_fs/plan.md)
- `archive/sig_coverage/` [sig (API の型定義) を充実させる](archive/sig_coverage/plan.md)
- `archive/tab5_keyboard/` [実装指示書 K1: Tab5 内蔵キーボードの刻印と入力の不一致修正](archive/tab5_keyboard/instruction_k1.md)
- `archive/video/` [SD カードの動画 (MJPEG) を Window の中で再生する — 実装計画](archive/video/plan.md)
- `archive/work_picoruby_merge/` [PicoRuby 最新版統合 作業フォルダ](archive/work_picoruby_merge/README.md)

<!-- INDEX:END -->
