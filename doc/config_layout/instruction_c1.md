# C1 の指示: config/ を機種ごとの dir にまとめる (目安 60 分)

> 対象: サブ (Opus) | 作業場所: fmruby-core の本体 checkout (y8/patchify)、ルート (launcher/curation) | 2026-12-12

plan.md (この dir) の方針どおり。`git mv` で移し、参照を全部直す (grep で古い名前が 0 件)。ルートの tools (MCP・fmrb_*.rb) と
graphics-audio (隣の config を読んでいれば) の参照も。sdkconfig.defaults は**中身を変えず**場所だけ移す (CLAUDE.md の編集禁止は中身の話)。
doc/ の文書は今の手引き (doc/reference・usage.md・README) だけ直し、report やアーカイブの記録は直さない。

## 確かめ (これだけ。ルートの CLAUDE.md「時間も資源」)

- `rake regress`。ビルドが通る: `rake build:linux`、`rake wasm:build` (emsdk は `source ~/emsdk/emsdk_env.sh`)、ネイティブ版、
  ESP32 は S3 と P4 の 1 機種ずつ (`rake build:esp32` を FMRB_HW_TARGET=NARYAv3 と NARYAv4。切り替えに `rake clean_all`)。
  ビルド後の sdkconfig と system_conf が前と同じ (diff で 0)。regress:size・screens・run は流さない。

## 範囲

- 実機は触らない。push しない。コミットは英文、件名 `<種類>(<場所>): <要約>` (refactor(config): ...)、
  Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。report は report/c1.md (常体、短く)。
  `rake docs:index`。終わったら build/ は S3 の既定、sim は止める。
