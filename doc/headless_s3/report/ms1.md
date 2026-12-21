# MS1 報告: Mini の storage を許可の一覧にし、StopWatch のタイマーを StopWatch だけに置いた

> 状態: 完了 (検収待ち) | 更新: 2026-12-21 | instruction_ms1.md の記録。StickS3・AtomS3R の storage の像が溢れたのは、除外の一覧が git の外のファイル (sim が flash/ に書いた /home・/app/usr、flash_local/、cache) まで像に入れていたため。Mini の 3 台を許可の一覧に変え、空きは StickS3・AtomS3R で約 1,064 KB (448 ブロック中 266 が空き)。タイマーは `config/boards/stopwatch/storage/` に移し、StopWatch の像にだけ入る。区画表は変えていない

## 1. 溢れた理由

- git の木だけ (この worktree) なら、直す前でも StickS3・AtomS3R の像は入っていた: 448 ブロック中 230 を使い、空き 872 KB。
- 溢れたのは本体の checkout でのビルド。像の段 (トップの CMakeLists.txt) は `flash/` を丸ごと写してから除外の一覧で消す作りで、
  git の外のファイルも入る。本体の checkout には sim が書いた `flash/home` (約 0.5 MB)・`flash/app/usr` (ストアから入れた
  アプリ 11 本、約 0.65 MB)・`flash/cache`・`flash/data` と `flash_local/` があり、同じ数え方で 649 ブロック (2,596 KB) になって
  区画 (1,792 KB) を約 800 KB 超えた。タイマー (24 KB) を外しても直らなかったのはこのため。
- 除外の一覧では、木に新しい物が増えるたび (git の外も含めて) Mini に載ってしまう。許可の一覧なら増えても載らない。

## 2. 作ったもの

1. **許可の一覧** (トップの CMakeLists.txt、`cmake/storage_keep_only.cmake`): `config/boards/<機種>/storage_include.txt` が
   ある端末だけ、除外の一覧を当てた後に、その一覧と `config/storage_include_common.txt` (システムの部分) に書いたパスだけを残す。
   ビルドが作る /etc (system_conf.toml・factory・associations.toml・wifi.toml ほか) は一覧に関係なく残す。flash_local/ の
   重ねも絞られる。一覧のパスが木に無いときは警告を出す。一覧の無い Retro・Modern には何も起きない (下の 4 章で確認)。
2. **端末だけのファイルの置き場** `config/boards/<機種>/storage/`: storage の根と同じ並びで置くと、その端末の像に最後に足される。
   flash/ に無いので、sim・ネイティブ版・ブラウザ版・ほかの端末には何もしなくても載らない。StopWatch のタイマー
   (`stopwatch_timer.app.rb`/`.toml`) をここへ移した (`/app/tool/stopwatch_timer.app.rb` の startup_app はそのまま)。
   タイマーはもともと `launcher_visible = false` で、どのランチャーにも出ていなかった。今回で、どの端末・sim・束の
   ファイルからも消えた。
3. Mini の 3 台の `storage_exclude.txt` を消し、`storage_include.txt` を置いた。
4. **回帰の道具** (tools/regress/targets.rb): Target に `include:` を足した。許可の一覧のある端末の `carries?` は、一覧に載る物と、
   どの像も外して WiFi で送る試験のアプリ (`config/storage_exclude_common.txt` の `app/test`) を「載る」とする。そうしないと
   mini の画面で描いている試験のアプリ (step_sensor・step_view・rover_brain・othello_direct・draw_tile_test) の場面が消えるため。
   `config/boards/<機種>/storage/` のファイルはその端末だけが載せる。タイマーの場面はパスを直しただけで、10 場面とも
   mini-466x466 で今までどおり描く。
5. 文書: doc/regression/usage.md (場面の選び方)、doc/reference/flash_layout.md (決定の記録)、system_conf.toml (StopWatch) の
   コメント。

## 3. 端末ごとの中身 (像)

3 台に共通 (`config/storage_include_common.txt`。ファームが開く物をコードで読んで決めた):

| パス | 開くもの |
|---|---|
| /etc の生成物 (system_conf.toml・system_conf.factory.toml・associations.toml、あれば wifi.toml) | カーネル (一覧に書かず常に残る) |
| `etc/asterism/receive.toml` | カーネル (受け取り・遠隔シェルの切り替え)、転送のアプリ |
| `usr/share/asterism/icon.png` | Asterism のノードのアイコン (picoruby-fmrb-asterism) |
| `usr/share/asterism/msgs` (ROS 2 の型 87 ファイル、rake setup が作る) | `Asterism::ROS.require_type` (台車の頭脳などの、WiFi で送るアプリ) |
| `usr/share/asterism/transfer/sha256.rb` | Asterism::Transfer の予備 (digest の無いビルド用。transfer.rb は common で外れる) |
| `usr/share/transfer` (4 ファイル) | 転送のアプリ (入れる前に聞くアプリ)、シェルの送る・受け取り設定 |
| `usr/share/template` (2 ファイル) | シェルの新しいアプリの雛形 |
| `app/usr/.keep`、`var/cache/.keep` | アプリを入れる場所・その索引 (中身は入れない) |

端末ごと:

| 端末 | アプリ | ファイル数 | 使う量 / 区画 | 空き (前 → 後) |
|---|---|---|---|---|
| StickS3 | `app/tool/welcome.app.rb`・`.toml` (startup_app) | 103 | 182 / 448 ブロック | 872 KB → 1,064 KB (本体の checkout では −804 KB → 約 1,070 KB) |
| AtomS3R | 同上 | 103 | 182 / 448 ブロック | 872 KB → 1,064 KB (同上) |
| StopWatch | タイマー (`config/boards/stopwatch/storage/` から) | 101 | 186 / 2,048 ブロック | 7,280 KB → 7,448 KB (本体の checkout では 5,604 KB → 約 7,450 KB) |

前は git の木で数えた (この worktree、直す前の一覧で staging を写して littlefs-python で作った像)。後はビルドが作った
`build/storage.bin` を数えた。「本体の checkout」は本体の flash/ と flash_local/ (git の外を含む) を同じ手順で通した見積もり。

## 4. 外れた物 (戻してと言えるように)

Mini の 3 台から、今回の変更で外れたファイル (git の木で比べた。アプリは無い):

- `boot/` (boot.png・起動の音 2 つ): デスクトップの起動画面だけが読む。Mini は boot_splash = false でデスクトップも無い。
- `etc/hid_devices.toml`: USB ホストのキーボード・マウスの設定。Mini のファームには USB ホストが無い。
- `lib/` (my_lib.rb・unit8encoder.rb・templates 3 つ)、`bin/my_bin.rb`: 見本とエディタの雛形。Mini にエディタは無い。
- `usr/share/doc/` (home・image_viewer・kanji・remote_shell・sprite_editor・uart・wifi の英日 14 ファイル): デスクトップの
  ビューアが読む。
- `usr/share/desktop/desktop.toml`、`usr/share/asterism/icon_browser.png` (ブラウザ版のアイコン)。
- StickS3・AtomS3R からタイマー (StopWatch へ移った)。

前からの除外の一覧で外れていたアプリ (game・demo・debug・tinygo・言語の見本・画面のツール・modern・web) は今も外れている。
本体の checkout でビルドしていた場合は、git の外の物 (sim の `/home`、ストアから sim に入れた `/app/usr` のアプリ、
`flash_local/` の中身、`flash/cache`・`flash/data`) も載らなくなる。

その端末で使う試験のアプリ (StickS3 の step_sensor・台車の rover_brain・othello_direct など、`app/test`) は前から像に無く、
`tests push` で送る形のまま。像に入れたいものがあれば、`storage_include.txt` に 1 行足せばよい。

## 5. 確認

- Mini の 3 台が作れた: `FMRB_HW_TARGET=STICKS3` / `ATOMS3R` / `STOPWATCH` の `rake build:esp32` (間に `rake clean_all`)。
  `storage_keep_only` の警告は無し。
- ほかの端末: NARYAv3 と TAB5 の `build/storage_root` のファイルの一覧を前後で比べ、差は
  `app/tool/stopwatch_timer.app.rb`・`.app.toml` の 2 行だけ。TAB5 の像は 781 → 773 ブロック、NARYAv3 は 703 → 695 ブロック。
- `rake regress`: host 48 組すべて通過 (`rake wire:check` を含む)、描画の記録 418 回すべて通過 (記録の数 418 と同じ。
  場面の増減なし)。許可の一覧を `app/usr/.keep` に直した後にもう一度流して通過。
- 実機は使っていない。

## 6. 気づいたこと・残り

- **Retro・Modern の像にも git の外のファイルが入る** (本体の checkout の sim の `flash/home`・`flash/app/usr`・`flash/cache` など)。
  「/home は空で出荷」と食い違う。今回の範囲 (Retro・Modern は変えない) の外なので触っていない。直すなら、像の段で
  git の外の物を落とす (flash_local/ だけを足す) のが筋。要るかどうかはユーザが決める。
- `rake flash:app_sync` の PRUNE=1 は、Mini では像に無い本体の領域 (`/usr`・`/lib`・`/boot`・`/bin`・`/app/tool` など) の
  ファイルを今までどおり消す。許可の一覧になったので、前の像から残った `boot/`・`lib/`・`usr/share/doc` などが一覧に出る。
  親リポジトリの tools/fmrb_rd_fs.rb のコメントの例 (「AtomS3R は app/demo を外す」) は古いが、動きは変わらないので直していない。
- 区画表は変えていない (`config/boards/atoms3r/partitions.csv` のコメントの直しも戻した)。
