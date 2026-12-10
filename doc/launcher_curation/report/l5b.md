# L5b の報告: P4 の区画を動かし、Modern のデスクトップを Spinel (-Os) にする (止まった)

> 状態: 止まった (速さと内蔵 RAM の 2 つの止まる条件) | 更新: 2026-12-10 | 切り替えはしていない。直しは差分にして残し、木は元に戻した。fmruby-core は y8/patchify にこの report の 1 コミットだけ (push していない)

## 1. 結論

- 指示の 4 つ (区画・デスクトップの TU だけ -Os・Modern の既定を Spinel・VM プール 1,024 KB) は形にして、組めて動くところまで
  確かめた。-Os で ESP32 の Modern のファームは区画に入り、新しい区画で空きは 11〜13%。
- しかし止まる条件に 2 つ当たったので、コミットせずに返す。
  1. **-Os が mruby より遅い操作がある**: ランチャーの読み直し (Reload) の 5〜7 回に 1 回、Spinel のデスクトップに
     +330〜440 ms の止まりが出る (sim)。そのときプールが 260〜400 KB 減っているので、Spinel の大きい回収 (full GC) の止まり。
     -O2 でも同じに出るので -Os のせいではなく、Spinel のデスクトップの性質。mruby のデスクトップでは 1 回も出ない (19 回)。
     止まりの無い回は Spinel が 10〜20 ms 速いだけで、**「mruby より十分速い」は sim では示せなかった** (4 章)。
  2. **内蔵 RAM が増える**: DIRAM が TAB5 +80 B・COREP4X +88 B (regress:size が FAIL)。同じ日の mruby のデスクトップの
     TAB5・NARYAv4 (L5 の 3 章) と比べても、TAB5・NARYAv4 とも +80 B。Spinel のデスクトップの TU の静的な内蔵 RAM
     (96 B) にあたる。
- 直しは `tmp/l5b/l5b_switch.patch` (gitignore) に残した (6 章)。`git apply` で戻せる。

## 2. やったこと (差分に残したもの)

### 2.1 P4 の区画 (config/partitions_p4_common.csv)

| 区画 | 前 | 後 |
|---|---|---|
| factory | 0x10000、0x7F0000 (7.94 MB) | 0x10000、0x8F0000 (8.94 MB) |
| storage | 0x800000、0x6B0000 (6.69 MB) | 0x900000、0x5B0000 (5.69 MB) |
| font_ja | 0xEB0000、0x150000 | 変わらない (ビルドの flasher_args.json で 0xeb0000 を確かめた) |

区画の表を読む所を洗った。大きさ・番地を直書きしている所は無かった。

| 読む所 | どう読むか | 区画の変更で |
|---|---|---|
| storage の像 (CMakeLists.txt の littlefs_create_partition_image) | 区画の大きさから作る | そのまま (像は 5,963,776 B になった) |
| font_ja の像 (CMakeLists.txt) | partition_table_get_partition_info | そのまま |
| app_sync の layout の確かめ (tools/fmrb_flash_keep.rb layout) | ビルドの partition-table.bin の storage・font_ja と、端末の /status の layout を比べる | storage の番地と大きさが変わるので、古い表の端末では止まって keep_home を案内する (今の仕組みのまま正しく動く) |
| keep_home (WiFi、rake flash:keep_home・MCP の keep_home) | /home をファイルで控え、全部焼いて書き戻す | 番地に依らない |
| keep_home_serial (3.2.0 以降のシリアル) | ファイルで控える | 番地に依らない |
| keep_home_serial READ_FLASH=1 (3.2.0 より前の端末) | **ビルドの** storage の番地と大きさで端末を read_flash していた | **区画が動くと端末の古い storage を読み損なう**。端末の区画の表 (0x8000) を先に読み、その storage の番地と大きさで読むように直した (rakelib/device.rake、`flash_keep_board_storage`)。仕組みは変えていない。parser は今の build の表で確かめた (NARYAv3 で 0x810000・0x7f0000) |
| installer の stage (family-mruby-installer scripts/stage-firmware.sh)・release の stash (.github/scripts/stash-core-build.sh) | flasher_args.json から番地を取る | そのまま |
| MCP の flash・serial | 番地を持たない | そのまま |
| doc/reference/flash_layout.md | 2.1 の表 | 直した (差分に入っている) |

### 2.2 デスクトップの TU だけ -Os (main/CMakeLists.txt)

`system_desktop_combined.c` の `set_source_files_properties` の COMPILE_OPTIONS に、`FMRB_BUILD_IS_MODERN` (P4 と
Modern の sim) のときだけ `-Os` を足す。部品の `-O2` より後に並ぶので効く (sim の compile_commands.json で
`-Os -O2 -Os` の並びを確かめた)。ほかの Spinel のプログラム・ファームのほか・sdkconfig は変えていない。Retro は -O2 のまま。

### 2.3 Modern の既定を Spinel のデスクトップに

L5 の差分 (Rakefile の MODERN_BUILD_DEFAULTS、tools/regress/targets.rb の SPINEL_DESKTOP、config/build.env のコメント)
をそのまま当て、Rakefile のコメントに区画・-Os・プールのことを足した。

### 2.4 デスクトップの VM プール (fmrb_mem_config.h)

ESP32 の Modern の分岐の中で、`FMRB_APP_ENGINE_DESKTOP_SPINEL` のときだけ 1,024 KB、それ以外は 1,536 KB。
この macro は main の部品にしか付いていなかったので、プールの配列を持つ fmrb_mem の部品にも同じ環境変数から付けた
(components/fmrb_mem/CMakeLists.txt)。sim・ネイティブ版・ブラウザ版は CONFIG_IDF_TARGET_LINUX の分岐が先なので
変わらない。注釈に理由と数 (sim の使用量・Retro は 800 KB・7 割の決まり) を書いた。

## 3. 大きさ (ESP32 の Modern、`rake regress:size ONLY=tab5,naryav4,corep4x`、Spinel のデスクトップ -Os、新しい区画)

| 端末 | DIRAM | app の像 | 区画 (0x8F0000) の空き | 区画の空き (前の区画 0x7F0000 なら) |
|---|---|---|---|---|
| TAB5 | 129,312 (**+80**、FAIL) | 8,212,272 | 1,159,376 (12%) | 110,800 (1%) |
| NARYAv4 | 124,786 (基準より −410。基準が古い。L5 の mruby の数 124,706 からは +80) | 8,191,264 | 1,180,384 (13%) | 131,808 (2%) |
| COREP4X | 144,934 (**+88**、FAIL) | 8,321,600 | 1,050,048 (11%) | 1,472 (0%) |

- L5 の -O2 (TAB5 8,577,584) から -Os で **−365 KB**。mruby のデスクトップ (L5 の TAB5 7,592,448) からは +620 KB。
- Spinel の各 TU の静的な内蔵 RAM: desktop 96 B (PSRAM 20,644 B)。ほかは変わらない。
- storage (COREP4X の像 build/storage.bin の 0xFF でないブロック): **1,170 / 1,456 ブロック使用、空き 286 (1,144 KB)**。
  手元だけの物 (L1 の 3 章で約 456 ブロック: AREA512 の 11 本・flash_local の /home・flash/cache) を含む数で、リリース相当は
  約 714 ブロック (約 2.8 MB) 使用・約 740 ブロック (約 3 MB) 空きの見込み。TAB5・NARYAv4 は COREP4X より
  852x480 の壁紙 2 枚を外すだけ多く外すので、少し空きが多い (同じ表から測っていない)。
- 区画の表が変わるので、今ある P4 の端末は次の書き込みで一度 keep_home つきの全部の書き込みが要る (flash_layout.md に書いた。
  この文書の直しも差分の中)。

## 4. 速さ (sim の Modern 426x240、TAB5 の構成)

### 4.1 測り方

- 道具: graphics-audio の容器の中で、共有メモリの画面 (メニューバーの 12 行を除く) を 1 ms ごとに見て、入力を送った後
  **画面が変わらなくなる (1.5 秒) までの最後の変化**の時刻を取る (scratchpad の probe.py)。入力は注入の socket に直接送る。
- 操作: ランチャーを開く (アイコンの double click)・タブ (Games・All)・Reload (F5)・ランチャーを閉じる (デスクトップの
  再描画)・ファイルマネージャーを開く・/app に入る・/ に戻る・閉じる (デスクトップの再描画)。各 5 回の中央値。
- 加えて、デスクトップの自分のログ (`Launcher: rescan start` → `apps found` → `rescan done`、ms の時刻つき) で読み直しを
  8〜20 回測った。これが既にある計測の口。
- 3 つのビルドは同じ木で、-O2 は CMake の 1 行を一時的に外して作り、mruby は `FMRB_APP_ENGINE_DESKTOP=mruby`
  (`rake clean:linux` から。7 章の罠)。どれも起動して 10 秒後から測った。

### 4.2 画面が落ち着くまで (ms、中央値)

| 操作 | mruby | Spinel -O2 | Spinel -Os |
|---|---|---|---|
| ランチャーを開く | 79 | 80 | 70 |
| タブ Games | 218 | 200 | 217 |
| タブ All | 216 | 201 | 181 |
| Reload (読み直し) | 1,769 | 1,835 | 1,575 |
| ランチャーを閉じる | 84 | 83 | 80 |
| ファイルマネージャーを開く | 81 | 85 | 98 |
| /app に入る | 38 | 38 | 71 |
| / に戻る | 50 | 42 | 51 |
| ファイルマネージャーを閉じる | 81 | 95 | 84 |

- 値は 33 ms 刻みに並ぶ (画面の送りが約 30 枚/秒)。**3 つの差はこの刻みの中**で、順位は回ごとに入れ替わる。
  sim では、デスクトップの仕事はこの刻みより小さい (下の CPU 時間) ので、画面の時間では区別できない。

### 4.3 読み直し (デスクトップのログ、ms)

| | 回数 | 中央値 (start → done) | 走査 (start → apps found) の中央値 | +300 ms を超えた回 |
|---|---|---|---|---|
| mruby | 19 | 693〜694 | 683〜684 | 0 |
| Spinel -O2 | 8 | 678 | 669 | 1 (998) |
| Spinel -Os | 8 + 20 | 673〜677 | 663〜668 | 1/8 (1,031)、3/20 (1,035・1,114・1,074) |

- 読み直しは 1 回の update で 1 つの分類 (/app/game など) を読む刻み方 (launcher.rb `rescan_step`) なので、wall の大半は
  update の間隔。Spinel は止まりの無い回で 15〜20 ms 速い。
- **遅い回は Spinel の大きい回収**: その回の `rescan done` だけプールが大きく減る (−258 KB・−262 KB・−396 KB。ほかの回は
  +20〜260 KB)。デスクトップのタスクの CPU 時間も、その回だけ 200〜680 ms に跳ねる (ふだんは 55 ms 前後。mruby は
  どの回も 63〜65 ms)。mruby は回収を少しずつ進める (idle_gc) ので跳ねない。
- 補足: CPU を 1 コアの 10% に絞った sim (docker の cpu-quota。ESP32 の遅さの代わり) でも同じで、Spinel は 1,300〜1,330 ms
  と 700〜890 ms の二つに分かれ、mruby は 714〜737 ms に揃った (走査の中央値: mruby 722、-O2 862、-Os 886)。

### 4.4 デスクトップのタスクの CPU 時間 (ms、中央値、/proc の schedstat、待ちの時間を除く)

| 操作 | mruby | Spinel -O2 | Spinel -Os |
|---|---|---|---|
| タブ Games | 5.0 | 9.4 | 11.8 |
| タブ All | 3.9 | 8.2 | 10.8 |
| Reload | 63.9 | 404.5 (回収の回を含む) | 216.7 (同) |
| /app に入る | 10.5 | 9.8 | 8.2 |
| / に戻る | 9.4 | 6.5 | 9.2 |

- 「デスクトップのタスク」は Reload で一番 CPU が増えるスレッドとして選んだ (FreeRTOS の Linux 版はスレッドに名前が無い)。
  1 回 10 ms ほどの所はゆれが大きく、数 ms の差は確かでない。タブで Spinel の方が多いのは、本当なら描き方の差
  (1 回の描画で作る文字列など) で、-O2 と -Os の差 (2〜3 ms) より大きい。
- -O2 と -Os の差: 画面の時間・ログの時間とも区別できない (同じ刻みの中)。-Os が遅くなった操作は見えなかった。

### 4.5 判断に要ること

- sim はホストの CPU が ESP32 の数十倍速く、デスクトップの操作は update の間隔と画面の送りで決まるので、
  **mruby と Spinel の差は sim の wall では出ない**。実機での比べ (Tab5 か P4-Nano で、`Launcher: rescan` の行・
  タブの切り替え) が要る。Retro は既に Spinel のデスクトップで動いているが、mruby と比べた数は見当たらなかった。
- 回収の止まりは Spinel のデスクトップの性質で、-Os では変わらない。sim で 330〜440 ms なので、実機ではもっと長いはず。
  Retro で目立つ話は今まで無い (要確認)。
- 関連して見つけたこと: system_desktop.app.rb は pool_usage が 64% 以上のとき `GC.step` を 40 ms 回す。Spinel では
  `GC.step` が何もしない (fmrb_app_base_spinel.rb) ので、この 40 ms はただの空回りになる。sim の最大は 58% で当たって
  いないが、ESP32 の 1,024 KB のプールで 64% を超えると、update ごとに 40 ms を捨てる。

## 5. VM プール

| | 全体 | 起動 10 秒後 | 回収の後 (操作の後) | 読み直しの間の最大 (ps を 0.1 秒ごと) | ログの最大 (`pool N%`) |
|---|---|---|---|---|---|
| sim、mruby | 1,536 KB | 941,360 | 947,312 | 986,600 | — |
| sim、Spinel -O2 | 1,536 KB | 450,600 | 475,664 | 734,560 | — |
| sim、Spinel -Os | 1,536 KB | 450,680 | 487,400 | 668,160 | 58% (約 912 KB、20 回の読み直しの最大) |
| ESP32 Modern、Spinel (差分) | **1,024 KB** (前 1,536 KB) | 実機の起動ログの `pools` の行で後で確かめる | | | |

- 「ログの最大」は回収の直前の数で、ps の見本取りより大きく出る。sim は 64 bit の物の形で、ESP32 の約 2 倍。
  Spinel の回収の始まりは プール ÷ 32 (sim 48 KB、ESP32 1,024 KB なら 32 KB) で決まる。
- 1,024 KB の 7 割は 717 KB。sim の 912 KB の半分 (約 456 KB) なら 45%。Retro は同じ Spinel のデスクトップを 800 KB で
  動かしている (起動 325〜367 KB)。
- `rake regress:run` は止まったので流していない (L5 の数: Modern の Spinel のデスクトップ idle 298,168 B)。

## 6. 残した差分

`fmruby-core/tmp/l5b/l5b_switch.patch` (gitignore。写しは scratchpad にも)。9 ファイル:
Rakefile・config/build.env・tools/regress/targets.rb (L5 の切り替え)、config/partitions_p4_common.csv、
main/CMakeLists.txt (-Os)、components/fmrb_common/include/fmrb_mem_config.h と components/fmrb_mem/CMakeLists.txt
(プール)、rakelib/device.rake (READ_FLASH の直し)、doc/reference/flash_layout.md。

## 7. 道具で見つけたこと

- **sim のビルド (`rake build:linux`) は、エンジンの環境変数を変えても CMake を構成し直さない**。
  `FMRB_APP_ENGINE_DESKTOP=mruby rake build:linux` は Spinel のデスクトップのまま組み上がり、印
  (build-linux/fmrb_build_stamp.json) には `"desktop": "mruby"` と書く。ESP32 の build_options の守りに当たるものが
  sim には無い。最初の mruby の計測はこれで Spinel を測っていて、`rake clean:linux` から作り直した。
- sim_up (MCP) は `.env`・config/build.env の HW ターゲット (NARYAv3) で解像度を照合するので、`FMRB_HW_TARGET=TAB5` で
  作った Modern の sim は断られる。CLI の `FMRB_HW_TARGET=TAB5 tools/dev_run_check.sh --keep` で起こした。
- regress:size の NARYAv4 の基準は古い (libmruby が +797 KB と出る)。基準の更新は親。

## 8. 選べること (ユーザが決める)

1. 実機 (P4-Nano か Tab5) で mruby と Spinel -Os のデスクトップを比べてから決める: 差分を当てて keep_home で焼き、
   `Launcher: rescan` の行・タブの切り替え・回収の止まり (`rescan done` のプールの減り) を見る。DIRAM の +80 B を受け入れるかも。
2. Spinel のデスクトップの回収の止まりを先に調べる (Spinel の回収を update の合間に分けて進める口、または
   デスクトップの読み直しの後に GC.start を呼んで止まりを Reload の中に寄せる、など)。
3. Modern は mruby のデスクトップのまま (区画も変えない)。L5 の 3 番。

## 9. 残り

- ビルドの置き場: build/ は NARYAv3 (esp32s3) に戻した (`size.rb --restore`)。build-linux/ は Retro の sim
  (NARYAv3、Spinel のデスクトップ) に作り直した。
- tmp/regress/size/tab5.json・naryav4.json・corep4x.json は今回の (Spinel -Os、新しい区画の) 数。
- 実機は触っていない。sim は止めた。
