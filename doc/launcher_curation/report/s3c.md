# S3C の報告: 実機の Retro (S3) で今日の直しを確かめる

> 状態: 止まって返す (内蔵 RAM が 76 B 増えた・Reload とシェルは画面の操作が要る) | 更新: 2026-12-11 | メモリマップは S3 で mount でき、起動はデスクトップのアイコンまで 9.72 → 9.09 s、heartbeat まで 11.14 → 10.49 s。書いて読み戻すのは全部一致。B' で mruby のアプリ (PicoRuby demo) のスタックの最小の空きが 5,212 → 8,604 B。ただし内蔵 RAM の空きが mount の段で 76 B 減り、起動の後も 64〜68 B 減ったまま (IDF の写像の管理の確保)

## 1. 結論

| 項目 | 結果 |
|---|---|
| 1. littlefs のメモリマップ | mount できた (`LittleFS mounted at /flash`、`esp_littlefs could not map data` は 0 件、crash の印 0)。デスクトップが上がり、索引から 54 本。起動は 0.6〜0.7 s 速い (3 章)。書いた直後の読み戻し・リセット後の読み戻しは全部一致 (4 章)。**内蔵 RAM は 76 B 減った** (5 章) |
| 2. Spinel のデスクトップの Reload 30 回 | **未** (Retro の画面の操作が要る。7 章の手順 A) |
| 3. シェルの cat・less | **未** (同じ。7 章の手順 B) |
| 4. B' の `fmrb_task:` の Free | 待機中のタスクは ±40 B の中 (hw_proxy だけ −128 B)。mruby のアプリ (PicoRuby demo) は **5,212 → 8,604 B (+3,392 B)** (6 章) |

- 止まる条件の「内蔵 RAM が増える」に当たる。増えたのは mount の段の 76 B で、esp_partition_mmap が IDF の中で内蔵 RAM に
  確保する管理の構造 (5 章)。入れるかどうかは親・ユーザが決める。ファームは新しいもののまま置いてある (起動・/home は正常)。

## 2. 端末と焼き方

- S3 (NARYAv3、USB ホスト PC の busid 3-2.3.2、/dev/ttyUSB0、local)。焼く前に `fmrb_remote_usb.rb target --build build 3-2.3.2`
  が 3-2.3.2 を返すこと、esptool の chip_id で `Chip is ESP32-S3 (QFN56) (revision v0.2)`・MAC 44:1b:f6:c4:82:3c を確かめた。
  焼きの esptool の出力でも `Chip is ESP32-S3`。ほかの端末・sim は使っていない。
- 前のファーム: 3.5.1 (Compile time Dec 9 2026 15:01:51、ELF 43dda0b8a)。
- 新しいファーム: y8/patchify の 4a4eb641 を `rake clean_all` (前の build/ が NARYAv4 だった) の後に
  `FMRB_HW_TARGET=NARYAv3 rake build:esp32`。build/config/sdkconfig.h に `CONFIG_LITTLEFS_MMAP_PARTITION 1`。
  mruby-core.patch は B' (MRB_FLATTEN を空、cipush・cipop・check_argument_count を always_inline) を含む。
- **app_sync でなく app_only で焼いた**。app_sync は WiFi で storage の差分を送るが、この端末は `wifi_auto_start = false` で
  WiFi が上がっていない。メモリマップは区画の読み方だけを変え、区画の中身の形は変えない。シェル (main/ruby/default_app) と
  デスクトップはファームの中なので、今回の確認に storage の更新は要らない。storage の中身は焼く前のまま (いつの像かは
  分からない)。MCP の flash (app_only) が USB ホスト PC で 921600 で 72 s。
- /home の控え: 焼く前にシリアルのファイル転送で控えた (下)。焼いた後、/home の一覧・読み書きがシリアルで通った (4 章)。

## 3. 起動の時間 (起動からの秒)

S3 のログの時刻は、起動の数秒は起動からの時間、そのあと epoch (09:00 から)、`fmrb_rtc: RTC read` で RTC の時刻へ飛ぶ。
R2 の boot_times.rb はそのまま使えないので、飛ぶ直前の行の時刻で継いだ tmp/s3c/boot_times_s3.rb で数えた (RTC の後は数 ms
早めに出る)。どれも capture を reset で開き直した起動 (前 2 回・後 2 回)。

| | 前 (3.5.1) | 後 (4a4eb641) |
|---|---:|---:|
| `LittleFS mounted at /flash` | 0.546・0.546 | **0.480・0.481** |
| `Family mruby OS initialization complete` | 4.991・4.991 | 4.909・4.909 |
| デスクトップの on_create | 5.447・5.447 | 5.329・5.331 |
| `Launcher: N apps from cache` | 5.511・5.511 | 5.381・5.383 |
| `Desktop icons: … shown` | 9.722・9.721 | **9.086・9.099** |
| `Boot complete: switching to heartbeat` | 11.141・11.143 | **10.474・10.497** |

- アイコンまで −0.63 s、heartbeat まで −0.66 s。P4-Nano の A (−0.67 s) と同じくらい。前と後はコミットが違う
  (3.5.1 と今日の枝) ので、差は A だけのものではない。
- 索引の本数が 55 → 54 (`apps from cache` は組み込みのアプリを足した数で、索引のファイルは同じもの)。組み込みの数が
  今日の枝で変わったためと見ている (中身は確かめていない)。
- `Icon missing: app/test/othello.bmp` の警告は前と後の両方に出る (この端末の /home/desktop.toml の古い項目)。

## 4. 書いた直後の読み戻し

シリアルのファイル転送 (tools/fmrb_serial_fs.rb を USB ホスト PC で) で。端末側の書きは esp_partition_write、読みは写像からになる。
S3 はポートを開くたびにリセットされるので、各コマンドの間にも起動が挟まる。

| 何を | どうやって | 結果 |
|---|---|---|
| /home のファイル | /home/s3c_rt.bin に 150,000 B の乱数を put → md5 → get → 同じ名前に 3,000 B (短く上書き) → md5 → get → 12 B のテキスト → get → reboot → md5 → get。最後に消した | どれも md5 が一致。前の長い中身は残らない |
| 設定の保存 (/etc/system_conf.toml) | `startup_app` を書き換えた版を put してリセット → 起動のログに `toml: startup_app = "/app/demo/picoruby.app.rb"` と `startup_app: /app/demo/picoruby.app.rb`。元の版 (md5 efb5cb6b…) を put して md5 で読み戻し → 一致、次の起動で `startup_app = ""` | 一致。元に戻した |

- ランチャーの索引の書き出し (Reload が書いてすぐ読み戻す) は Reload が要るので 7 章の手順 A に含めた。

## 5. 内蔵 RAM (M1、2 回とも同じ値)

| M1 | 前 | 後 | 差 |
|---|---:|---:|---:|
| gpio_led_proxy | 309,316 | 309,316 | 0 |
| littlefs_mount | 306,920 | 306,844 | **−76** |
| usb_host | 295,028 | 294,956 | −72 |
| host_ready | 268,016 | 267,944 | −72 |
| spawn:fmrb_kernel | 251,032 | 250,960 | −72 |
| spawn:system_desktop | 179,528 | 179,500 | −28 |
| ble_ready | 137,268 | 136,680 | −588 |
| debugd | 212,164 | 235,044 | +22,880 |
| spawn:PicoRuby demo (startup_app) | 126,072 | 126,008 | −64 |
| 周期ダンプの `IRAM free` (待機) | 142,904 | 142,836 | −68 |
| 周期ダンプの `IRAM free` (PicoRuby demo の間) | 123,452 | 123,388 | −64 |

- 差は mount の段で生まれ、起動の後まで 64〜76 B 残る。ble_ready の −588 と debugd の +22,880 はその時点の一時の確保の
  順で、待機の IRAM free では消えている。
- 76 B の元: esp_littlefs は mount で `esp_partition_mmap` を呼ぶ (components/esp_littlefs/src/esp_littlefs.c 985 行)。
  IDF v5.5.4 の spi_flash_mmap は `mmap_block_t` と vaddr の配列を、esp_mmu_map は初めての写像のときに dummy_head・dummy_tail と
  その写像の `mem_block_t` を、どれも `MALLOC_CAP_INTERNAL` で確保する (spi_flash/flash_mmap.c 70・76 行、esp_mm/esp_mmu_map.c
  484・494・548 行)。P4 では font_ja の区画を先に写像しているので dummy の 2 つは前からあり、R2 では読みの軽さの分で
  +20 B になった。S3 は storage が最初の写像なので、まるごと増える。
- 前と後はコミットが違うので、mount の段 (gpio_led_proxy まで同じ値、mount の段だけで −76) 以外の差には他の変更も入りうる。
- ビルドの時点の大きさ (regress:size) は流していない。R2 で NARYAv3 の DIRAM・IRAM は +0 (静的な確保は増えない)。

## 6. `fmrb_task:` の stack の Free (B')

S3 のカーネルとデスクトップは Spinel で、待機中には mruby の VM が無い。mruby のアプリのスタックを見るため、
/etc/system_conf.toml の `startup_app` を `/app/demo/picoruby.app.rb` にして起動した (画面の操作なしでアプリが上がる)。
前の値は、前のファーム (同じ 3.5.1) で同じく startup_app で上げたときの capture の記録 (2026-12-10、USB ホスト PC の
capture.log) から取った。PicoRuby demo は最初の Shapes のページのまま (音の出る Sound のページは開いていない)。
終わったら startup_app を元に戻した。

待機 (startup_app なし、起動の後の周期ダンプ):

| タスク | 前 | 後 |
|---|---:|---:|
| hw_proxy | 4,068 | 3,940 |
| status_led | 908 | 908〜924 |
| usb_host_lib | 2,564 | 2,560 |
| hid_host | 2,688 | 2,688 |
| fmrb_host | 9,124〜9,156 | 9,108〜9,132 |
| fmrb_kernel (spx) | 3,556 | 3,596 |
| debugd | 3,212 | 3,212 |
| system_desktop (spx) | 11,516 | 11,544 |
| ble_fs | 6,416〜6,624 | 6,648 |

PicoRuby demo を上げた後 (10 秒ごとの 2〜3 回、値は同じ):

| タスク | 前 | 後 |
|---|---:|---:|
| **PicoRuby demo (mrb、16 KB)** | **5,212** | **8,604 (+3,392)** |
| fmrb_kernel | 2,964 | 2,924 |
| system_desktop | 8,732 | 8,728 |
| fmrb_host | 9,012 | 9,116 |
| hw_proxy | 4,068 | 3,940 |

- mruby のアプリで +3.4 KB。VM1 の P4-Nano のデスクトップ (mruby) の B' は +2.0 KB だった。同じアプリ・同じ起動の
  仕方だが、前と後はコミットが違うので、全部が B' の分とは言い切れない (アプリの中身・picoruby の上流の変更も入る)。
- hw_proxy は待機・アプリの間とも −128 B。Spinel のカーネル・デスクトップは ±40 B (Spinel は mruby の VM を通らない)。
- VM のプール: PicoRuby demo の compile の後 used 427,760 → 427,904 B、周期ダンプの used は同じ程度。

## 7. ユーザに頼む操作 (Retro の画面)

capture は USB ホスト PC で動かしたままにしてある (MCP の serial_log で読む。開き直すと端末がリセットされるので触らない)。
音の出るアプリは起こさない。操作の後に知らせてもらえれば、ログから下の数を読む。

### 手順 A: Spinel のデスクトップの Reload を 30 回 (2 と索引の読み戻し)

1. デスクトップのメニューバーからランチャーを開く (アイコンのクリックでもよい)。
2. F5 を押す (またはタイトルバーの Reload)。ランチャーの表示が戻ったら次の F5。これを **30 回**。急がなくてよい
   (1 回 1〜2 秒の見込み)。途中で他のアプリは起こさない。
3. Esc でランチャーを閉じ、そのまま 30 秒置く (周期ダンプを 2〜3 回採る)。

見るもの (serial_log):
- `Launcher: rescan start, pool N%` → `rescan done, pool N% (+K KB)` の組が 30 個。時間は R2 の reload_times.rb (start と done の
  時刻の差。RTC の後なので時刻の飛びは無い)。1 回目 (起動の後の初めての索引の書き出し) を除いた中央値。
- プールの % が平らか: `rescan done` の % と、周期ダンプの `fmrb_app: system_desktop spx` の Used。L5f の sim の Retro では
  29〜30%。S3 のデスクトップのプールは 800 KB (sim は 1,536 KB) なので、% の値そのものは sim と違ってよい。30 回で上がり続けない
  ことを見る。
- `rescan no change (N apps)` が毎回同じ本数か (索引を書いてすぐ読み戻して一致)。
- `Guru|abort|NoMemoryError|out of memory` が 0 件。

### 手順 B: シェルの cat と less (3)

1. メニューバーからシェルを開く。
2. `cat /help/en.md` と打って Enter。最後まで流れてプロンプトに戻るのを待つ (452 KB、しばらくかかる)。続けて `pwd` と Enter。
   答えが出ること。
3. `less /help/en.md` と Enter。画面が出たら G (末尾へ)・PgUp 2 回・g (先頭へ)・Space・b・q。続けて `pwd` と Enter。答えが出ること。
4. 同じく `less /help/ja.md` で 3 を繰り返す (任意)。
5. シェルを閉じる。

見るもの: 周期ダンプの `fmrb_app:` のシェルの行 (mrb、プール 800 KB) の Used と Peak が尽きないこと (SH1・SH2 の sim では cat の間
+数 KB〜40 KB、less の間 0.65〜0.77 MB / 1.5 MB)、`fmrb_task:` のシェルのタスクの Free (B' の mruby の値がもう 1 つ取れる)、
`NoMemoryError` と crash の印が 0 件。画面の見え方 (less の画面が出た・pwd が答えた) はユーザに聞く。

## 8. やったこと

- capture を reset で開き直して前のファームの起動を 2 回採った → USB ホスト PC で /home をシリアルで控えた → ビルド
  (clean_all から) → chip_id → app_only で焼いた → 起動を 2 回採った → /home と設定の書き読み → startup_app で
  PicoRuby demo → 設定を元に戻して起動 (capture は動かしたまま)。
- ログと道具は fmruby-core/tmp/s3c/ (gitignore): before_boot1/2.log・after_boot1/2.log・after_demo.log・boot_times_s3.rb・
  build.log・rb/ (読み戻しの台本 rt.sh と元のファイル)・conf/ (system_conf の元と書き換えた版)。
- USB ホスト PC の作業場所に置いた試しのファイルと控えは消した。
- `rake regress` などの回帰の道具は流していない (コードを変えていないため)。

## 9. 終わりの状態

- 端末: 4a4eb641 (y8/patchify、計測なし) のファームを app_only で焼いたまま。storage は焼く前のまま。
  /etc/system_conf.toml は元の中身 (md5 で確認)。/home は触っていない (試しのファイルは消した)。
- capture: USB ホスト PC で動かしたまま (reset で 13:21 に開いた。7 章の操作を待つ)。
- /home の控え: `~/asterism_keys/devices/naryav3-c4823c/home_backup_serial_20261211-131211/` (99 ファイル・18 ディレクトリ・
  543,562 B、manifest の complete=true、700/600)。
- 戻すときは、焼く前のファーム (3.5.1) を焼き直す (app_only。区画の形は同じ)。/home が読めなくなったときは
  `rake flash:keep_home_serial BUSID=3-2.3.2 BACKUP=<上の控え>` (全体を焼き、控えを書き戻す。/etc/wifi.toml と
  /etc/system_conf.toml は守られないので、tmp/s3c/conf/sc_orig.toml を後で put する)。
- build/ は NARYAv3 のまま残した (次に P4 を焼くときは clean_all から)。
