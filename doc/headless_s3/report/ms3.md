# MS3 報告: Mini のファームからデスクトップとストアを外し、storage の像を git の木から作るようにした

> 状態: 完了 (検収待ち、StopWatch の実機確認は未実施) | 更新: 2026-12-22 | instruction_ms3.md の記録。ビルドの切り替え `FMRB_DESKTOP`・`FMRB_APPSTORE` (既定 1) を作り、Mini の 3 台の既定を 0 にした。アプリ領域は 3 台とも約 348.5 KB 減り、内蔵 RAM は変わらない。Mini で `boot_mode = "desktop"` を読んだときは警告を 1 行出して startup_app だけで起動する。storage の像は全端末で flash/ の git の物と rake setup の生成物だけから作るようにし、git の外の物 (sim の /home・ストアで入れたアプリ・cache・data) が載る不具合を直した。NARYAv3・TAB5 の像の中身は変わらない

## 1. デスクトップとストアを外した作り

- 切り替えは `FMRB_DESKTOP`・`FMRB_APPSTORE` (Rakefile の定数・ENGINE_ENV_OPTS・`MINI_BUILD_DEFAULTS`、`rakelib/build_options.rb`、
  `config/build.env` に説明、`tools/regress/targets.rb` の FIRMWARE_ENV・MINI_BUILD、test/build_options)。MS2 と同じく
  ESP32 のときだけ効き、Linux の sim・ネイティブ版・ブラウザ版は常に両方を持つ。変えるときは `rake clean_all` (build_options が止める)。
- 0 のとき main/CMakeLists.txt が `system_desktop.app.rb` (と system_desktop/ の部品) と `appstore.app.rb` のバイトコードを作らず、
  `FMRB_NO_DESKTOP`・`FMRB_NO_APPSTORE` を定義する。デスクトップが無いときはデスクトップの engine を `none` にする
  (Spinel のデスクトップも作らない。build_options でも `none` として記録する)。
- 起動の口 (`fmrb_app_spawner.c`): 組み込みのアプリの表から 2 つを外し、`system/desktop`・`default/appstore` を頼まれたら
  「the desktop / the App Store is not in this build」と警告のログを出して `FMRB_ERR_NOT_SUPPORTED` で断る (エディタと同じ形。落ちない)。
- misaki_8・checkpoint の表・transfer・shell は残した。

### boot_mode = "desktop" を Mini で読んだとき (選んだ振る舞い)

`fmrb_kernel.c` の設定の読み込みで、デスクトップの無いビルドが desktop (書いた場合・boot_mode を書いていない場合・system_conf が
読めない場合のどれも) になったら、

```
W fmrb_kernel: boot_mode desktop: the desktop is not in this build (FMRB_DESKTOP=0); starting startup_app alone
```

を出して単一アプリの起動 (boot_mode = "app") にする。startup_app があればそれが起き、空なら単一アプリの起動の既存の
「止まったときの画面」に理由 (`boot_mode is "app" but startup_app is empty.`) が出る。

- 理由: Mini で desktop を書くと、ほかの選び方では何も起きない黒い画面になる (カーネルは「Failed to spawn system desktop app」を
  ログに出すだけ)。startup_app を起こせば端末はいつもの仕事をし、ログにも理由が残る。設定ファイルは書き換えない。
- C の側で決めるので、Spinel のカーネル (Mini の既定) でも mruby のカーネルでも同じ。setup の画面 (BLE で設定を待つ) は今までどおり
  これより強い。
- 実機・sim では動かしていない (sim はデスクトップを持つ構成のため)。コードの道で確認した。

### 許可の一覧のアプリへの影響 (止まる条件の確認)

- Mini の像に載るアプリは welcome (StickS3・AtomS3R) と StopWatch のタイマーだけ。どちらもデスクトップ・ストアを使わない
  (welcome の「desktop」はコメントだけ)。
- 転送のアプリ (default/transfer、残す) は、アプリを受け取る前に聞く相手としてデスクトップが動いているかを `FmrbApp.ps` で見る
  (`can_ask?`)。Mini は前から単一アプリの起動でデスクトップが無く、この道は今と同じ (聞けないときの扱い) になる。
- シェルにストアを開く道は無い。デスクトップのランチャーとメニューのストアの入口はデスクトップと一緒に消える。
- 壊れる物は見つからなかった。

## 2. 大きさ (regress:size)

前は report/ms2.md の後の値 (同じ develop のコミット 6bdf8617 の木)。

| 端末 | アプリ領域 前 → 後 | 区画の空き 後 | DIRAM 前 → 後 |
|---|---|---|---|
| StickS3 | 5,310,000 → 4,961,504 (−348,496) | 1,526,560 (24%) | 109,691 → 109,691 (±0) |
| AtomS3R | 5,295,232 → 4,946,752 (−348,480) | 1,541,312 (24%) | 109,335 → 109,335 (±0) |
| StopWatch | 5,326,624 → 4,978,112 (−348,512) | 3,344,960 (40%) | 109,787 → 109,787 (±0) |
| NARYAv3 | 7,640,160 → 7,640,160 (±0) | 748,448 (9%) | 120,763 → 120,763 (±0) |

- 減った量はデスクトップ 257 KB + ストア 93 KB の見立てとほぼ同じ。IRAM・その他の内蔵 RAM は 4 台とも変わらない。
- NARYAv3 は、この worktree で直す前 (stash した同じコミット) と後を同じ道具で作って比べた。report/ms2.md の 7,637,376 は
  別の作業の木で測った値で、同じコミットのビルド同士では差は無い。
- regress:size の「FAILED」は基準 (test/regress/size_baseline.json、MS1 より前) との差で、StopWatch は基準が無いため。基準は直していない。

## 3. storage の像を git の木から作る (MS1 の不具合)

- **作り**: `rake build:esp32` がホストで `git ls-files flash` と、rake setup が flash/ に作る git の外の生成物
  (`flash/help`・`flash/usr/share/asterism/msgs`・`flash/usr/share/asterism/transfer`、build.rake の `STORAGE_GENERATED_DIRS`) から
  一覧 `build/fmrb_storage_files.txt` を作る。トップの CMakeLists.txt の staging は `flash/` を丸ごと写す代わりに
  `cmake/storage_copy_list.cmake` で一覧のファイルだけを写す。その後の手順 (生成した /etc、flash_local/ の重ね、除外・許可の一覧、
  `config/boards/<機種>/storage/`) は変えていない。ビルドのコンテナに git は要らない。
- **生成物を入れた理由**: git の物だけにすると、clean な checkout (リリースの CI) の像からエディタのヘルプ・ROS 2 の型・Transfer が
  消え、リリースの像の中身が変わる。これらは git の物 (sig/・固定した asterism の checkout) から rake setup が作る、配ってよい物で、
  今までのリリースの像にも入っていた。
- **git が使えない木** (ソースのアーカイブなど): 一覧を作らず警告を出し、CMake の側も一覧が無ければ警告を出して今までどおり
  丸ごと写す。リリースの CI は `git clone` した木から作るので一覧の道を通る。
- **注意**: 新しく flash/ に足したファイルは、`git add` するまで手元で焼く像にも入らない (untracked のままでは入らない)。
- **確認** (`find storage_root` のファイルとディレクトリの一覧で比べた):
  1. 直す前のコードで、git の外の物の無い木 (この worktree、rake setup の生成物だけがある) から NARYAv3・TAB5 を作った一覧
     (NARYAv3 346 行、TAB5 398 行)。
  2. 直した後のコードで、worktree に git の外の物 (`flash/home/` の 2 ファイル、`flash/app/usr/` の 1 アプリ、`flash/cache`・
     `flash/data`、ignore されていない新しいファイル `flash/app/tool/` の 1 つ) を置いて作った一覧。
  3. 1 と 2 は NARYAv3・TAB5 とも同じ (diff 無し)。一覧は 715 ファイル (git の 621 + 生成物 94)。試しのファイルは消した。
- Mini の 3 台は許可の一覧 (MS1) で、像の中身は変わらない。

## 4. 確認

- Mini の 3 台と NARYAv3 が作れた (regress:size、各端末で clean_all から)。TAB5 も作れた (3 章)。
- `rake regress`: host 48 組すべて通過、描画の記録 446 回すべて通過。1 回目は core_ext が落ちたが、worktree の mruby の
  入れ子の submodule (prism) が初期化されていなかったため。入れて流し直して通過 (57 checks)。
- test/build_options: 70 checks 通過 (デスクトップの無いときの engine の扱いを足した)。
- StopWatch の実機: USB ホスト PC に見えなかった (`fmrb_remote_usb.rb status` に出ない)。焼いていない。繋いだあとに keep_home で
  一度焼き、Guru・abort が無いこととタイマーが始まることを見る (MS2 の分も合わせて)。

## 5. 残り・気づいたこと

- デスクトップの VM のプール (`g_mempool_system_app`、S3 は 800 KB) は PSRAM の静的な領域 (components/fmrb_mem/fmrb_mempool.c) で、
  デスクトップの無い Mini でも残り、使われない。`FMRB_NO_DESKTOP` のときに小さくすれば PSRAM を約 800 KB 空けられる見込み
  (今回の範囲の外なので触っていない。やるかはユーザが決める)。
- regress:size の基準 (size_baseline.json) は MS1 より前のまま。Mini の値を基準にするかはユーザが決める (`rake regress:size:update`)。
