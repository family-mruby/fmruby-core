# 報告: C6 のバージョンが合わないときの表示

> 状態: 完了 | 更新: 2026-12-29 | 無線の部品 (C6) と P4 側の esp-hosted の系統が合わないとき、起動ごとに 1 回画面で知らせ、WiFi と Bluetooth を始めない。P4-Nano で「合う」「C6 のほうが新しい」「応答しない」を確認した。Tab5 と、1.x どうしの組み合わせは実機で未確認

指示書: [instruction_c6_version_notice.md](../instruction_c6_version_notice.md)。

## 1. 出る文面

知らせは、エラーの表示に使っているダイアログ (題は「エラー: 無線」/ "Error: Wireless")。クリックか Enter で閉じる。

| 状態 | 日本語 | 英語 |
|---|---|---|
| C6 が古い | 無線の部品 (C6) のバージョンが古いため、WiFi と Bluetooth を使えません。/ 今のバージョン: 1.4.1 / 必要なバージョン: 2.x | WiFi and Bluetooth cannot be used: the wireless part (C6) is too old. / Its version: 1.4.1 / Needed: 2.x |
| C6 が新しい | 無線の部品 (C6) のバージョンのほうが新しいため、WiFi と Bluetooth を使えません。/ 今のバージョン: 2.12.1 / 必要なバージョン: 1.x / Family mruby を新しいバージョンに更新してください。 | WiFi and Bluetooth cannot be used: the wireless part (C6) is newer than this firmware. / Its version: 2.12.1 / Needed: 1.x / Please update Family mruby to a newer version. |
| 答えず、WiFi も C6 側の形で失敗 | WiFi がつながりません。/ 無線の部品 (C6) のバージョンを確認できません。古い可能性があります。/ 端末を再起動してみてください。 | WiFi does not connect. The version of the wireless part (C6) cannot be read; it may be old. / Please try restarting. |
| 応答しない | 無線の部品 (C6) が応答しません。WiFi と Bluetooth を使えません。/ 端末の電源を入れ直してください。 | The wireless part (C6) does not answer. WiFi and Bluetooth cannot be used. / Please turn the power off and on again. |

- 「ネットワーク」: 接続の札の右に `C6: 2.12.1`・`C6: 古い (1.4.1)`・`C6: 新しい (2.12.1)`・`C6: 応答なし`・`C6: 不明`
  (英語は too old・too new・no answer・unknown)。
- 「情報」: `C6 Ver` の行。読めないときは「不明」/ unknown。C6 の無い機種には行が無い。
- 古い・新しい・応答なしのときに「Wi-Fi の設定」か「BLE設定受付」を選ぶと、同じ知らせをもう一度出す。
  設定で「BLE自動起動」を入にして保存したときは、「保存完了」の後ろに短い状態を付ける。
- CoreP4X の「応答なし」は、起動のときの知らせを出さない。

## 2. 作り

- 判定は `main/drivers/wifi/c6_judge.c` (esp-hosted に触らない規則だけ)、事実を集めるのは `c6_link.c`。どちらも P4 のファームだけに入る。
- バージョンは、SDIO がつながった直後に、つなぐタスクが 1 回だけ問い合わせる。画面のタスクは記憶を読むだけで待たない。
- 合わないときは NimBLE も WiFi も始めない。WiFi の管理タスクを作らないので、再接続のくり返しは起きない。
- 1.4.0 では、つなぐ処理を NimBLE の中から外に出した。問い合わせが NimBLE より先になり、合わない C6 に Bluetooth の命令を送らない。
- 「答えず、WiFi も失敗」は、次のどれかで決める。
  - WiFi の初期化か開始を C6 が断った。
  - 開始から 15 秒たっても開始の知らせが来ない。
  - 走査が終わらず、かつ接続の命令が断られたか、切断を頼んでも何も返らない。
- 走査が 1 回でも終わるか、ルータから返事 (パスワードの誤りを含む) が来れば C6 は動いているとみなし、上の知らせを出さない。
- Ruby の口は `FmrbSystem.c6_state`・`c6_version`・`c6_line`・`c6_notice`。S3 には無い。S3 のデスクトップは、何もしない代わりの部品を使う
  (mruby は `main/CMakeLists.txt`、Spinel は `tools/spinel/gen_app_combined.rb` が差し替える)。

## 3. 確認

| 項目 | 結果 |
|---|---|
| 判定のホストの試験 (`rake c6_link:test`) | 23 件、失敗 0 |
| 画面の記録 (`rake regress:draw`、場面 `c6_notice`) | 7 つの状態を日英で足した |
| ネイティブ版で、4 つの知らせと「ネットワーク」・「情報」を日英で目視 | 文字の欠けなし。状態は試験用に差し替えた |
| P4-Nano、`FMRB_HOSTED2=1` (C6 は 2.12.1) | 知らせなし。WiFi がつながり、「情報」に 2.12.1 |
| P4-Nano、既定の 1.4 系 | 「C6 のほうが新しい」が出た。約 75 秒の間、再接続や時間切れのくり返しなし、Guru・abort 0 件 |
| つなぎ始めてからバージョンが分かるまで | 1.4 系で 2.1 秒、2.x で 2.8 秒。変更前の記録と同じ |
| P4-Nano、1.4 系で C6 を止めたまま起動 | 「応答しません」が出た。落ちない |
| `rake regress` | ホストの試験 60 組すべて通過。描画の記録は、今ある 690 件に変化なし |
| `rake regress:size` (`FIRMWARE_ONLY=1`) | NARYAv3・Tab5・NARYAv4 とも内蔵 RAM は増えず (DIRAM +0)。空きは順に 408 KB・252 KB・327 KB。イメージの増えは基準を採ってからの全部の変更の合計で、今回の分だけは分けていない。基準は更新していない |

- 1.4 系の画面は、試験用のビルドで JPEG をシリアルに出して撮った。「C6 を止めたまま」は、同じビルドで C6 のリセットの線を押さえた。
  どちらの試験用のコードもコミットに入れていない。C6 は書き換えていない。
- 最後に P4-Nano を `FMRB_HOSTED2=1` のファームへ戻し、WiFi がつながることを見てから電源を切った。

## 4. 見立てと違った点

- **1.4.0 は、C6 が見つからないと端末ごと再起動をくり返す作りだった** (読み取りのタスクがそのまま終わる。ソースを読んで分かった)。
  このままでは「応答しません」を出せないので、タスクを止めるだけにした (`--wrap`、`c6_link.c`)。
  失敗のときに SD カードの側まで閉じるのも防いだ。
- 描く命令は 1 つで 127 バイトまで。日本語の長い 1 行は、幅が足りていても末尾が欠けた。文面を行に分けた。

## 5. 確認していないこと

- **1.x の C6 と 1.4 系のファーム (Tab5 の普段の組み合わせ)**。手元で試せる C6 は 2.12.1 だけだった。問い合わせの順を変えたので、
  Tab5 で WiFi と Bluetooth が今までどおり始まることを見てから公開する。
- 本物の「古い C6」と「答えない C6」。特に「答えず、WiFi も失敗」の決め方は、2.12.1 の C6 と 1.4 系の古い記録 1 件と形が合うだけ。
- C6 が応答しないときに SD カードが読めるか。CoreP4X の実機。
- 1.4 系で C6 が応答しないとき、esp-hosted が 10 秒ごとに C6 のリセットを約 1000 秒続ける (今までの作り)。画面には出ない。
