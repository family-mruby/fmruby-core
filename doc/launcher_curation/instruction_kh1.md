# KH1 の指示: keep_home の控えと書き戻しに /app/usr を足す

> 対象: サブ (Opus) | 作業場所: fmruby-core の本体 checkout (ブランチ y8/patchify) と、ルート family-mruby の tools/mcp
> (ブランチ launcher/curation) | 2026-12-11

L5g で、区画が変わる焼き方 (keep_home) が /home だけを残し、ストアから入れたアプリ (/app/usr) を消すことが分かった
(P4-Nano の 14 本が消えた)。ユーザの決定 (2026-12-11): **keep_home の控えと書き戻しに /app/usr を含める**。

## やること

1. rakelib/device.rake の keep_home 系 (keep_home (WiFi)・keep_home_serial・USB ホスト PC の経路・3.2.0 より前の
   read_flash の経路) が何を控え、何を書き戻すかを読み、/home と同じ扱いで /app/usr を足す。書き戻しは
   新しい像の /app/usr の上に重ねる (像にある同じ名前の物は端末の物を優先するか、像を優先するかを、ストアの版の
   扱い (installed の記録、registry の版) を読んで決め、report に理由を書く)。ストアの入れた記録 (あれば /var や
   /home の下の台帳) も一緒に残ること。
2. MCP (tools/mcp の flash の keep_home、serial_manager.rb) と、その説明 (description・README) も合わせる。
   tools/fmrb_rd_fs.rb の backup/restore (WiFi) にも /app/usr を足すかを見て、足すなら同じく。
3. 控えの置き場は今と同じ (~/asterism_keys/devices/<機種>-<MAC下3>/ の下)。
4. 文書: CLAUDE.md (ルートの「Tab5 遠隔」の /home の退避の行) と tools/remote_usb/README.md など、keep_home を
   「/home を残す」と書いている所を grep して直す。

## 確かめ

- ホストの試験 (tools/mcp の selftest、rake test) と `rake regress`。
- 実機は S3 (Retro、busid 3-2.3.2) を使ってよい (ユーザ許可済みの端末)。busid とチップを先に確かめる。
  /app/usr に試験のアプリを 1 本置き (tab5_fs は S3 に無いので、シリアルのファイル転送の道具で)、keep_home_serial で
  焼いて残ることを確かめ、最後に置いた物を消す。焼くファームは build/ にある今の S3 の既定 (作り直してよい)。
  P4-Nano・Tab5・CoreP4X は触らない。

## 止まる条件・範囲

- 控えの時間が大きく延びる (例: 2 倍を超える) なら数を添えて返す。秘密 (/home の鍵) の扱いを変えない。
- コミットは英文、件名 `<種類>(<場所>): <要約>`、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。push しない。
  report は report/kh1.md (常体)。用語: callback は「コールバック」。
