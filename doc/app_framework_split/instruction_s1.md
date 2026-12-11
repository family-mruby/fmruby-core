# S1 の指示: fmrb_app.c を受け持ちごとに分ける (目安 60 分)

> 対象: サブ (Opus) | 作業場所: fmruby-core の本体 checkout (y8/patchify) | 2026-12-12

plan.md (この dir) の方針どおり、動きを変えずに main/app/fmrb_app.c を分ける。ユーザ決定 (2026-12-12): リリース (3.5.2) の前にやる。
分ける単位は plan の案 (fmrb_app_pool.c・fmrb_app_task.c・fmrb_app_error.c・fmrb_app_window.c・fmrb_app_pack.c・残りが fmrb_app.c、
共有の static は main/app の中だけの fmrb_app_internal.h)。関数の中身は移すだけ (名前の整理はしない)。各ファイルの冒頭に受け持ちを 1〜2 行 (英語)。

## 確かめ (これだけ。時間も資源: ルートの CLAUDE.md「時間も資源」)

- `rake regress`。
- ビルドが通る: sim (`rake build:linux`)、ブラウザ版 (`rake wasm:build`、emsdk は `source ~/emsdk/emsdk_env.sh`)、ネイティブ版、
  ESP32 は `rake regress:size` (S3 と TAB5 を作る) で兼ねる。regress:size は**基準と同じ** (内蔵 RAM・像の大きさが増えない) こと。
  増えたら、インライン化の変わった関数を見て戻す (static inline を内部ヘッダへ、など)。
- regress:screens・regress:run は流さない (リリースの前に親がまとめて流す)。

## 範囲

- 公開ヘッダ (components/fmrb_common/include/fmrb_app.h ほか) は変えない。linux・wasm・hosted・native の CMake / rake のソースの一覧を直す。
- 実機は触らない。push しない。コミットは英文、件名 `<種類>(<場所>): <要約>` (refactor(app): ...)、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。
  report は report/s1.md (常体、短く。分けた後の行数の表、size の前後)。終わったら build/ は S3 の既定に戻し、sim を止める。
