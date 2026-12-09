# 実機の回帰の道具を USB ホスト PC の板でも動かす

> 状態: 進行中 (R1 済、焼く形の確認が残り: report/r1.md) | 更新: 2026-12-09 | regress:boot と regress:checkpoint の板の場面が、この PC に挿した板 (と usbip で借りた板) しか読めない。USB ホスト PC の上で動く local モードの板でも、道具どおりに流せるようにする

## 目的

開発の板は、LAN の USB ホスト PC (tools/remote_usb/README.md) に挿してあり、焼く・シリアルを記録するのは
その PC の上で動かす local モードが基本になっている (usbip 越しは遅く、長い転送が化けるため)。ところが
`rake regress:boot` (doc/regression/usage.md 8 章) は、シリアルのポートがこの PC にある前提で板を探し
(`tools/regress/boot.rb` の `ports_for`・`resolve_port`)、local モードの板を見つけられない。checkpoint の板の場面
(`tools/regress/checkpoint_board.rb`、12 章) も、板のログを `BOARD_LOG=` に手で写す必要があり、写し方によっては
場面が落ちる (doc/picoruby_sync/report/y5c.md)。2026-12-09 のユーザの指示で、この両方を local モードの板でも
道具どおりに流せるようにする。

## 方針

- 板の在りかは `.env` の `USB_HOST` と、`fmrb_remote_usb.rb` の local モードの扱い (busid・ポート・capture) に揃える。
  道具に新しい場所の設定を足さない。
- 焼く・リセット・ログの採取は USB ホスト PC の上で動かし (`fmrb_remote_usb.rb` の run・capture・log の口を使う)、
  解析と比べは今どおりこの PC で行う (`BootLog`)。
- この PC に挿した板・usbip で借りた板の今の動きは変えない。

## 受け入れ条件

- `rake regress:boot BOARD=naryav3` と `BOARD=naryav4` が、板を local モードのまま流せる (FLASH=0 と、焼く形の両方)。
  `regress:boot:calibrate` も。
- `rake regress:checkpoint BOARD=naryav4` の板の場面が、`BOARD_LOG=` を手で用意せずに流せる。
- usage.md の 8 章・12 章と tools/remote_usb/README.md に書いてある。
- `rake regress` が通る。

## 範囲外

- WSL 側の usbip-client が無い件 (setup_wsl.sh、sudo が要る)。
- Tab5 (USB-Serial-JTAG で、ポートを開くとリセットされる) は、手が回れば。

## 段

| 段 | 内容 | 状態 |
|---|---|---|
| R1 | 板の在りか (board_link.rb)、regress:boot の stream、checkpoint の follow、文書 | 済 (report/r1.md)。焼く形はリリースの後に流す |
