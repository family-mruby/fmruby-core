# S9a の報告: 小さな残り A (道具と文書)

> 状態: 済 (1 件残す) | 更新: 2026-12-12 | 4 項目。sim・build・実機は使っていない (ホストの試験だけ)

## 1. L6 の名指しの残り

- ルートの tools/fmrb_rd_fs.rb: EXTRAS を空にした (`EXTRAS = {}`、仕組みは残す)。`extra` は flash/ の下のパスを取る。
  例と注釈は試験の音 (usr/share/sounds/sine440_16k.wav) に。EXTRAS が空のときは誤りの文に名前の一覧を出さない。
- MCP の tab5_fs の description・names の説明・tab5.rb の誤りの文、tools/mcp/README.md: walk_scroller を外し「flash/ の下のパス」に。
- lib/ の注釈: fmrb-toml.rb の例を `/etc/hid_devices.toml` に、fmrb-app.rb の walk_scroller の名指しを外した (`rake clean` は親がまとめて)。
- test/regress/boot_log_test.rb: 空白を含むタスク名の例を「NSF Player」に (桁は揃えた)。
- **残した**: test/regress/fixtures/launcher_index の「Walk Scroller」の 1 行。ランチャーの描画の基準 (regress の画面) がこの
  一覧を描くので、行を変えると基準が動く。sim で `rake regress` の :update が要るため、sim を使う側でまとめてやる。
  sim_baseline.json の StackChan Remote の行も L6 のとおり次の `rake regress:run` で。

## 2. keep_home の控えを軽く

- 決まり: 焼く像に同じ名前・同じ app_id・同じ app_version (version_cmp で 0) のアプリがある端末のアプリは控えない。
  どちらかの版が無いとき・app_id が違うときは控える。書き戻しは今のまま (控えに無いので像の物が残る)。
- FmrbAppUsr (fmruby-core/tools/fmrb_serial_fs.rb) に `record_of`・`image_records` (storage の木、または一覧の JSON)・
  `write_image_records`・`same_as_image?` を足し、`Keep#backup_apps(dir, manifest, image:)` が使う。端末からは .app.toml を 1 つ読むだけ。
  控えなかった名前は manifest の `app_same_as_image` と出力の 1 行に出る。
- 経路ごと:
  - シリアル (この PC): rake flash:keep_home_serial が `backup --image build/storage_root` を渡す。
  - シリアル (USB ホスト PC): ホストに build が無いので、rake が像のアプリの一覧を JSON にして push し `--image image_apps.json`。
    終わったらホストとこの PC から消す。MCP の flash の serial は rake を通るので同じ。
  - WiFi: fmrb_flash_keep.rb prepare が `--storage-root` の木を FmrbHome#backup に渡す。`fmrb_rd_fs.rb <IP> backup` は `--image <storage_root>` を任意で。
  - read_flash: flash_keep_extract_apps が build/storage_root と同じ物を控えの app_usr に入れない (読む量は変わらない)。
- 試験: test/serial_fs/run.rb に一覧の読み (木と JSON)・判定の場合分け・`--image` 付きの backup を足した (120/120)。
  tools/fmrb_rd_fs_sync_test.rb に FmrbHome の場合を 1 つ (17 runs 0 failures)。実機では流していない。

## 3. MCP の flash に busid

- `flash(busid:)`: USB ホスト PC の端末を名指し (`3-2.3.2`、`usbhost:3-2.3.2` も可)。SerialManager#flash が remote_flash へ
  そのまま渡し、rake には今までどおり `BUSID=` で渡る。この PC で capture が動いていても名指しの端末を焼く。USB_HOST が無ければ誤り。
- keep_home の auto は busid があればシリアル (USB ホスト PC)。app_sync・keep_home (wifi) の焼く所も busid を通す。
- description・input_schema・README・selftest (schema・形の誤りを断る・形の読み) を足した。selftest は新しい失敗なし
  (sim の 2 件は前から落ちる: 一時の repo に tools/dev_run_check.sh が無い)。

## 4. KEY_KP_ENTER (ストアの worktree apps-l1、feature/bundled-apps)

- area512_runner 0.5.2: ランチャーが KP Enter で起動、AREA512 のホストが KP Enter を "\r" として stdin へ (KP Enter は文字を持たない)。
- lottery 1.1.1: KP Enter で引く。
- 2 本とも `app_min_os = "3.5.2"`。`rake registry`・`rake` (validate 35 本) が通った。

## 5. 確認

- fmruby-core `rake test` 通った。test/serial_fs 120/120、boot_log_test 13 runs 0 failures、rd_fs の試験 17 runs 0 failures、
  tools/mcp/selftest.rb は上のとおり。
