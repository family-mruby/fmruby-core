# M4 の 1 段目の結果: S3 で PSRAM の機械語が動いた

> 状態: 完了 | 更新: 2026-12-23 | Retro (NARYA v3) で、sdkconfig の変更なしに PSRAM の機械語が動いた。FFT Q15 は mruby 107 ms → 2.7 ms で flash と差がなく、呼ぶ手間は約 4 µs、短い制御の計算は 27 → 12 µs。生成部を作る段へ進む

## 番地 (IDF v5.5.4 のソースで確認)

- S3 は同じ PSRAM が、データ用 (`0x3C000000`〜) と命令用 (`0x42000000`〜) の 2 つの番地に見える。`soc/ext_mem_defs.h` に
  「I/D share the MMU linear address range」とあり、下の 25 ビットが同じ番地は、同じ MMU の表の同じ行を引く。IDF の
  `SPIRAM_FETCH_INSTRUCTIONS` も PSRAM の命令をこの形で動かす。だから**新しい割り当ては要らず、番地を読み替えるだけ**でよい。
- 読み替えは `code_runs_at` (`main/app/fmrb_app_native.c`) の 1 か所。`mmu_ll_vaddr_to_laddr`・`mmu_ll_laddr_to_vaddr` を使い、
  PSRAM の外と命令用の範囲の外は断る。P4 は番地が 1 つなので、そのまま返す。
- 命令用の番地からは 4 バイト単位でしか読めない。定数の表や名前は**データ用の番地**で読む必要があるので、塊の中の番地は 2 種類になる。
  塊の頭の空いていた 4 バイトに「命令の終わり」を書き、それより前を指す番地には命令用、後ろにはデータ用を足す。0 (P4) なら区別しない。

## 作った物

| 場所 | 中身 |
|---|---|
| `tools/paotblob --cpu s3` | `xtensa-esp32s3-elf-gcc -mlongcalls` で作る。`l32r` の定数は命令と同じ塊の前に置く。平方根の命令が無いので newlib の物を入れる |
| `src/paot_load.c` | 2 種類の番地の直し |
| `main/app/fmrb_app_native.c` | 番地の読み替え。データの書き戻し → 命令用の番地で無効化。その後、最初・中・最後の 4 バイトを両方の番地で読み比べ、違えば使わず Ruby で動く |
| CMake・`rakelib/build_options.rb` | S3 では `FMRB_PICO_AOT=2` だけが効く (`1` は今までどおり 0 と同じ)。コンパイラ本体は入れない |
| `tools/pico_aot_s3/make.rb` | 測るアプリ・塊・flash に置く同じ関数を作る |

呼び方は windowed ABI のまま。呼ぶ側 (flash) も呼ばれる側 (PSRAM の命令用の番地) も `0x40000000` 台なので、
窓の仕組みが使う上位 2 ビットが同じになる。`mrb_value` の並びの検査は `paot_bind.c` にあり、S3 のビルドでも通った。

## 確認

| | 結果 |
|---|---|
| S3 のビルド (`FMRB_PICO_AOT=2`) | 通る。sdkconfig の変更なし |
| 内蔵 RAM | +0 (`.iram0.text` 99,819、`.dram0.data` 22,444、`.dram0.bss` 13,856 バイトが、`0` のビルドと同じ) |
| flash | +22.5 KB (比べるために flash に置いた関数を含む)。PSRAM の静的な領域 +296 バイト |
| 番地の直し | host の試験を「書く番地と動く番地が別」の形に変えて合格 (102 件)。S3 の塊では、関数の番地だけが命令用になることを見た |
| `rake regress` | 57 組のうち 56 組と描画の記録 495 件が合格。`serial_fs:test` が 1 回落ちた (`state no wopen`)。単独で 2 回流すと 2 回とも 120 件合格。今回触っていない所で、原因は調べていない。`test/pico_aot/run.rb` は P4 の libmruby が無いので飛ばした |

## 端末で測る

`S3CHECK` で始まる行がシリアルに出る (`/tmp/s3check.txt` にも残る)。`ruby` = mruby、`flash` = ファームに入れた同じ関数、`psram` = 読み込んだ塊。

| 見る数字 | 進む条件 |
|---|---|
| `fft psram` ÷ `fft flash` | 2 倍以内 |
| `small psram: nop` | 40 µs 以下 |
| `small psram: control` | `small ruby: control` より速い |
| `sum`・`last` | `ruby`・`flash`・`psram` で同じ (`last` は単精度なので 1 の違いはありうる) |

結果 (2026-12-23、Retro、1 回あたり。FFT は 3 巡、小さい計算も 3 巡):

| | mruby | flash の機械語 | PSRAM の機械語 | 判断 |
|---|---:|---:|---:|---|
| FFT Q15 512 点 | 107.2 ms | 2.73〜2.76 ms | 2.65〜2.83 ms | 進む (1.0 倍、mruby の約 39 倍) |
| 同、最初の 1 回 | 107.4 ms | 2.9〜3.0 ms | 2.8〜3.2 ms | |
| 空のメソッド | 3.4〜3.5 µs | 4.1〜4.2 µs | 3.9〜4.0 µs | 進む (40 µs 以下) |
| 制御の 1 回 (角度の合成 + PID、`float32`) | 26.8〜26.9 µs | 11.4〜11.9 µs | 11.9〜12.6 µs | 進む (約 2.2 倍) |

- 答え (`sum`・`last`) は 3 つとも同じ。範囲の外の読み取りは `IndexError` になり、端末は落ちない。
- 制御の計算は 1 回が短く、呼ぶ手間とインスタンス変数の出し入れが大きい割合を占めると見ている (分けて測っていない)。

## 残り

- P4 のビルドと `test/pico_aot/run.rb` (P4 の libmruby が要る) を、この変更の後では通していない (P4 の C のコードは変わらず、番地の読み替えが素通しになるだけ)。
