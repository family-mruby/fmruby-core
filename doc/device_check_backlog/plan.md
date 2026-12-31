# 実機の確認が溜まっているもの (Tab5 / Retro)

> 状態: 計画済 | 更新: 2026-12-31 | Tab5 は全部済 (2026-10-18)、残りは Retro (3.9.0 での結果は [report/retro_20261231.md](report/retro_20261231.md))。 P4-Nano (NARYAv4) と sim で確認した変更のうち、Tab5 と Retro (S3) の実機でまだ動かしていないものの一覧。実機をつないだ日にまとめて確認する (ユーザ決定: 後日)

## 進め方

- 最初に起動ログ (serial_start) でクラッシュの印 (Guru / abort) が無いことを見る。
- 実機の作業の前に、ミュートにする (tab5_audio、devctl `/audio/mute?on=1`)。Retro は遠隔の画面が無いので、操作はユーザに依頼する。
- 区画の変更があるもの (Tab5 の P4 の 7M) は全体の書き込みが要り、/home が消える。先にユーザに確かめる。

## Retro (S3、NARYAv3) と WROVER

| 項目 | 確かめること | 経緯 |
|---|---|---|
| 正規表現 (mruby-regexp、遅延) | 済 (2026-12-31、3.9.0)。3,000 字の文字列でも落ちない | picoruby_sync (2026-12-24、sim で確認) |
| 上流 Spinel の取り込み | カーネル・エディタ (Spinel) の起動と打鍵、アプリの起動と終了、Guru 0 | doc/spinel_upstream_ext (P2b-2 は P4-Nano のみ) |
| ミュートと音量 | 済 (2026-10-07、ユーザ確認で問題なし)。WROVER のファームの更新 (SET_OUTPUT 0x0F)、ミュート・音量の段・起動の音、再起動で残る | reference/audio_output.md |
| WROVER のフラッシュの書き込みと NTSC | Config で音量を動かすと WROVER が自分の設定ファイルを書く。映像が乱れないか | archive/audio_mute (8.4) |
| 内蔵 RAM の R2 相当 | S3 のファイル書き込みの跳ね返し (`#if CONFIG_IDF_TARGET_ESP32S3`) を外す (-8,192 B)。書き込み数 MB 以内の最小の試験 | iram_reduction (R4) |
| アプリの終了・二重解放・mrb_close | Shell・ゲーム・BASIC などの起動と終了をくり返す。estalloc の点検を外した後で落ちないか | shell_input_lag (S2c)、app_exit |
| 同じ Spinel プログラムの 2 つ目を断る、gem の持ち主、.app.toml の single_instance / exclusive_group | エディタの 2 つ目、断られた後のキー入力 | spinel_multi_instance (C1-G4) |
| Shell の打鍵、App Store のスタック | 打鍵の感じ、App Store の install の連打 | shell_input_lag、App Store 16 KB |
| 起動の和音 (FMSQ、MAIN と SUB) | 起動の音が鳴り、低音が弱くならないか (2 つの三角波は同じコマで始まらないと 1 コマのずれで 0.67 倍)。WROVER のオーディオ側の FMSQ の表 (16 件) が起動のくり返しで埋まらないか | boot_splash (report/b2.md) |
| NSF プレーヤでの POWERON リセット | NSF を鳴らすと端末が落ちる (panic なし、rst:0x1)。音量を下げる・別の電源で起きないか (ハブの電源の不足の見立て)。WROVER の USB の認識が不安定な件も同じ電源か | 2026-12-02、Spinel デスクトップの確認中 |
| カーネルのスタックの空き | 続けてアプリを入れ替えると、16 KB のうち残り 1,492 B まで減った (2026-12-31、3.9.0)。増えた原因と、前のリリースの同じ操作での値は調べていない | report/retro_20261231.md |
| 壊れた SD カードで起動が落ち続ける | カードの不良で、起動のたびに落ちて再起動をくり返す (新旧どちらのファームも)。落ちる所は 2 つ: 漢字の辞書を探す stat の中の SD の読み (sdspi、Double exception)、その後の UART のリンクの割り込みの確保 (intr_alloc の表が壊れている、LoadProhibited)。見立て: 読みの失敗のくり返しで main_task のスタックが溢れ、近くを壊している。確かめるには不良のカードを挿して、スタックの high-water と、SD をマウントせずに辞書を探さない場合を比べる。直し方の候補: SD の確かめ (マウント後の 1 回の読み) に失敗したらアンマウントして先へ進む | 2026-12-07、AREA512 の Retro 確認 (area512_compat/report/a6.md) |
| draw_lines と はみ出す形 | WROVER を通信プロトコルのバージョン 10 で焼き、draw_lines の線 (1 色・線ごとの色) と、canvas の左や上にはみ出す draw_line・fill_rect が sim と同じに描かれるか (line_batch_probe の lines と batch で見る) | line_batch_3d (report/l1.md 2 章・8 章) |

## Tab5 (P4)

| 項目 | 確かめること | 経緯 |
|---|---|---|
| 起動の和音 (FMSQ、MAIN と SUB) | P4-Nano で済 (2026-11-15、ユーザの耳と目: 違和感なし。エディタの BS も確認)。MAIN と SUB の開始は 7 ms 差 (1 コマ 16.7 ms)。Tab5 は未確認 | boot_splash (report/b2.md) |
| 保存のちらつき | 済 (2026-10-07、ユーザの目視): ミュートを切り替えて少し待つと若干ちらつくことがある (約 2 秒後のまとめた書き込み) が、許容できる範囲 (ユーザ判断)。Config の Save・エディタの保存は問題なし。自動中断 (AUTO_SUSPEND) は入れない | flash_write_flicker、p4_transfer_crash |
| 上流 Spinel の取り込み | 7M の区画: 済 (2026-10-07 に develop を全体で書き込み、起動 Guru 0) | spinel_upstream_ext |
| 全画面の高解像度 | 済 (2026-10-07、ユーザ確認で問題なし)。H1-H4 の動き (エディタの全画面、フォント) | fullscreen_hires |
| ミュートと音量 | 済 (2026-10-18、ユーザの耳): ミュートは効く。既定の範囲 (-50〜0 dB) では 7 がかすかで、Tab5 だけ -16.7〜0 dB に直した (7 = -5 dB)。パソコンの USB だけの電源では 0 dB で Brownout のリセット、補助の電源で解消 (reference/audio_output.md) | reference/audio_output.md |
| マウスの遅れ・Shell の打鍵の感じ | 済 (2026-10-07、ユーザ確認で問題なし)。ユーザの体感で確かめる。アプリの終了 (16 回)・Spinel の多重起動の断り・exclusive_group は済 (2026-10-07、同 3 章) | p4_cursor_lag ほか |
| Zenoh (Asterism Z2) | 済 (2026-10-07、report/tab5_20261007.md 1 章): 往復・開き直し 5 回・問い合わせ・生存の監視、内蔵 RAM は閉じて 3 分で戻る | ruby_asterism (Z2) |
| ESP-Hosted の mempool なし | 済 (2026-10-07、同 2 章): 負荷の後は 1 回だけ -7.7 KB で以後は増えない、速さ同等、BLE 起動、書き込みで落ちない | hosted_mempool |

## シリアルのファイル転送 (3.2.0、archive/serial_fs)

| 項目 | 確かめること | 経緯 |
|---|---|---|
| Tab5 の書き戻し | `rake flash:keep_home_serial` の通し (退避・全部焼く・書き戻し・再起動) で /home と鍵・WiFi が戻る。Tab5 の /home は実データなので、先に WiFi か serial で控えを取ってから | serial_fs report/s3_s4.md。info と退避は済 (353 KB を 1.3 s) |
| P4-Nano の UART の線 | info・退避・書き戻し。UART と USB の両方で待ち受ける構成の UART 側 | 同上 |
| AtomS3R・StickS3 (USB-Serial-JTAG がコンソール) | info・退避・書き戻し | 同上。構文の確認まで |
