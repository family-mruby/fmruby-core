# config/ を機種ごとのフォルダに整理する

> 状態: 計画済 | 更新: 2026-12-10 | 平らな 42 個を config/boards/<機種>/・common/・hosts/ に分ける。中身は変えない

## 目的

config/ に、機種ごとのファイル (sdkconfig.defaults・区画表・system_conf・storage の除外リスト) が種類ごとに平らに
並び、42 個になった。機種を足すたびに 4〜5 個増える。**機種ごとのフォルダ**にまとめ、機種を足すときは 1 フォルダで
済むようにする (2026-12-10 ユーザ)。

## 形

```
config/
  build.env                     (今のまま。ビルドの既定)
  wifi.toml, wifi.toml.example  (今のまま。手元の秘密は git に入らない)
  common/    associations.toml, services.toml, cacrt_exclude.txt, cacrt_fmrb.pem,
             storage_exclude.txt (今の storage_exclude_common), image_exclude.txt (今の image_exclude_common),
             partitions_p4.csv (今の partitions_p4_common)
  boards/<機種>/   sdkconfig.defaults, system_conf.toml, storage_exclude.txt, image_exclude.txt (あれば),
                   partitions.csv (その機種だけの区画表があれば)
             機種: naryav3, tab5, naryav4, corep4x, atoms3r, sticks3, atom_display
  hosts/<名前>/    sim (linux)・linux_p4・native・native_release・wasm の system_conf.toml、services_*.toml、
                   sdkconfig.defaults.linux
  machines/  (今のまま。ネイティブ版の機械の定義)
```

細部 (名前・どれを hosts に入れるか) は実装で決めてよい。決めたことは report に書く。

## 方針

- **中身は 1 バイトも変えない** (`git mv` だけ)。sdkconfig.defaults も中身は変えない (CLAUDE.md の編集禁止は中身のこと。
  置き場の移動はユーザの指示)。
- 参照を全部直す: CMakeLists (SDKCONFIG_DEFAULTS・区画表・storage の像)、Rakefile・rakelib、tools/regress (targets.rb の
  conf・exclude)、リポジトリ直下の tools (MCP・fmrb_rd_fs の excluded_paths・sim のスクリプト)、docker compose、
  リリースの CI (.github/workflows・scripts)、installer の stage の道具、doc の現行の資料 (過去の report は直さない)、
  CLAUDE.md (2 つ) の path。
- 古い path を読む道具が残っていないことを grep で確かめる。

## 受け入れ条件

- `rake build:linux` (Retro・Modern)、`FMRB_HW_TARGET=<機種> rake build:esp32` を全機種 (NARYAv3・TAB5・NARYAv4・COREP4X・
  ATOMS3R) で通し、**storage.bin とファームが移す前と同じ** (同じコミットの前後で build/ の生成物を比べる)。
- `rake regress`・`rake regress:screens`・ネイティブ版とブラウザ版の起動 (native_up・web_up か regress の場面)。
- `rake wasm:site` 相当の bundle の中身が移す前と同じ。

## 未確定事項

- sdkconfig を作り直す必要が出たら (path が変わって CMake が作り直すなど) 止めて親に返す。
