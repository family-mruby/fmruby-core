# KH2 の報告: WiFi と read_flash の keep_home にも /app/usr を足す

> 状態: 済 | 更新: 2026-12-11 | keep_home の 3 つの経路 (シリアル・WiFi・read_flash) と fmrb_rd_fs.rb の backup/restore がどれも /home と /app/usr を残す

## 1. 結論

- 決まりは KH1 と同じ: 控えは `<控え>/app_usr/`、一番上の `.` で始まる名前は取らない、像にも同じ名前があれば端末の物の
  app_version が新しいときだけ端末の物 (そのとき像の物にしか無いファイルは消す)、1 本でも書き戻したら
  /var/cache/launcher_index を消す。
- 共通の所は fmruby-core/tools/fmrb_serial_fs.rb の FmrbAppUsr に寄せた。
  - `FmrbAppUsr::Keep` (mixin): backup_apps・restore_apps と、端末のアプリの一覧・版の比べ・launcher_index の削除。
    KH1 で FmrbSerialHome にあった物を移しただけで、FmrbSerialHome と WiFi の FmrbHome (ルートの tools/fmrb_rd_fs.rb) が include する。
    転送の違い (MD5 の有無、置いた後の確認、エラーの型) は各クラスの copy_off・put_entries・device_error に残した。
  - `FmrbAppUsr.merge_tree`: read_flash 用。端末が無いので、控えの app_usr を新しい storage の木 (merged_root) の app/usr へ
    同じ決まりで入れ、入れたら木の launcher_index を消す。
- 経路ごと:
  1. WiFi の keep_home (fmrb_flash_keep.rb prepare/finish): FmrbHome が /home と /app/usr を控え、書き戻す。
  2. `fmrb_rd_fs.rb <IP> backup` / `restore <dir>`: 同じ FmrbHome。restore はアプリを書き戻したとき再起動を促す一行を出す
     (restore は端末を再起動しない、今までどおり)。
  3. read_flash (READ_FLASH=1): 抜き出した像の /app/usr を控えの app_usr/ に入れ、merged_root へ merge_tree で入れる。
     BACKUP= で控えを渡したときは、その控えに app_usr があればそれを使う。
- fmrb_rd_fs.rb は隣の fmruby-core/tools/fmrb_serial_fs.rb を require_relative する (写さない)。

## 2. 実機 (P4-Nano) の確認

- tab5_fs で /app/usr/kh2_probe/ (.app.rb と .app.toml、0.0.1) を置き、`fmrb_rd_fs.rb <IP> backup`:
  /home 116 ファイルと /app/usr 12 本 151 ファイル (235,380 B) を 45 秒、各 MD5 で確認。
- kh2_probe を消して `restore`: /home は 116 とも同じで送らず、kh2_probe を書き戻し (2 ファイル)、
  像の AREA512 の 11 本は同じ版なので端末の物のまま、launcher_index を消した。ls で kh2_probe が戻っていた。
- 後片付け: kh2_probe を消した。焼き直し・再起動はしていない (launcher_index は次の起動で作り直される)。
  控えは ~/asterism_keys/devices/ の下に残した (中身は端末の /home そのもの)。

## 3. 試験

- test/serial_fs/run.rb に merge_tree の場合を足した (新しい物と無い物が入る、同じ版は像の物、隠れた名前は入らない、
  launcher_index が消える、app_usr の無い控え)。104/104。
- tools/fmrb_rd_fs_sync_test.rb に FmrbHome の /app/usr の場合を 1 つ (控え・隠れた名前・新しい物の置き換えと古いファイルの削除・
  同じ版は像の物・launcher_index)。16 runs 0 failures。
- `rake regress`: host 45/45、描画 368/368。
- read_flash は実機で流していない (merge_tree のホストの試験だけ。rake の抜き出しの所は流していない)。

## 4. 残件

- 控えが像と同じアプリまで控える分の時間 (KH1 の 2 章と同じ。P4-Nano の WiFi では控え 45 秒)。
