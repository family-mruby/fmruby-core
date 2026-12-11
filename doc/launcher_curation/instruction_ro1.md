# RO1 の指示: mrb_ro_data_p の直しを S3 で確かめ、P4 にも入れる

> 対象: サブ (Opus) | 作業場所: fmruby-core の本体 checkout、ブランチ y8/patchify | 2026-12-11

SH3 (report/sh3.md) で、S3 だけ `MRB_USE_CUSTOM_RO_DATA_P` + `MRB_LINK_TIME_RO_DATA_P` と
lib/upstream/mruby-ro-data-esp32/ro_data.c (アプリのイメージの `_rodata_start.._rodata_end` だけ true) を入れた
(45027ef4)。ファームに組み込まれた irep を VM のプールへ写さずに使う。S3 のすべての mruby の VM に効く。
ユーザの決定 (2026-12-11): **残して確かめる。S3 で問題が無ければ P4 にも入れる**。

## 1. S3 で確かめる (端末は y8/patchify の HEAD。M1 の登録簿の PSRAM 化 b4876a50 も入っている)

- 起動: M1| の littlefs_mount の段と待機の `IRAM free` (M1 の見込み: 3.5.1 より約 +250 B。S3C の測り方と同じ)。
- **ファイルから読む mruby のアプリ** (.app.rb を実行時にコンパイルするもの。Kamon・MML など S3 の storage にあるもの、
  音を出さないものを選ぶ) を startup_app で起こし、動くこと・プールの値・crash の印 0 件。
  ファームの irep の文字列を変更する操作 (文字列リテラルへの `<<` や `upcase!` など) を含む小さい試験のアプリを /home か /app/test に置いて
  走らせ、元の文字列が壊れないこと (2 回目の呼び出しで同じ値) を確かめる。終わったら消す。
- **Asterism でアプリを運ぶ (checkpoint)**: S3 で取った checkpoint を別の端末 (sim か P4-Nano) で読み戻せるか、またはその逆。
  S3 は WiFi を上げない設定 (`wifi_auto_start = false`)。運ぶ経路が要るなら、設定を一時的に変えて戻すか、ファイル経由で
  運べる道具 (doc/checkpoint・tools/regress/checkpoint_board.rb) を使う。どうしても運べないなら、mruby-checkpoint の
  書き出し (checkpoint_dump.c) が、プールの外 (ファームの rodata) を指す文字列・irep・シンボルをどう扱うかをコードで読んで、
  壊れない根拠か壊れる経路を report に書く。
- `rake regress` (ホストの試験)。

## 2. P4 にも入れる (1 で問題が無かったときだけ)

- P4 (esp32p4) の側にも同じ定義と ro_data.c を効かせる。範囲は P4 のアプリのイメージの rodata (P4 の DROM の窓に何が載るかを
  調べて、PSRAM・メモリマップの storage・font_ja の写像を含めない)。
- P4-Nano (busid 3-2.3.4) に焼き (app_only、焼く前に busid と `Chip is ESP32-P4`)、シェルとデスクトップ (mruby) のプールの
  値を前後で比べる (tab5_* に board: "naryav4" で操作できる)。Reload・ランチャー・ファイルマネージャーが動くこと。
  音を出すアプリは起こさない (mute してよい、最後に戻す)。
- `rake regress`、`rake regress:size ONLY=narya_v3,naryav4,tab5`、`rake regress:run` (VM プールが減るはず。基準の更新は親)。

## 範囲と止まる条件

- 端末: S3 (3-2.3.2) と P4-Nano (3-2.3.4) だけ。焼く前に毎回 busid とチップを確かめる。storage は焼かない (app_only)。
  S3 の /etc/system_conf.toml を変えたら元に戻す (md5 efb5cb6b)。S3 の capture は動いている (serial_log で読む)。
- 止まる: 壊れる経路が見つかった (直さずに戻る)、内蔵 RAM が増える、端末が上がらない、画面の操作が要る、仕様が変わる直しが要る。
- 別のサブが worktree /home/kishima/fmrb/wt/stack-s1 を使うことがある。触らない。
- コミット: 英文、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。push しない。report は report/ro1.md (常体)。
  用語: callback は「コールバック」。最後に S3 と P4-Nano を y8/patchify の HEAD (計測なし) にしておく。
