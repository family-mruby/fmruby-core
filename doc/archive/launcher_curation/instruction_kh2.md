# KH2 の指示: WiFi と read_flash の keep_home にも /app/usr を足す (目安 45 分)

> 対象: サブ (Opus) | 作業場所: fmruby-core の本体 checkout (y8/patchify) とルートの tools (launcher/curation) | 2026-12-11

KH1 (report/kh1.md) の残り。シリアルの keep_home と同じ扱い (控えは `<控え>/app_usr/`、一番上の `.` で始まる名前は取らない、
書き戻しは端末の物の app_version が新しいときだけ端末の物、1 本でも書き戻したら /var/cache/launcher_index を消す) を、
次の 3 つに入れる。共通にできる所は tools/fmrb_serial_fs.rb の FmrbAppUsr を使い回す (写さない)。

1. WiFi の keep_home (tools/fmrb_flash_keep.rb → tools/fmrb_rd_fs.rb の FmrbHome)。
2. `ruby tools/fmrb_rd_fs.rb <IP> backup` / `restore <dir>`。
3. read_flash の経路 (READ_FLASH=1、3.2.0 より前のファーム): 抜き出した像の /app/usr も控えに入れる。

## 確かめ (これだけ)

- ホストの試験 (test/serial_fs、あれば rd_fs の試験に /app/usr の場合を 1 つ) と `rake regress`。
- P4-Nano (board naryav4、busid 3-2.3.4) で 1 回だけ: /app/usr に小さな試験のアプリを tab5_fs で置き、`fmrb_rd_fs.rb <IP> backup`
  → 消す → `restore` で戻ることを見る。焼き直しはしない (WiFi の keep_home の焼く部分は KH1 で確かめたシリアルと同じ)。
  最後に置いた物を消す。端末のほかの物を消さない。音を出さない。
- read_flash は実機で流さない (ホストの試験か、手元の像で抜き出しの所だけ)。

## 範囲

- sim と build-linux/ は別のサブが使うので触らない。build/ も触らない (焼かない)。Tab5・S3・CoreP4X は触らない。
- 文書: KH1 で「WiFi は /home だけ」と書いた所 (ルート CLAUDE.md、tools/mcp/README.md と flash の description、
  tools/remote_usb/README.md、doc/reference/flash_layout.md) を直す。
- コミットは英文、件名 `<種類>(<場所>): <要約>`、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。push しない。
  report は report/kh2.md (常体、短く)。
