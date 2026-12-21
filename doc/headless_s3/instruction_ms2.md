# Mini MS2 指示書: Mini のファームからほかの言語と大きいフォントを外す

> 状態: 完了 | 更新: 2026-12-22 | Mini (AtomS3R・StickS3・StopWatch) のファームから MicroPython・Lua・WASM (WAMR)・BASIC と、Mini が描かない大きいフォントを外す。WiFi は残す (Mini でも時々使う)。MS1 (report/ms1.md) と同じ worktree・ブランチで、別のコミット

言葉: 文書は常体、「確認」。端末と呼ぶ。コード・設定のコメントは ASCII の英語。

## 1. ユーザの決定 (2026-12-21)

- Mini のファームは、ほかの言語と大きいフォントを外す。WiFi は残す。

StopWatch の size-components (flash = code + rodata) の見立て: main 1.76 MB (うち rodata 1.1 MB、中身は未確認)、mruby 1.46 MB、
MicroPython 0.19、Lua 0.14、WAMR 0.09、BASIC 0.05 MB、M5GFX 0.07。libesp_app_format の rodata 226 KB は振り分けの誤りの見込み (確認する)。

## 2. 作るもの

1. **言語を外す**: MicroPython・Lua・WASM (WAMR)・BASIC を Mini のビルドだけから外す。既存のビルドの選択の仕組み
   (Rakefile の MINI_BUILD_DEFAULTS、rakelib/build_options.rb、ENGINE_ENV_OPTS、main/CMakeLists.txt、各コンポーネント) に
   並べる。Mini で .py・.lua・.bas・.wasm を起動しても落ちずに断る (wasm の「この構成に無い」と同じ形)。Retro・Modern からは外さない。
2. **大きいフォントを外す**: main の rodata 1.1 MB の中身を map で調べ、Mini が描かないフォントを外す。外す前に、タイマー・
   welcome・歩数のアプリが何のフォントを使うかを確認する。setup の画面・BLE のコンソールの経路が要る物は外さない。
3. 回帰の道具 (tools/regress/targets.rb の MINI_BUILD・FIRMWARE_ENV) を新しい選択に合わせる。

## 3. 確認

- 端末ごとの flash を前と後で (`rake regress:size` = idf.py size / size-components)。内蔵 RAM は増えない。
- Mini の 3 台が作れる。ほかの端末は変わらない (NARYAv3 を 1 回作り、像の大きさが同じこと)。
- `rake regress` が通る。
- 最後に StopWatch を 1 回焼き (/home を残す)、起動のログに Guru・abort が無く、タイマーが起きること。

## 4. 止まる条件 (決めずに返す)

- 外すのに、Retro・Modern に見える変更が要る。
- 許可の一覧に載る Mini のアプリが、外す言語のどれかを要る。
- 見立てと食い違う事実が出た。

## 5. 決まり

MS1 と同じ (worktree のブランチにだけコミット、push・マージしない、IP・ホスト名・busid・手元のパスを書かない、終わりに
`rake clean_all`、裏で動くものを残さない)。実機は StopWatch だけ、BUSID を明示する。記録は report/ms2.md。
