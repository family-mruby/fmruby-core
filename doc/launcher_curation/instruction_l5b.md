# L5b の指示: P4 の区画を動かし、Modern のデスクトップを Spinel (-Os) にする

> 対象: サブ (Opus) | 作業場所: fmruby-core の本体 checkout、ブランチ y8/patchify | 2026-12-10

L5 (report/l5.md) で、Spinel のデスクトップは Modern で機能がそのまま動き VM プールが約 566 KB 減るが、ファームが
+985 KB で app の区画に入らないと分かった。ユーザの決定 (2026-12-10):

1. **P4 共通の区画表** (config/partitions_p4_common.csv): factory を +1 MB (0x7F0000 → 0x8F0000)、storage を −1 MB
   (0x6B0000 → 0x5B0000)。合計は変えないので font_ja の位置 (0xEB0000) は変わらないこと。区画表を読む所
   (fmrb_rd_fs・flash の keep_home・app_sync の layout の確かめ・installer の stage・storage の像の大きさ・doc/flash_layout)
   を洗い、大きさを直書きしている所があれば直す。
2. **デスクトップの TU だけ -Os**: Spinel が作る system_desktop_combined.c 1 つにだけ (CMake の set_source_files_properties
   など)。ほかの Spinel のプログラム (エディタ・カーネル)・ファームのほかの部分・sdkconfig は変えない。Retro (S3) にも
   効くか (同じ TU) は、下の速さの数を見て決めるので、まず Modern だけに効く形にし、Retro に広げる案と数を report に書く。
3. **Modern (TAB5・NARYAv4・COREP4X、と sim の Modern) の既定を Spinel のデスクトップに** (L5 の
   scratchpad/l5_switch.patch か report 6 章の差分)。

4. **デスクトップの VM プール** (components/fmrb_common/include/fmrb_mem_config.h の FMRB_MEM_POOL_SIZE_SYSTEM_APP):
   ESP32 の Modern で、デスクトップが Spinel のとき (`FMRB_APP_ENGINE_DESKTOP_SPINEL`) だけ 1,536 KB → 1,024 KB。
   mruby のデスクトップで組めば自動で 1,536 KB に戻ること (2026-12-10 ユーザ)。注釈に理由と数 (sim の使用量・Retro は
   800 KB で動く・7 割の決まり) を書く。sim (Linux) の大きさは変えない。ランチャーの読み直しの直後の最大の使用量を sim で測って
   report に書き、実機では起動ログの `pools` の行で後で確かめると書く。

## 速さの確かめ (受け入れ条件)

sim の Modern で、mruby のデスクトップ・Spinel -O2・Spinel -Os の 3 つを、同じ操作で比べる: ランチャーを開いて描き終わるまで、
タブの切り替え、ファイルマネージャーを開いて一覧を描く、デスクトップの再描画。ログの時刻か計測の口 (既にあるもの) で ms を
出す (sim は ESP32 より速いので、比の比べ。ESP32 の実機は使わない)。**-Os が mruby より十分速い**ことを示す。
-O2 と -Os の差も書く。

## ほかの確かめ

- `FMRB_HW_TARGET=TAB5`・`NARYAv4`・`COREP4X` の `rake build:esp32` が通り、app の区画の空き (%)、DIRAM、storage.bin の
  使っているブロックと空きを出す。`rake regress:size ONLY=tab5,naryav4,corep4x` (基準の更新は親)。
- `rake regress`、`rake regress:run` (Modern のデスクトップの VM プール)、`rake regress:screens` (modern・modern-480、
  エディタの 1 打鍵を含む)。
- 実機は触らない。区画が変わったので、既にある端末は keep_home で焼き直しが要ることを report と doc/flash_layout に書く。

## 止まる条件

- -Os が mruby のデスクトップより遅い操作がある。
- 区画の変更で、keep_home・app_sync・installer のどれかが動かなくなる直しが要る (直せるなら直してよいが、仕組みを変えるなら止まる)。
- 内蔵 RAM が増える。sdkconfig の変更が要る。

コミット: 英文、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。push しない。自分のファイルだけ add。
report は doc/launcher_curation/report/l5b.md (常体)。build/ をどの機種で終えたか書く。
