# R2 の指示: Reload の残りを速くする (B: stat せずに open、A: littlefs のメモリマップ、D: .rb の先頭を読まない)

> 対象: サブ (Opus) | 作業場所: worktree /home/kishima/fmrb/wt/stack-s1、ブランチ desktop/rescan-r1 (R1 の続き) | 2026-12-11

R1 (report/r1.md) の案のうち、ユーザの決定 (2026-12-11):
- **B** (動きが変わらないので親の判断で進める): app_meta が .app.toml を stat せずに open する (tmp/r1/trial_open_sidecar.patch が出発点)。
- **A**: `CONFIG_LITTLEFS_MMAP_PARTITION=y`。**sdkconfig の変更はユーザが選んだ** (CLAUDE.md の「sdkconfig は提案のみ」に対するユーザの指示)。
  変えるのは sdkconfig.defaults 系 (機種ごとの defaults の置き場を読んで、P4 と S3 の両方に効く所) だけ。生成される sdkconfig を手で直さない。
  機種ごとの flash の番地の空き (memory map できる区画の大きさ、S3 の 16 MB・P4 の各機種) を調べ、入らない機種があれば止まる。
  書いた直後に読み戻す所 (索引・設定の保存・/home の書き込み) の中身の一致を、実機で確かめる。内蔵 RAM が増えないこと
  (`rake regress:size`、全機種の数を出す。基準の更新は親)。
- **D**: .app.toml があるアプリでは .rb の先頭のコメントを読まない。両方に属性を書いた標準のアプリ・ストアのアプリが今あるか grep し、
  ある場合は .app.toml 側に寄せる (属性が失われないことを確かめる)。

## 確かめ

- P4-Nano (busid 3-2.3.4) で Reload を R1 と同じ測り方 (計測なし、5 回の中央値。送りを開かない) で: 直す前 2.79 s → B → B+A → B+A+D。
  アプリの起動の時間 (2〜3 本) と起動の時間も A の前後で。
- `rake regress` (worktree で。core_ext の prism の写しの .git は R1・S1 と同じ扱い)。
- S3 は焼かない (使ってよいと言われていない)。S3 では `rake build:esp32` が通ることと regress:size の数まで。
- 焼き方は本体の checkout の `tools/fmrb_remote_usb.rb flash 3-2.3.4 --build <worktree>/build --app-only` (R1 と同じ。本体ではビルド・編集をしない)。
  A は sdkconfig が変わるので worktree で `rake clean_all` を挟む。
- 最後に B+A+D のファームで端末を残す (計測なし)。build/ は消す。

## 止まる条件・範囲

- メモリマップが入らない機種がある。書いた後の読み戻しが食い違う。内蔵 RAM が増える。端末が上がらない。
- 触ってよい: components/fmrb_toml (app_meta)、sdkconfig.defaults 系 (A の 1 行だけ)、main/ruby/kernel/system_desktop*、
  flash/app の .app.toml・.rb (D の寄せ)、doc/launcher_curation (report/r2.md)。
- 本体の checkout では別のサブ (S1b) が sim を使っている。sim・docker compose・本体でのビルドと編集はしない。
- コミット: 英文、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。push しない。用語: callback は「コールバック」。
