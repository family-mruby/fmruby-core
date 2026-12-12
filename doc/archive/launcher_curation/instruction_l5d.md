# L5d の指示: P4-Nano (NARYAv4) の実機で mruby と Spinel のデスクトップを比べる

> 対象: サブ (Opus) | 作業場所: fmruby-core の本体 checkout、ブランチ y8/patchify | 2026-12-10

L5c (report/l5c.md) で Spinel のデスクトップの止まり (GC.step の空回り) を直し、sim では mruby とほぼ同じ速さになった。
ユーザの指示 (2026-12-10): **P4-Nano の実機で比べる**。結果で Modern の切り替え (L5b の差分) を決める。

## 端末

- P4-Nano (NARYAv4、USB ホスト PC の busid 3-2.3.4、ローカル /dev/ttyACM1)。電源は親が入れた。焼く前に busid とチップ (esp32p4) を確かめる。
  ほかの端末 (Tab5・CoreP4X・S3) は触らない。
- 焼き方: MCP の flash を `app_sync: true` (ファームだけ書き、storage は WiFi で差分。/home を残す)。**区画は変えない**
  (L5b の区画の変更は入れない。-Os なら今の区画に 2% の空きで入る見込み。入らなければ止まる)。
- 画面の操作と時間の計測は tab5_* (board: "naryav4") とシリアルのログ (serial_start / serial_log)。音を出すアプリは起こさない。

## 比べる 2 つ (同じコミットのビルド同士)

1. 今の既定 (mruby のデスクトップ): `FMRB_HW_TARGET=NARYAv4 rake build:esp32`。
2. Spinel のデスクトップ: tmp/l5b/l5b_switch.patch から**区画の変更を除いた部分** (デスクトップの既定を Spinel・デスクトップの TU だけ -Os・
   Spinel のときのプール 1,024 KB) を当てて組む。ビルドの選択が変わるので `rake clean_all` を挟む。

## 測るもの (それぞれ同じ操作を 10 回以上)

- ランチャーを開く・タブの切り替え・読み直し (Reload)・ファイルマネージャーを開いて /app に入る。ログの時刻 (`rescan done` ほか、
  L5b・L5c の測り方) と tab5_screenshot で、操作から画面が落ち着くまでの ms。中央値と最大。200 ms を超える止まりの回数。
- 起動の時間 (電源の入れ直しからデスクトップが出るまで、`M1|` の行と時刻)。
- 内蔵 RAM (周期ダンプの `IRAM free:`・DIRAM)、デスクトップの VM プールの使用量 (起動後・読み直し 10 回の後の最大、`pools` の行)。
  1,024 KB で余裕があるか (7 割の決まり)。
- ESP32 での GC.start 1 回の時間 (L5c の残り)。

## 終わり方

- **最後に今の既定 (mruby) のファームで焼き直して戻す** (app_sync)。差分は戻し、木をコミット 7f9215bb の後の状態にする。
  build/ は NARYAv4 のまま残してよい (どの機種で終えたか書く)。
- report は doc/launcher_curation/report/l5d.md (常体): 表 (mruby / Spinel -Os)、見立てと違った点、切り替えてよいかの材料。
- コミットは report だけ (英文、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>)。push しない。

## 止まる条件

- Spinel のファームが今の区画に入らない。焼いた端末が上がらない (Guru・abort)、WiFi で届かない状態が続く。
- ユーザの操作が要る (ボタン・bind)。シリアルの不調は、まず board_power の cycle を試す。
