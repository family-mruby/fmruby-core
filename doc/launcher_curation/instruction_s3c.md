# S3C の指示: 実機の Retro (S3) で、今日の直しを確かめる

> 対象: サブ (Opus) | 作業場所: fmruby-core の本体 checkout、ブランチ y8/patchify (push 済み) | 2026-12-11

ユーザの決定 (2026-12-11): **今 S3 で確かめる**。S3 でまだ動かしていないもの:

1. **littlefs のメモリマップ** (R2 の A、`CONFIG_LITTLEFS_MMAP_PARTITION=y`、S3 では初めて): 起動のログに
   `esp_littlefs could not map data` が無く、storage が mount され、デスクトップが上がる。起動の時間 (R2 の boot_times の測り方) を
   前のファーム (焼く前に今の端末のログで取る) と比べる。書いた直後の読み戻し (設定の保存がリセット後も残る、など R2 と同じ形で
   できる範囲) を確かめる。M1| の内蔵 RAM の行を前と比べ、増えていないこと。
2. **Spinel のデスクトップの読み直し** (L5f): Retro の既定は Spinel のデスクトップ。Reload を 30 回して、`fmrb_app:` の
   プールの % が平らなこと (L5f の sim の Retro では 29〜30%)。Reload の時間 (R1・R2 の測り方)。
   Retro は画面を遠隔で操作できない。Reload を自分で起こす手段 (debug・シリアル・端末側の道具) があれば使い、無ければ
   **止まって返す** (親がユーザに操作を頼む)。
3. **シェルの less・cat** (SH1・SH2、プール 800 KB): /help/en.md を cat・less で開いて、シェルが応え続けるか。これも操作が要る。
   自分で起こせなければ 2 と同じく止まって返す。手順は report に書いておく。
4. B' (MRB_FLATTEN を外した mruby) の S3 での `fmrb_task:` の stack の Free 列。前のファームと比べる。

## 端末と焼き方

- S3 (NARYAv3、busid 3-2.3.2)。焼く前に busid と `Chip is ESP32-S3` を確かめる。ほかの端末は使わない。
- **焼く前に /home を控える** (シリアルのファイル転送、keep_home_serial。memory と CLAUDE.md の手順)。区画の中身の読み方が変わる
  (メモリマップ) ので、`app_sync` で焼き、/home が読めることを焼いた後に確かめる。
- ビルドは本体で `FMRB_HW_TARGET=NARYAv3 rake build:esp32` (build/fmrb_build_options.json の食い違いで止まったら、その案内どおり
  `rake clean_all`)。sim は使わない (親が使っていることがある)。
- 音を出すアプリは起こさない。

## 止まる条件

- 起動しない・map の失敗・/home が読めない (焼く前の控えから戻す手順を report に書き、戻してから止まる)。内蔵 RAM が増える。
- 画面の操作が要る所 (上の 2・3)。

## 書くもの

- report/s3c.md (常体)。コミットは report だけ (英文、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>)。push しない。
  用語: callback は「コールバック」。終わったら build/ は残してよい (次に P4 を焼くとき作り直す)。
