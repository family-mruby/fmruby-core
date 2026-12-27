# G1 の指示: 双子のグリッパーを実物の形にする

> 状態: 指示 | 更新: 2026-12-27 | 自作の 2 本指を、メーカーのリンク式グリッパー (アダプティブ) の形と動きに差し替える

## 1. 前提

- 実物はリンク式 (2026-12-27 ユーザ)。
- 元にする物: メーカーの `elephantrobotics/mycobot_ros` (BSD-3-Clause、ブランチ noetic) の
  - `mycobot_280/mycobot_280jn_gripper_moveit/config/gazebo_firefighter.urdf` (JN 版 + グリッパー、重さの情報つき)
  - `mycobot_description/urdf/mycobot_280_jn/mycobot_280_jn_adaptive_gripper_parallel.urdf`・`_vertical.urdf` (取り付けの向きが 2 通り)
  - `mycobot_description/urdf/mycobot_280_jn/gripper_*.dae`
- 腕の関節の位置は今の双子と一致する (確認済み)。腕の MJCF は変えない。
- 連動は `gripper_controller` に対する mimic 5 つ。

## 2. すること

1. `MODEL_PIN`・`fetch.rb` に、使う `.dae` をコミットと sha256 で固定して足す。`.dae` は MuJoCo が読めないので、取ってきた後に手元で STL か OBJ に変換する。変換は Ruby の標準添付の物 (rexml は gem だが 3.4 に同梱) だけで書く。単位と上向きの軸、節点の変換行列を正しく当てる。変換した物もリポジトリに入れない。
2. `model/arm.xml` のグリッパーを差し替える。mimic は equality (joint) で連動させ、actuator は 1 つ。見た目はメッシュ、つかむ面は指先の箱。リンクどうしの衝突は切る。
3. 公開の値は今までどおり 0 閉〜100 開。関節の角度とは、指の間の距離が単調に変わる対応にする。全開・全閉の間隔を測って report に書く。
4. 手先の点 (指先の間) をモデルから決め、`TOOL_LENGTH` の既定、高さの検査の形、台本の姿勢を直す。取り付けの向きは引数か設定で選べるようにし、既定は parallel の URDF。違いが見た目に出る写しを 1 枚撮る。
5. README と試験を合わせる。

## 3. 決まり

- a1a2 の決まりを引き継ぐ。オブジェクトの呼び方は変えない。`real.rb`・`bridge.py`・`mycobot.rb` は、手先の長さの既定のほかは触らない。
- URDF の値に疑わしい所 (左右の非対称、指が貫通する範囲など) があれば、直さず report に書き、双子の側の範囲で避ける。
- 摩擦でつかめないときは weld でよいが、先に指先の箱・摩擦・力の上限を見直す。

## 4. 確認

- `rake test:arm`。台本が双子と模擬のアームの両方で最後まで動く。箱を持ち上げた高さと、置いた位置のずれを測る。
- 順運動学と MuJoCo の手先の差が 1 mm 以内。
- 開・半開・閉のグリッパーの拡大と、つかむ・運ぶ・置いた後の画面を撮って見る。指がめり込んだり、リンクが外れて見えたりしないこと。
- fmruby-core は、アプリを変えたときだけ `rake regress:draw`。

## 5. 終わり方

- asterism の `feat/arm-example` と fmruby-core の `develop` にコミットまで。push しない。`report/g1.md` を書き、`rake docs:index`。plan.md は変えない。
