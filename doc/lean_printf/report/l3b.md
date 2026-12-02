# L3b: L0 の所を fmrb_snprintf と FMRB_CONSOLE_LOGx に置き換える

> 2026-12-02。行番号は置き換えた後の develop のもの。ESP32 のビルドと実機の測りは親 (下の 4)。結果は 5 章

## 1. 置き換えた所

### fmrb_snprintf (出力は同じ。newlib の snprintf と同じ戻り値・切り方)

| 場所 | タスク | 書式 | 頻度 |
|---|---|---|---|
| main/drivers/usb/usb_task.c:881 | hid_host | `%02X ` (dump_mode のときだけ) | 報告ごと |
| main/drivers/usb/usb_task.c:912 | hid_host | `%02X ` を最大 16 回 (使う先は LOGD) | マウスの報告ごと |
| main/app/fmrb_app.c:689・707 | status_led | `%s`・`%d/%d` (VM プールの表) | debug_mode の 10 秒ごと |
| main/app/fmrb_app.c:746・756 | アプリ | `%s`・`\n%s` (set_last_error と backtrace) | 誤りのとき (VM が深いとき) |
| main/app/fmrb_app.c:1609 | アプリ | exclusive_group の文 | 誤りのとき |
| main/app/fmrb_app.c:2304 | fmrb_kernel | `spawn:%s` | 起動ごと |
| main/app/fmrb_boundary_gfx.c:499・516・519 | system_desktop | 時計 `%02d/%02d %02d:%02d:%02d`・`---KB`・`%3uKB` | 1 秒ごと |
| components/fmrb_hal/platform/esp32/fmrb_hal_file_esp32.c:885・918・996・1047・1057・1059 | アプリ (ランチャー・一覧) | `%s`・`/%s`・`%s/%s` | 項目ごと |
| main/kernel/fmrb_kernel.c:728 | アプリ・host (save_conf_value) | `%s = %s` | 設定を書くたび |
| main/kernel/fmrb_kernel.c:1054 | アプリ (設定の読み出し) | `%lld` | 設定を読むたび |
| main/drivers/wifi/wifi_task.c:251 | sys_evt (2,304 B) | IPSTR (`%d.%d.%d.%d`) | IP が付くたび |
| main/kernel/host/host_task.c:2004 | host | `%u` | 音量の保存 |

### FMRB_CONSOLE_LOGx (新しく足した。ESP_LOGx と同じ行をコンソールにだけ、ログのバッファには入れない)

- `components/fmrb_common/src/fmrb_log_console.c` と `fmrb_log_port.h` の `FMRB_CONSOLE_LOG{E,W,I,D}`。L2 の
  `fmrb_log_port_begin/write/end` に fmrb_vcbprintf で流す (浮動小数点の書式だけ C ライブラリ)。コンパイル時のレベルは
  ESP_LOGx と同じにマクロで見る。ESP_LOGx をわざと使っていた所 (ログのバッファに写さない) の置き換え先。
- components/fmrb_common/src/fmrb_task.c:32・146・147・183・196・199 (status_led、**タスクの表のダンプ**。ESP_LOGI の vprintf 約 1 KB)。
- components/fmrb_gfx/fmrb_gfx.c の 22 か所 (アプリのタスク: 窓・canvas・スプライトを作るたび)。
- components/fmrb_audio/fmrb_audio.c の 10 か所 (アプリのタスク: 音の命令ごとの `Audio command 0x%02x sent` ほか)。

## 2. 残した所と理由

| 場所 | 理由 |
|---|---|
| main/kernel/fmrb_kernel.c:1066 `%g` (設定の読み出し、アプリ) | 浮動小数点。fmrb_printf は持たない (L1)。printf を通さない書き方は別に考える |
| main/drivers/usb/usb_task.c:744 `%.2f` (hid_host、接続時 1 回)・host_task.c の GFX STATS `%.1f` ほか浮動小数点のログ | L2 の C ライブラリの経路。接続時・周期で 1 回 |
| main/kernel/fmrb_kernel.c:1441・1448 (setup の画面) | 起動の 1 回、static の 256 B 先 |
| main/drivers/ble/ble_task.c の 54 か所 (JSON の応答) | nimble_host の BLE の命令ごと。数が多く L0 の毎回・周期に入らない。次に溢れが見えたら |
| components/fmrb_hal/platform/esp32/fmrb_hal_link*_esp32.c の ESP_LOG 53 か所・fmrb_hal_file_esp32.c の mount の ESP_LOG 14 か所・boot.c | 起動と誤りのとき。L0 の一覧の外 |
| fmrb_app_checkpoint.c (40)・devctl_http.c (27)・display_local_task.cpp (18)・fmrb_debug_ctx.c (`%g` を含む)・const.c (MAC・版) | 1 回だけか、スタックに余りのあるタスク |
| components/fmrb_spinel_rt・fmrb_wamr | Spinel の Kernel#format ほか言語の実行時 (L0 の範囲外、`%.*f` を含む) |
| lib/upstream・picoruby-esp32・esp_littlefs・managed_components・ESP-IDF | 上流 (触らない決まり) |

置き換えの後の数 (main・components/fmrb_*・lib/gems、gen を除く): snprintf の仲間 386 か所、ESP_LOGx 99 か所 (前は 137)、fmrb_snprintf 22 か所。

## 3. 試験

- `test/lean_printf/printf_test.c` の `run_real_l3`: 上の書式を実際の値で (`%02X ` は 0〜255 全部、時計は範囲外の値、`%lld` の端、
  幅より長い名前の `%-16s`、IPSTR ほか)。すべてのバッファの大きさで libc と同じ (`rake lean_printf:test`、1,398 万回、失敗 0)。
- `test/lean_printf/console_test.c` (新規): ホストの log port で `esp_log_write` (ESP_LOGx) と `fmrb_log_console_write` の行を
  時刻を伏せて比べる (タスクの表の行・W・E・浮動小数点・511 文字の切り・レベルで出ない行)。9 例、失敗 0。
- `rake regress` 通る (host 42 suites、310 runs)。`rake build:linux`・`rake native:core` 通る。sim を起こし、fmrb_gfx・fmrb_audio
  の行 (`I (hh:mm:ss.mmm) fmrb_gfx: Canvas created: ...`) が前と同じ形で出ること、時計と `---KB` が描かれることを見た。
- ESP32 のビルドはしていない (親)。

## 4. 親が測ること

1. NARYAv4 (P4-Nano) を `rake build:esp32` → flash (app_sync)。status_led のダンプが出る構成 (debug_mode) で、起動から
   `fmrb_task:` の表が 6 回出るまで (約 70 秒、l3a.md と同じ) のシリアルのログを取る。
2. 表の Free を l3a.md の「後」と比べる。変わると見込むタスク:
   - **status_led**: タスクの表 (ESP_LOGI → FMRB_CONSOLE_LOGI) と VM プールの snprintf。一番大きく増える見込み (数百 B〜約 1 KB)。
   - **hid_host**: マウスを動かしたとき (報告ごとの snprintf)。マウスをつながないと変わらない。
   - **system_desktop**: 時計・空きメモリの snprintf。fmrb_gfx の canvas・スプライトの ESP_LOGI (起動時)。
   - **sys_evt**: Wi-Fi の IP が付くとき (表に無ければ見えない)。
   - アプリのタスク (ランチャー・ファイルの一覧・音の命令を出すアプリ): 起動して操作したとき。
3. 起動ログの行の頭 (レベル・時刻・タグ) と `fmrb_task:` の表の形が l3a.md と同じこと、crash の印 (Guru・abort) 0 件。
4. `rake regress:size` で内蔵 RAM の総量が増えていないこと (静的な RAM は足していない。コードは fmrb_log_console.c の分だけ)。

## 5. 結果

2026-12-02、P4-Nano (NARYAv4 の開発のビルド、41dd855e、app_sync で焼いた)。起動から 6 回目の `fmrb_task:` の表まで。

| タスク | スタック | L3a の後 | L3b の後 | 差 |
|---|---|---|---|---|
| status_led | 4,096 | 1,780 | 2,124 | +344 |
| hid_host | 5,120 | 2,952 | 2,952 | 0 (マウスなし) |
| debugd | 6,144 | 3,876 | 3,876 | 0 |
| ble_fs | 8,192 | 7,288 | 7,288 | 0 |
| wifi_mgr | 6,144 | 4,040 | 4,048 | +8 |

- crash の印 (Guru・abort) 0 件。起動ログの行の頭と `fmrb_task:` の表の形は L3a と同じ。
- ESP_LOGx は前からログのバッファに入っていない (esp_log_set_vprintf の差し替えは sim の見張りだけ) ので、
  FMRB_CONSOLE_LOGx にしても Log Viewer の見え方は変わらない。
- `rake regress:size` (基準 147bb556): 内蔵 RAM が DIRAM +24 B で FAIL (S3・P4 とも)。中身は L2 (6be8c129) の
  静的な変数で、fmrb_common の log port の見張りの 4 つ (16 B) と fmrb_log の 1 回で書く行の位置と長さ (6 B)。
  L3b のコードは内蔵 RAM を足していない (fmrb_log_console.c は flash だけ)。ファームは S3 -83,536 B・P4 -124,432 B
  (基準からの差で、この間の他のコミットを含む)。扱いはユーザが決める (plan.md の未確定事項)。
