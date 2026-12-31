# 指示 P1: 自動認識・並べ替え・読み直し・Pad Check の登録

> 状態: 完了 | 更新: 2026-12-31 | plan.md の 1〜4 を実装する

先に読むもの: [plan.md](plan.md)、[README.md](README.md)、`main/drivers/usb/usb_task.c`、
`main/drivers/usb/hid_device_config.c`、`main/drivers/usb/hid_report_parser.c`、CLAUDE.md。

## 作るもの

1. **`main/drivers/usb/hid_gamepad.c` / `.h`** (新しいファイル)。OS に頼らない C にして、ホストの
   試験から直接コンパイルできる形にする。
   - レポート記述子からパッドの配置を作る。
   - 1 レポートからボタンと軸を取り出す。今 `process_gamepad_report` にある登録済みの配置の
     読み取りをここへ移す。登録済みのパッドの値は変えない。
   - 並べ替えの表を当てる。軸をボタンにするときの境目は 64。
   - 配置の型に Report ID と、軸の幅・符号をそろえる情報を足す。
2. **`hid_device_config`**: `[[gamepad_map]]` を読む。件数の上限は他の表と同じ。
   読み直しに備え、USB の側が検索している途中で表が変わらないようにする。
3. **`usb_task.c`**: `mouse_desc_task` でマウスでなければパッドを試し、合えばそのスロットを
   パッドにする (番号の割り当ては接続のときの処理と共通にする)。並べ替えを当てるのは
   読み取りの後の 1 か所。読み直しは、つながっているパッドの表を差し替え、押されたままの
   ボタンを離した扱いにしてから切り替える。
   HID のタスクの中でコントロール転送やファイルの読み込みをしない。
4. **`FmrbApp.hid_config_reload`** (true / false)。`hid_raw_subscribe` と同じ経路に足す:
   mruby (`app.c`)、Spinel (`fmrb_spx_app`、`fmrb_app_ffi.rb`、基底)、`sig/fmrb_app.rbs`、
   USB の無い構成 (`usb_none.c`)、`tools/regress/stand_ins.rb`。
5. **`flash/etc/hid_devices.toml`** の先頭のコメントに `[[gamepad_map]]` の書き方を足す。
6. **Pad Check** (ストアのリポジトリの作業用 worktree の `apps/pad_check/`): plan.md の 4。
   ファイルのほかの内容とコメントは残す。書き方は
   `main/ruby/default_app/inspector/mouse_detect.rb` の `MouseEntry` が手本。
   登録しなかった番号 (飛ばした段) は、余った番号を埋めて、二重に使わない表にする。
7. **試験** `test/hid_gamepad/` と `rake hid_gamepad:test` (`rake test` に入れる)。

## 触らないもの

- submodule、sdkconfig、`usb_task.c` の機器を閉じる・外す処理、マウスとキーボードの動き。
- `flash/etc/hid_devices.toml` の既にある登録。

## 確認

- `rake hid_gamepad:test` と `rake regress`。落ちたものだけ見る。
- Retro のビルド (今の `build/` のまま) と、`rake clean_all` の後の NARYAv4 のビルドを 1 回ずつ。
  最後に `build/` を片付ける必要はない。
- Pad Check は plan.md の受け入れ条件をホストの Ruby で確認し、画面はネイティブ版で 426x240 と
  320x240 を 1 回ずつ見る。置いた物は消す。
- 実機は使わない。

## 止まる条件

- 登録済みのパッドの動きを変えないと実装できない。
- 内蔵 RAM の静的な使用が増える (新しい表は PSRAM に置く)。
- 既存の API の意味や、ほかのアプリの動きが変わる。
- 上の「触らないもの」に手を入れる必要が出た。

## 報告

`report/p1.md` に、変えたこと、ファームの大きさと内蔵 RAM の前後、見立てと違った点、
撤回した案、残りを書く。`plan.md` は変えない。コミットと push はしない。
実在の値 (IP・端末の名前・接続先の番号・手元のパス) は書かない。
