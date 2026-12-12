# RO1 の報告: mrb_ro_data_p の直しを S3 で確かめ、P4 にも入れる

> 状態: 済 | 更新: 2026-12-11 | S3 で問題なし (内蔵 RAM は 3.5.1 より +244〜260 B、ファイルから読むアプリ・リテラルの書き換え・crash の印 0)。checkpoint はコードを読んで壊れないと判断し、P4 に入れた後の P4-Nano ではネイティブ版との間で実際に運べた (regress:checkpoint の実機の場面が ok)。P4 にも入れた (3c897c2a): P4-Nano のデスクトップ 895,360 → 704,840 B、シェル 544,176 → 447,968 B。内蔵 RAM は変わらない

## 1. 結論

| 項目 | 結果 |
|---|---|
| S3 の起動 | M1 の littlefs_mount 307,164 (3.5.1 の 306,920 より +244。M1 の見込みどおり)。待機の `IRAM free` は同じ条件の SH3 の版より +328 (3 章) |
| ファイルから読むアプリ (S3) | Kamon・PicoRuby demo が上がり、周期ダンプが続き、crash の印 0。PicoRuby demo のプールは直す前 (4a4eb641) より −13.5 KB |
| リテラルの書き換え (S3・P4) | ファームの mrblib の文字列リテラル (ROM を指す `/usr/share/asterism/icon.png`) から作った String を 11 通りに書き換えても、次の呼び出しは元の値。両機種で ok=2 ng=0 |
| checkpoint | S3 は WiFi を上げない構成のため運んでいない。書き出しは中身を値で写し、irep の印 (静的な文字列の印) をハッシュに入れず、読み戻しは自分で確保するので、ROM を指す irep・文字列・シンボルでも壊れない (4 章)。P4 に入れた後、`rake regress:checkpoint BOARD=naryav4 BOARD_ONLY=1 ONLY=standard` の実機の場面がすべて ok |
| P4 に入れた | 3c897c2a。範囲は S3 と同じ `_rodata_start.._rodata_end` (P4 では 0x40440020..0x4072ce4c、5 章) |
| P4 のプール (同じコミットの有り無し) | デスクトップ (mruby) 895,360 → 704,840 B (−190,520)、Peak 1,062,704 → 872,392、シェル 544,176 → 447,968 B (−96,208)、Kamon 416,744 → 398,952 B (−17,792) |
| P4 の内蔵 RAM | M1 は wifi_rd まで ±12 B。待機の `IRAM free` は有りが 209,108・209,088・209,484〜209,588 (3 回)、無しが 209,508〜209,640・209,104 (2 回) で、起動ごとの揺れの中 (6 章) |
| 回帰 | `rake regress` ok (host 45 suites、描画 368 runs)、`regress:size` ok (NARYAv3 DIRAM −320、TAB5 −328、NARYAv4 −818)、`regress:run` ok (sim は変わらない) |

- 止まる条件には当たらない (壊れる経路は見つからない、内蔵 RAM は増えない、両機種とも上がる、仕様は変えていない)。

## 2. 端末と焼き方

- S3 (NARYAv3、USB ホスト PC の busid 3-2.3.2、local)。焼く前に `fmrb_remote_usb.rb target --build build 3-2.3.2` が 3-2.3.2、
  esptool の chip_id が `Chip is ESP32-S3 (QFN56) (revision v0.2)`・MAC 44:1b:f6:c4:82:3c。
- P4-Nano (NARYAv4、busid 3-2.3.4、local、/dev/ttyACM1)。焼く前に毎回 target が 3-2.3.4、chip_id が `Chip is ESP32-P4 (revision v3.1)`・
  MAC e8:f6:0a:e3:b4:ca。焼きは `fmrb_remote_usb.rb flash 3-2.3.4 --build build --app-only` (USB ホスト PC で 921600)。
  ログは USB ホスト PC で capture を動かして `fmrb_remote_usb.rb log 3-2.3.4` で読んだ。
- どれも app_only。storage は焼いていない。P4 は最初に mute した (/etc/system_conf.toml に残る)。

## 3. S3 で確かめたこと (y8/patchify の 94fb3640)

### 3.1 起動の内蔵 RAM

| M1 / 周期ダンプ | 3.5.1 | SH3 の版 (37db4b7e) | 今 (94fb3640) | 3.5.1 との差 |
|---|---:|---:|---:|---:|
| boot_start | | 320,292 | 320,612 | |
| littlefs_mount | 306,920 | 306,844 | **307,164** | **+244** |
| usb_host | 295,028 | 294,956 | 295,276 | +248 |
| host_ready | 263,568 (下の注) | 263,488 | 263,808 | +240 |
| spawn:fmrb_kernel | | 246,492 | 246,824 | |
| 待機の `IRAM free` | 142,904 (下の注) | 138,356 | **138,684**・138,672 | 約 +260 |

- 同じファームでも、hal から host_task_entry の段で約 4.4 KB 違う起動が 2 通りある (4a4eb641 で 268,032 と 263,576 の両方が
  capture にある)。S3C の「前」(3.5.1) の 142,904 は多い方の起動、今日の起動はどれも少ない方。少ない方の 3.5.1 の
  host_ready は 263,568 で、今は +240。待機の値は 3.5.1 の多い方から 4,480 を引いた 138,424 と比べて約 +260。
  ファームの違いではないので、この 4.4 KB の差はここでは追っていない。
- M1 の見込み (report/m1.md: littlefs_mount 約 307,164、待機 約 +252) どおり。SH3 の版との差は各段 +320〜+332 で、M1 の
  登録簿の PSRAM 化 (b4876a50) の分。
- ファームの大きさは 7,460,736 B。

### 3.2 ファイルから読む mruby のアプリ

/etc/system_conf.toml の `startup_app` を書き換えて (シリアルのファイル転送、USB ホスト PC の `fmrb_remote_usb.rb run`) 起こした。
Kamon は S3 の storage にある (/app/demo/kamon.app.rb)。音は出さない。

| アプリ | コンパイルの後の used | 周期ダンプの Used | Peak | 比べ |
|---|---:|---:|---:|---|
| Kamon (プール 532 KB) | 339,520 | 397,344 | 438,864 | (前の値なし) |
| PicoRuby demo (プール 1 MB) | 414,368 | 486,456・492,544 | 660,544 | 4a4eb641 (直す前) は 427,904・500,376・506,464・674,080。−13.5〜13.9 KB |

- どちらも周期ダンプが続き、`Guru`・`abort`・NoMemoryError は 0。Kamon のスタックの Free は 8,592、PicoRuby demo は 8,604。
- PicoRuby demo は最初の Shapes のページのまま (Sound のページは開いていない)。

### 3.3 リテラルの書き換え

試験のアプリ (tmp/ro1/ro1_lit.app.rb、コミットしていない) を /app/test に置き、startup_app で起こした。ファームの gem の
mrblib のメソッドが返す文字列リテラルを受け取り、11 通りに書き換え (`<<`・`upcase!`・`reverse!`・`setbyte`・`concat`・`insert`・
`sub!`・`tr!`・`[]=`・`replace`・`clear`)、`dup` したものも書き換え、GC.start の後にもう一度呼んで元の値と比べる。

- 使ったメソッド: picoruby-asterism の `Asterism.default_icon_path` (`"/usr/share/asterism/icon.png"`、28 B) と
  `Asterism.default_profile_kind` (`"picoruby"`、8 B)。mruby は 11 B (32 ビット) までの文字列を String の中に写す
  (str_new_static の embed) ので、ROM を指したままの String になるのは前者。後者は写しの比べとして残した。
- 結果: `RO1LIT kind ok picoruby`・`RO1LIT icon ok /usr/share/asterism/icon.png`・`result probes=2 ok=2 ng=0`。11 の書き換えは
  どれも例外なく通った (skipped の行なし)。
- 仕組み: OP_STRING は pool の印が静的 (IREP_TT_SSTR、mrb_read_irep が ROM の irep に付ける) なら mrb_str_new_static で ROM を
  指す String を作り、書き換えの前に str_modify が RSTR_NOFREE の String を自分のバッファへ写す。ROM に書くことはない
  (ROM に書けば書き込みの例外で止まるので、壊れ方は黙らない)。
- 終わってから /app/test (元は無かった) を消し、/etc/system_conf.toml を元に戻した (md5 efb5cb6b…、次の起動で
  `startup_app = ""`、待機の IRAM free 138,672)。

## 4. checkpoint (コードを読んだ判断)

S3 は `wifi_auto_start = false` で、checkpoint の実機の道具 (tools/regress/checkpoint_board.rb) は WiFi の開発用の遠隔操作
(/app/checkpoint・/app/move) を前提にする。S3 の設定を変えて WiFi・Asterism・checkpoint を 532 KB のプールで動かすのは
この段の範囲を超えるので、S3 ではコードを読んだ。対象は vendor/mruby-checkpoint (577c389、components の写しと同じ)。

| 書き出し・読み戻し | ROM を指すときの扱い | 判断 |
|---|---|---|
| String (checkpoint_dump.c 391 行) | `RSTRING_PTR`・`RSTRING_LEN` で中身を写す。NOFREE (ROM を指す) か否かを見ない | 壊れない (中身が出る) |
| irep (w_irep、786 行) | iseq は `irep->iseq` から `ilen` 分を写す。pool の文字列は `p->tt >> 2` の長さで `p->u.str` から写す。IREP_TT_STR (0) と IREP_TT_SSTR (2) はどちらも switch の default (文字列) に落ちる (数の型の印は奇数) | 壊れない |
| irep のハッシュ (checkpoint_irep_hash、checkpoint_perm.c 373 行) | 長さと中身だけを混ぜ、静的の印も番地も入れない。ホストで作る表 (ROM の irep を持たない) と端末で同じ値になる | 表との照合は変わらない |
| シンボル (sym_ref、98 行) | `mrb_sym_name_len` で名前の文字列を写す。静的なシンボル (名前が ROM) も同じ | 壊れない |
| 読み戻し (checkpoint_restore.c 306・322 行) | iseq・pool の文字列を mrb_malloc で確保して写し、IREP_TT_STR にする。シンボルは名前から intern し直す | ROM を指さない irep ができる |
| 読む側の mrblib の irep に結ぶ (GR_PERM_CARRIED) | ハッシュで結び、その irep の中身 (iseq・pool) は書かない (書いているのは irep の構造体の外のクラス・メソッドの表) | ROM に書かない |

- 書き換えが要る所 (永続オブジェクトの変更の記録、checkpoint_perm.c) は String の中身をダイジェストで比べるだけで、
  ROM の String を書き換える経路はない。
- 以上から、プールの外 (ファームの rodata) を指す文字列・irep・シンボルは、書き出しでは中身として出て、読み戻しでは
  読み手のプールに作り直される。壊れる経路は見つからなかった。

### P4 で実際に運んだ (P4 に入れた後)

`BUSID=3-2.3.4 rake regress:checkpoint BOARD=naryav4 BOARD_ONLY=1 ONLY=standard WEB=0` (2.3 分)。P4-Nano は
in-place の irep の版 (f5546efe、コードは 3c897c2a と同じ)。

```
board naryav4 (standard): ok (10 file(s) put there for the run; self on the board: a 4->5, b 3->4, main 4->5,
  t step 523 ms, image 25547 B; in: a 6->7, t step 365 ms, image 25073 B (2443 ms); out: a 10->11, t step 525 ms,
  image 25153 B (moved to rg-ckpt-a as PID 5); window: to the board and back; calls: moved, missing linux_settings,
  platform esp32 there, no @platform, associations read again; requires: refused before it stopped;
  no answer: refused (...; 40s)
checkpoint: ok (2.3 min)
```

- 端末の中で書き出して起こし直す (self)、ネイティブ版 (ROM の irep を持たない) から端末へ (in)、端末からネイティブ版へ
  (out)、Window のあるアプリの往復がどれも続きから動いた。端末の mrblib の irep は ROM を指し、ネイティブ版の irep は
  ヒープにあるので、ハッシュで結ぶ・中身を写す両方の向きが通ったことになる。
- 試験のアプリは道具が置いて消した (/app/test は残っていない)。S3 では流していない (上の理由)。

## 5. P4 に入れた

`perf(mruby): P4 ireps in the firmware are used in place too` (3c897c2a)。

- lib/upstream/family_mruby_esp32p4.rb に `MRB_USE_CUSTOM_RO_DATA_P`・`MRB_LINK_TIME_RO_DATA_P`。CMake の 2 か所
  (components/picoruby-esp32/CMakeLists.txt の ro_data.c、mruby_abi_defines.cmake の定義) の条件を esp32s3 と esp32p4 に。
  ro_data.c は同じもの (コメントに P4 のことを足した)。checkpoint の表の構成は前から 2 つの定義を外している (どちらの機種も)。
- 範囲の根拠 (ESP-IDF v5.5.4 の esp32p4 の sections.ld.in・memory.ld.in・esp_mmu_map.c):
  - P4 の flash の窓は 0x40000000 から。アプリの text (irom) と rodata (drom) が同じ窓にあり、`_rodata_start` は
    `.flash.appdesc` の頭 (= `_rodata_reserved_start`)、`_rodata_end` は `.flash.rodata` 等の終わり。この版では
    0x40440020..0x4072ce4c (2.9 MB)。
  - PSRAM (VM のプール) は 0x48000000 からの別の番地。PSRAM から XIP する設定 (SPIRAM_XIP_FROM_PSRAM) は使っていない。
  - メモリマップする区画 (storage・font_ja) は esp_mmu_map が置く。esp_mmu_map は起動時にアプリの irom・drom の範囲
    (`_instruction_reserved_*`・`_rodata_reserved_*`) を使用中にしておくので、写像はその外に来る。範囲は
    `_rodata_reserved_*` の内側なので、font_ja・storage の写像を真と答えることはない。
- ELF で `mrb_ro_data_p` が libmruby の load.o・string.o・symbol.o から参照されていることを確かめた (直す前の ELF には無い)。

## 6. P4-Nano で比べた値 (同じコミット 94fb3640 の有り無し、どちらも app_only)

| 値 | 無し | 有り | 差 |
|---|---:|---:|---:|
| デスクトップ (mruby、プール 1.5 MB) 待機の Used | 895,360 | 704,840 | −190,520 |
| 同 Peak | 1,062,704 | 872,392 | −190,312 |
| 同 Largest | 510,520 | 700,448 | +189,928 |
| シェル (プール 1 MB) の Used | 544,176 | 447,968 | −96,208 |
| 同 Peak | 545,480 | 449,272 | −96,208 |
| Kamon のコンパイルの後の used | 358,872 | 341,328 | −17,544 |
| Kamon の Used / Peak | 416,744 / 462,280 | 398,952 / 444,760 | −17,792 / −17,520 |
| M1 の wifi_rd | 213,660 | 213,652 | −8 |
| 待機の `IRAM free` | 209,508〜209,640 (1 回目)、209,104 (2 回目) | 209,108、209,088、209,484〜209,588 (3 回の起動) | 揺れの中 |

- シェルは tab5_app で `default/shell` を、Kamon は `/app/demo/kamon.app.rb` を起こした。Kamon は図柄の切り替え (花) と数の
  ステッパーを押して描き直した (画面で確認)。
- `IRAM free` は、有りの 2 回が 1 回目の無しより約 450 B 少なかったので、無しをもう一度焼いて起こし直した。2 回目の無しは
  209,104 で、有りと同じ。最後に焼いた有り (8 章) は 209,484〜209,588 で、1 回目の無しと同じ。M1 は wifi_rd まで差 ±12 B で、
  差は WiFi がつながった後に出る起動ごとの揺れ (有り・無しのどちらにも 209,1xx と 209,5xx の起動がある)。
- 周期ダンプのデスクトップの行が、起動直後に Used > Peak や Used + Free > Total の値を出すことがある (例: 1,164,248 /
  1,734,512 / 1,572,864)。直す前のファーム (この capture の古い起動) にも同じ形があり、ダンプが VM の動いている最中に
  プールの空きの一覧をたどるための読み違いで、この直しとは関係しない。次のダンプは正しい値に戻る。
- リテラルの試験 (3.3 と同じアプリを tab5_fs で /app/test に置いた): ok=2 ng=0。終わってから tests_clean で消した。
- ランチャーの再読込 (`Launcher: rescan no change (65 apps)`、`rescan done, pool 49% (+72KB)`)、タブの切り替え、
  ファイルマネージャー (/ と /app の一覧) が動いた (画面で確認)。crash の印は 0。

## 7. 回帰

| 道具 | 結果 |
|---|---|
| `rake regress` | `host: 45 suites, 45 passed, 0 failed`、`regress: 368 runs (87 scenes on 6 profiles), 368 passed, 0 failed` |
| `rake regress:size ONLY=narya_v3,naryav4,tab5` | `size: 3 boards vs baseline 47ea37fe,b84ccf11, ok`。DIRAM は NARYAv3 120,763 (−320)、TAB5 128,904 (−328)、NARYAv4 124,378 (−818)。どれも M1 (b4876a50) までの分で、この直しの静的な内蔵 RAM は 0 (size-components で NARYAv4 の libmruby.a internal −696・flash +789,493 は基準 b84ccf11 からの上流追従ほかの分) |
| `rake regress:run` | `sim: 2 families, ok`。retro の desktop 291K→299K、modern の desktop 858K など、基準の揺れの中。sim (Linux) にはこの直しが入らないので VM プールは変わらない (P4・S3 の ESP32 だけ)。基準の更新はしていない |

- 指示書の「regress:run で VM プールが減るはず」は sim には当たらない。減るのは ESP32 のファームだけで、値は 3・6 章の実機の
  周期ダンプ。

## 8. 終わりの状態

- コミット: 3c897c2a (P4 に入れた)、この report のコミット。push はしていない。
- P4-Nano: f5546efe (y8/patchify、コードは HEAD と同じ。その後のコミットは文書だけ) を app_only で焼いたまま、計測の差分なし。
  デスクトップが上がっている。mute は元 (muted: false、volume 7) に戻した。/app/test は残っていない。capture は元のとおり
  止めた。
- S3: 3dd7f02d (y8/patchify の HEAD、計測の差分なし) を app_only で焼いたまま。起動の M1 の littlefs_mount 307,164、crash の印 0。/etc/system_conf.toml は元の中身 (md5 efb5cb6b…、`startup_app = ""`)、/app/test は元のとおり無い。
  capture は USB ホスト PC で動かしたまま。
- USB ホスト PC の作業場所に送ったファイル (fmrb_serial_fs.rb・設定の 4 つ・試験のアプリ) は消した。
- 手元: fmruby-core/tmp/ro1/ (gitignore) に試験のアプリ (ro1_lit.app.rb・.app.toml) と設定の写し。
- /home/kishima/fmrb/wt/stack-s1 には触っていない。
