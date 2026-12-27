# 指示書: C1〜C3 (Tab5 のカメラの gem)

> 状態: 進行中 | 更新: 2026-12-27 | plan.md の C1〜C3 を続けて行う。報告は report/c1c3.md

## 読む物

plan.md、README.md (2026-08 の検討。設定の値と危険箇所)、fmruby-core/CLAUDE.md、直下の doc/agent_workflow.md。
参考の実装: M5Stack の M5Tab5-UserDemo (`platforms/tab5/main/hal/components/hal_camera.cpp`、`components/m5stack_tab5/m5stack_tab5.c`)。コードを写すときはライセンスを確かめ、出典を書く。

## 分かっていること (2026-12-27 に調べた)

- IDF は v5.5.4 のまま。esp_video は IDF 5.4 以上。M5 の見本は esp_video 2.5.0 (esp_cam_sensor 2.6、esp_ipa 2.4)。IDF 6 では動かないという記述がある。
- esp_video は esp_h264 の版を固定して要求する (2.5.0 は 1.4.*、2.0.x と 1.x は 1.0.4)。こちらは `^1.1.0` をリモートデスクトップの H.264 に使っている。**版がぶつかる**ので、Tab5 の lock だけで解決するか、esp_video を使わず esp_cam_sensor + esp_driver_cam + ISP で組むかを、ここで決めて理由を報告に書く。
- 部品を機種で切り替えるやり方は main/idf_component.yml の `FMRB_ESP_HOSTED_LINE` (lock のファイルも機種の組ごとに分ける) が手本。NARYA v4 と CoreP4X に依存を足さない。
- M5 の見本は、SCCB に既にある I2C のバスを渡し、`dont_init_ldo = true`、reset と pwdn は無し、`VIDIOC_*` の順で RGB565 を取り、PPA で左右を反転している。24 MHz のクロックは GPIO36 に LEDC timer 0 で出す関数があるが、呼ばれているかは未確認。カメラの電源とリセットは IO エキスパンダの先で、どのピンかは未確認 (M5 の回路図と BSP で調べる)。
- こちらの I2C は LovyanGFX (タッチ・IO エキスパンダ) がレジスタを直接使っている (main/drivers/display_local/board/tab5/lgfx_tab5.hpp)。同じバスを `i2c_master` で取るとぶつかる。音の ES8388 がどう分け合っているか (main/drivers/audio_p4) を先に見る。
- LEDC はバックライトが ch7 を使っている。
- 端末はチップの rev v1.0 (`CONFIG_ESP32P4_SELECTS_REV_LESS_V3`)。M5 の見本は、この rev のときだけ SC202CS の黒の基準 (0x3907/0x3908) を 0 にしている。
- app の区画は 0x8F0000 (9,371,648 B)、今の Tab5 の app は約 9.0 MB。空きは 350 KB ほど。

## 触ってよい範囲

- fmruby-core の作業ブランチ `feature/tab5-camera` だけ。コミットは CLAUDE.md の規約で。push しない。
- `config/boards/tab5/sdkconfig.defaults` は、カメラに要る行だけ足してよい (ユーザの許可済み)。**足した行を報告に全部載せる**。ほかの機種の sdkconfig.defaults、submodule、`sdkconfig` の直接編集はしない。
- 部品を直接書き換えない。要るときは既にあるパッチの仕組みに乗せる。

## 端末 (Tab5)

- ユーザの許可済み: 電源を入れる、開発版を書き込む、撮る。ポートは MCP の `board_power`・`flash`・`serial_*`・`tab5_*` で扱う。始める前に音をミュートする。
- **/home はユーザの物**。`app_sync: true` か `app_only` で書き、全体の書き込みはしない。/home/asterism・wifi.toml・secrets.toml を読まない・出さない。
- 最初に、今の版で起動ログ・内蔵 RAM・PSRAM の空きを控える (前後の比較の元)。
- **カメラの映像 (写真、絵が写った画面の写し、絵の画素のファイル) を git の管理下に置かない** (2026-12-27 ユーザ)。リポジトリの中のフォルダには、.gitignore 済みの場所 (tmp/ など) にも置かず、scratchpad にだけ置く。見本や試験の絵が要るときは、作った図形か QR を使う。
- **撮った写真と画面の写しは、scratchpad にだけ置く。コミット・公開・報告への貼り付けをしない** (部屋や人が写るため)。報告には数値と、写り方の説明だけ (人や部屋の中の物は書かない)。
- 終わったら端末に送った試験の物 (写真を含む) を消し、電源を切る。
- P4-Nano と Retro は使わない。

## 確認 (これだけ)

1. C1: 1 枚の平均と分散、続けて撮った 2 枚の違い、暗い/明るいで変わること。
2. plan.md の受け入れ条件 1〜5 を Tab5 で。QR は、画面や紙をかざせる人がいなければ、保存した絵に QR を合成した物ではなく「未確認」と書く。
3. 受け入れ条件 6: NARYAv4 の lock の差分が無いこと。大きさは `rake regress:size` を NARYAv4 と Tab5 だけ。基準は更新しない (親が見る)。
4. 最後に `rake regress` を 1 回。直しのたびには流さない。

## 止まる条件

- app の空きが 100 KB を切る、内蔵 RAM の常時の使用が増える、I2C を分け合えない、リモートデスクトップや音が動かなくなる。
- ほかの機種の動き・区画・既定値を変える必要が出たとき。端末が起動しなくなったとき (戻すための書き込みは app だけ)。
- 仕様の選択が要るとき。止まったら、分かったことを報告に書いて返す。

## 報告 (report/c1c3.md)

経過、選んだ部品と版と理由、足した設定の行、ライセンスの条文の要点 (配布してよいか、ESP の製品に限るか) と THIRD_PARTY_LICENSES.md への追記、計測値 (開くまでの時間、1 枚の時間、更新の速さ、RAM、flash)、見立てと違った点、撤回した仮説、残件。コードのコメントは英語、絵文字なし。IP・ノード名・手元のパスを書かない。終わったら plan.md の状態と `rake docs:index`。
