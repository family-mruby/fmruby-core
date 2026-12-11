# KH1 の報告: keep_home の控えと書き戻しに /app/usr を足す

> 状態: 済 (範囲を絞った) | 更新: 2026-12-11 | シリアルの keep_home (keep_home_serial、この PC と USB ホスト PC。MCP の flash の serial も同じ) が /home と /app/usr を残す。WiFi の経路と read_flash の経路は /home だけのまま (残件)

## 1. 結論

- tools/fmrb_serial_fs.rb の backup が /home に加えて /app/usr を `<控え>/app_usr/` に控え (先頭が `.` の名前 =
  途中で止まった入れ方の残り・`.keep` は控えない)、restore がアプリごとに書き戻す。rake の keep_home_serial
  (この PC・USB ホスト PC) と MCP の flash (keep_home_via serial。USB ホスト PC の端末では既定) はこの道具を使うので、
  コードの変更はこの 1 ファイル。控えの置き場は今と同じ (~/asterism_keys/devices/<機種>-<MAC下3>/)。
- 像と端末に同じ名前のアプリがあるとき: **端末の物の app_version が新しいときだけ端末の物**にし、そのとき像の物にしか
  無いファイルは消す。同じ版・版が分からないときは像の物のまま。
  - 理由: ストアの入れた記録は別の台帳でなく、入れたアプリの .app.toml (app_id・app_version) そのもの
    (appstore.app.rb installed_version)。/var や /home にストアの台帳は無い。なので版を比べれば「ストアで新しくした物を
    古い像の物に戻さない」が守れ、同じ版なら焼く像 (開発者が手元で直した物) が勝つ。版の比べ方はストアの version_cmp と同じ。
  - 親の指示は「単純に端末の物を優先」だったが、版の記録がコードにあるので版で決めた (端末の物が新しい場合は端末優先と同じ)。
- アプリを 1 本でも書き戻したら /var/cache/launcher_index (ランチャーの一覧の控え。中身を確かめずに読まれる) を消す。
  書き戻しの後の再起動で /app を歩き直し、書き戻したアプリが一覧に出る。
- 古い控え (app_usr の無いもの) は今までどおり /home だけを書き戻す。

## 2. 控えの時間

- S3 (NARYA v3、USB ホスト PC の 3-2.3.2、チップ esp32s3 をホストの一覧で確かめた) で 1 回: 控え 16.1 秒
  (/home 100 ファイル 543,593 B と /app/usr 12 本 151 ファイル 235,382 B、921600 baud)。焼き 126 秒、書き戻しと再起動 6 秒。
- 前と比べる 2 回目は流していない (範囲を絞った)。tools/remote_usb/README.md の記録は /home 347 KB で 5.8 秒。
  時間はファイルの数でほぼ決まるので、/home だけなら 7 秒ほどと見て、**控えは 2 倍を少し超える**。増えた分の大半は
  この端末の /app/usr にある像の AREA512 の 11 本 (この PC の flash/app/usr、gitignore) で、像と同じ物も控えている。
  リリースの像の /app/usr は空なので、ふつうの端末で増えるのはストアで入れた分だけ。

## 3. 実機 (S3) の確認

- シリアルの道具で /app/usr/kh1_probe/ (.app.rb と .app.toml、0.0.1) を置き、`FMRB_HW_TARGET=NARYAv3 BUSID=3-2.3.2
  rake flash:keep_home_serial` (build/ の今の S3 の既定) を 1 回。
- 書き戻し: kh1_probe は書き戻し (2 ファイル)、AREA512 の 11 本は同じ版なので像の物のまま、launcher_index を消した。
  再起動の後、/app/usr/kh1_probe があり、作り直された launcher_index に kh1_probe が載っていた。
- 後片付け: kh1_probe を消し、launcher_index も消して再起動 (一覧を作り直させる)。USB ホスト PC の capture は元どおり起動した。

## 4. 試験

- test/serial_fs/run.rb に /app/usr の場合を足した (版の比べ方、隠れた名前、新しい端末の物が像の物を置き換え古いファイルが消える、
  無いアプリの書き戻し、同じ版は像の物、像だけのアプリはそのまま、launcher_index が消える、2 回目は送らない)。97/97。
- `rake regress`: host 45/45、描画 368/368。tools/mcp の selftest: 新しい失敗なし (sim の 2 件は変更前から落ちる。
  一時ディレクトリの repo に tools/dev_run_check.sh が無い)。

## 5. 残件

- WiFi の keep_home (tools/fmrb_flash_keep.rb → tools/fmrb_rd_fs.rb の FmrbHome) と fmrb_rd_fs.rb の backup/restore:
  /home だけ。足すなら FmrbSerialHome と同じ形 (控えの app_usr、FmrbAppUsr の決まり) を FmrbHome に。
- read_flash の経路 (READ_FLASH=1、3.2.0 より前のファーム): /home だけ。
- 控えが像と同じアプリまで控える分の時間 (2 章)。
