# Mini MS3 指示書: Mini のファームからデスクトップとストアを外し、storage の像を git の木から作る

> 状態: 完了 (report/ms3.md) | 更新: 2026-12-22 | Mini (AtomS3R・StickS3・StopWatch) のファームからデスクトップ (system_desktop_irep、約 257 KB) とアプリのストア (appstore_irep、約 93 KB) を外す。あわせて MS1 で見つけた「storage の像に git の外のファイルが入る」不具合を全端末で直す。MS1・MS2 と同じ worktree・ブランチで、別のコミット

言葉: 文書は常体、「確認」。端末と呼ぶ。コード・設定のコメントは ASCII の英語。

前提として読むもの: report/ms1.md (1 章・6 章)、report/ms2.md (1 章・3 章)、トップの CMakeLists.txt の storage の節、
main/CMakeLists.txt の FMRB_NO_EDITOR の作り、main/app/fmrb_app_spawner.c の組み込みのアプリの表。

## 1. ユーザの決定 (2026-12-22)

1. Mini の 3 台のファームから、デスクトップのバイトコードとストアのバイトコードを外す。Mini では `boot_mode = "desktop"` が使えなくなり、
   端末の上のストアも無くなる (PC からアプリを送る・焼くのはそのまま使える)。misaki_8・checkpoint の表・transfer・shell は残す。
   Retro・Modern は変えない。MS2 と同じ形 (既定で全部入りのビルドの切り替え、Mini の既定で外す、build_options で守り、変えるときは
   `rake clean_all`)。カーネルなどがデスクトップ・ストアを起こそうとする所は、落ちずにログを 1 行出して断る。
   system_conf の `boot_mode = "desktop"` を Mini のビルドで読んだときは、いちばん意外でない振る舞いを選び、report に書く。
2. MS1 の不具合を直す: storage の像は `flash/` を丸ごと写して作っていて、checkout の git の外のファイル (sim の `flash/home`、
   ストアで入れた `flash/app/usr` のアプリ、`flash/cache`、`flash/data` …) が手元で作ったどの端末の像にも入る。「flash/ の git の物 =
   配れる物、/home は空で出荷」の決まりと食い違う。像は `flash/` から git が追う物だけを取る (flash_local/ と
   `config/boards/<機種>/storage/` は今までどおり足す)。ビルドのコンテナに git が無ければ、ホスト側の rake でビルドの前に一覧を作る。
   リリースの CI は clean な checkout から作るので、そこでも動くこと。

## 2. 作るもの

1. ビルドの切り替え `FMRB_DESKTOP` と `FMRB_APPSTORE` (既定 1)。Rakefile の定数・ENGINE_ENV_OPTS・MINI_BUILD_DEFAULTS、
   `rakelib/build_options.rb`、`config/build.env` の説明、`tools/regress/targets.rb` (FIRMWARE_ENV・MINI_BUILD)、
   test/build_options。0 のとき main/CMakeLists.txt がバイトコード (と Spinel のデスクトップ) を作らず、`FMRB_NO_DESKTOP`・
   `FMRB_NO_APPSTORE` で組み込みのアプリの表から外す。表に無い名前は「この構成に無い」とログに出して `FMRB_ERR_NOT_SUPPORTED`。
2. `boot_mode` の扱い: デスクトップの無いビルドで desktop (書いていない・ファイルが無い場合を含む) になったら、警告を出して
   単一アプリの起動 (startup_app) にする。startup_app が空なら、単一アプリの起動の既存の「止まったときの画面」で理由を出す。
3. storage の像: rake build:esp32 がホストで `git ls-files flash` と、rake setup が作る git の外の生成物 (`flash/help`・
   `flash/usr/share/asterism/msgs`・`flash/usr/share/asterism/transfer`) から一覧を作り、build/ に置く。CMake の staging は
   一覧のファイルだけを写す。git が使えない木 (一覧が無い) は今までどおり丸ごと写し、警告を出す。

## 3. 確認

- Mini の 3 台と NARYAv3 が作れる (間に `rake clean_all`)。端末ごとの flash を前後で (`rake regress:size`。前は report/ms2.md の値)。
  内蔵 RAM が増えない。
- NARYAv3 と TAB5 の `build/storage_root` のファイルの一覧が、git の外の物 (worktree に `flash/home`・`flash/app/usr` に置いた
  試しのファイル) があっても、clean な木で今のやり方で作った一覧と同じ。試しのファイルは最後に消す。
- `rake regress` が通る。
- 最後に `ruby tools/fmrb_remote_usb.rb status` で StopWatch が見えるかを 1 回だけ見る。見えれば最後のビルドを /home を残して焼き、
  起動のログに Guru・abort が無くタイマーが起きることを見る。見えなければ報告だけ。ほかの端末には触らない。

## 4. 止まる条件 (決めずに返す)

- デスクトップかストアを外すと、許可の一覧に載る Mini のアプリが使う物が壊れる。
- git の物だけにすると、リリースの像の中身が変わる。

## 5. 決まり

MS1・MS2 と同じ (worktree のブランチにだけコミット、push・マージしない、IP・ホスト名・busid・手元のパスを書かない、終わりに
`rake clean_all`、裏で動くものを残さない)。記録は report/ms3.md。
