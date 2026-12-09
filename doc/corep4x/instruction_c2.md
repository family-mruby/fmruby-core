# C2 の指示: CoreP4X の WiFi・Bluetooth (C6、esp-hosted 2.x) と、タッチの遅れ

計画: doc/corep4x/plan.md (「C0 の後に決めたこと」)、C0 の経過: report/c0.md (7 章が C6 の先行の確認)。
作業は fmruby-core の `feature/corep4x` (と、要れば family-mruby 直下の `feature/corep4x`)。

## 1. WiFi・Bluetooth

- **CoreP4X のときだけ** esp-hosted を 2.x (C6 の拡張が名乗る 2.12.1 と話せる版) にする。Tab5・NARYAv4 は 1.4.0 のまま、
  ビルドの中身 (dependencies.lock の解決・sdkconfig) が変わらないこと。機種ごとに版を分ける作り (idf_component.yml の条件、
  別の manifest、rules など) は、管理部品 (IDF Component Manager) の決まりの中で一番素直なものを選び、report に理由を書く。
- C6 は焼かない (ユーザ決定)。
- SDIO のピンは C0 で確かめたもの (M5 の見本のとおり)。WiFi の接続先と鍵は、端末の /home の設定 (Tab5 と同じ形) で入れる。
  実在の SSID・鍵を文書やコミットに書かない。
- Bluetooth: 2.x では、ホストが C6 の BT のコントローラを動かす命令を送る必要がある (C0 の見立て)。NimBLE (ホストだけ) で
  広告が始まり、Family mruby の BLE の経路 (debugd など) が使えるところまで。
- WiFi の上の機能: 遠隔操作 (tab5_* の道具が IP を引いて画面を撮り・アプリを起動できるか。道具が Tab5 と決め打ちなら、
  機種を選べるようにする必要があるかを report に書く)、Asterism に参加できるか。

## 2. タッチの遅れ (ユーザの目視 2026-12-09)

- 「スライドすると、カーソルが遅れて滑らかについてくる」。C0 のログでは、読む間隔は 33 ms、入力の経路の遅れは最大 3 ms (spx: hid_lat)。
- CST3530 の読み出しにかかる時間 (I2C の線は画面の電源の IC などと共用)、実際に読めている間隔、1 回の読みで座標がどれだけ動くか
  (チップ自体がならしているか) を測り、原因を突き止めて直す。Tab5 (GT911) の動きを変えないこと。
- 体感の確かめはユーザに頼む (report に「何を見てほしいか」を書く)。

## 確認

- `rake regress` (と変更に応じて `regress:size FIRMWARE_ONLY=1 ONLY=naryav3,tab5`)。Tab5・NARYAv4 のビルドが通り、
  esp-hosted の版が 1.4.0 のまま (ビルドの記録で確かめる)。
- 実機: WiFi に接続して IP を得る、BLE の広告、遠隔操作で画面を撮る。ブートログに crash が無い。

## 実機の扱い

- CoreP4X は USB ホスト PC の local モード。同じ VID:PID の Tab5、それに P4-Nano・NARYAv3 も挿してある。焼く・シリアルを開く前に
  busid とチップのリビジョン (CoreP4X は v3.2) で必ず確かめる。busid・IP・機械の名前・MAC を文書やコミットに書かない。
- 終わったら、CoreP4X は新しいファームで動かしたままにし、シリアルの記録は開いたままにする (ユーザがタッチを試すため)。

## 止まる条件

- 既存の機種の構成 (esp-hosted の版、sdkconfig) を変える必要が出た。
- C6 を焼かないと進めないと分かった。
- 仕様の変更 (既存の機種の動き・操作が変わる直し方) が要る。

## report/c2.md に書くこと

経過、機種ごとに版を分けた作りとその理由、WiFi・BLE・遠隔操作・Asterism の結果、タッチの遅れの原因と直し、計測値、撤回した仮説、残件。
