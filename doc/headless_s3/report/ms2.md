# MS2 報告: Mini のファームから Ruby 以外の言語を外した (フォントは外していない)

> 状態: 完了 (検収待ち、StopWatch の実機確認は未実施) | 更新: 2026-12-22 | instruction_ms2.md の記録。新しいビルドの切り替え `FMRB_OTHER_LANGS` (既定 1) を作り、Mini の 3 台の既定を 0 にした。0 のとき Lua・BASIC・MicroPython は何もコンパイルせず (ヘッダだけ残す)、WAMR は要求しない。アプリ領域は 3 台とも約 529 KB 減り、内蔵 RAM (DIRAM) も 504 B 減った。NARYAv3 は像の大きさも RAM も変わらない。大きいフォントは Mini に元から無く (efontJA は FMRB_FONT_JA=0 で外れている)、外していない

## 1. 言語を外した作り

- 切り替えは `FMRB_OTHER_LANGS` (Rakefile の定数・ENGINE_ENV_OPTS、`rakelib/build_options.rb`、`config/build.env` に説明)。
  Mini の 3 台は `MINI_BUILD_DEFAULTS` で 0、`tools/regress/targets.rb` の MINI_BUILD も 0 (regress:size の照合が通る)。
  変えるときは `rake clean_all` (ほかの切り替えと同じ)。
- 0 のとき (ESP32 のときだけ。Linux の sim・ネイティブ版・ブラウザ版は常に全部入り):
  - `components/lua`・`basic`・`micropython` の CMakeLists.txt はヘッダだけを登録して戻る (main がヘッダを include しているため)。
  - `components/fmrb_wamr` は既存の「対象外の chip」と同じ扱い (ヘッダだけ)。main は fmrb_wamr を要求しないので
    `FMRB_HAVE_WASM` が無く、.wasm は前からある道で断られる。
  - main に `FMRB_NO_OTHER_LANGS` を定義し、言語の呼び出し (VM の作成・実行・後始末、起動時の `fmrb_mp_init`、
    アプリ終了時の MicroPython の lock) を外した。
  - 起動の口 (`fmrb_app_spawner.c`) は .lua・.bas・.py を「not in this build」とログに出して `FMRB_ERR_NOT_SUPPORTED` で断る
    (.wasm と同じ形。VM は作らないので落ちない)。
- Mini の許可の一覧 (MS1) に載るアプリ (welcome・StopWatch のタイマー) と常駐の物は Ruby だけで、ほかの言語は要らない。
- Retro・Modern の挙動とビルドは変わらない (既定 1)。

## 2. 大きさ (regress:size、同じ木の前後)

| 端末 | アプリ領域 前 → 後 | 区画の空き 前 → 後 | DIRAM 前 → 後 |
|---|---|---|---|
| StickS3 | 5,839,488 → 5,310,000 (−529,488) | 648,576 → 1,178,064 (18%) | 110,195 → 109,691 (−504) |
| AtomS3R | 5,824,784 → 5,295,232 (−529,552) | 663,280 → 1,192,832 (18%) | 109,839 → 109,335 (−504) |
| StopWatch | 5,856,240 → 5,326,624 (−529,616) | 2,466,832 → 2,996,448 (36%) | 110,291 → 109,787 (−504) |
| NARYAv3 | 7,637,376 → 7,637,376 (±0) | 751,232 → 751,232 | 120,763 → 120,763 (±0) |

IRAM・その他の内蔵 RAM は 4 台とも変わらない。StopWatch の ELF に Lua・MicroPython・WAMR・BASIC の記号は残っていない。

## 3. main の rodata (約 1.1 MB) の中身とフォント

StopWatch の map と nm で見た。大半はフォントでなくバイトコードと表。

| 中身 | 大きさ | 扱い |
|---|---|---|
| system_desktop_irep (デスクトップのバイトコード) | 257 KB | 残した。Mini はデスクトップを出さないが boot_mode=desktop にはできる。外すかはユーザの判断 |
| checkpoint の表 (fmrb_checkpoint_table.c) | 約 300 KB | 残した (MS2 の範囲外) |
| transfer_irep / shell_irep / appstore_irep | 152 / 126 / 93 KB | 残した (転送・BLE コンソールの道に要る物を含む) |
| lgfx_misaki_8 (日本語 8px) | 117 KB | 残した。Mini で唯一の日本語の字形。外すと日本語が出なくなる (仕様の変更) |
| inspector / monitor / wifi の irep | 各 15〜18 KB | 残した |
| MicroPython の prelude・boundary | 57 KB | 言語と一緒に外れた |
| Font0 (6x8) | 1.25 KB | 残した (welcome・step_sensor・タイマーの数字の下地) |

- 大きいフォント (efontJA) は前から `FMRB_FONT_JA=0` で Mini に入っていない。外せる大きいフォントは無かった。
- size-components が libesp_app_format に付ける約 231 KB は、リンカがまとめた全体の文字列定数
  (`.rodata.*.str1.4`) が最初の入力 (esp_app_desc.c) の名前で数えられたもの。esp_app_format 自身は約 240 B。

## 4. 確認

- 4 台 (StickS3・AtomS3R・StopWatch・NARYAv3) のビルドが通った (regress:size。失敗の表示は古い基準との差で、StopWatch は基準が無いため)。
- `rake regress`: host 48 suites 全通過、418 runs 全通過。
- StopWatch の実機: 焼いていない。USB ホスト PC の該当のポートに機器が見えなかった (ポートの電源を入れても出てこない)。
  繋いだあとに keep_home で一度焼き、Guru・abort が無いこととタイマーが始まることを見る。

## 5. 残り (ユーザの判断)

- デスクトップのバイトコード 257 KB を Mini から外すか (外すと Mini で boot_mode=desktop が使えなくなる)。
- misaki_8 117 KB を外すか (外すと Mini で日本語が出なくなる)。
