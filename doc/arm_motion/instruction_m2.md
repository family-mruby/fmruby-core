# 指示: ROS 2 への橋渡しと RViz (M2)

> 2026-12-28 | 計画は plan.md (特に「ROS 2 と Asterism の関係」「画面」)。代役だけ。実物は使わない

先に読む: plan.md、report/m1.md、asterism の examples/arm/README.md・sim.sh・mrblib/ros.rb・ROS 2 の例 (examples/ros2_*)、family-mruby の docker/asterism/README.md。

## すること

1. **`examples/arm/ros.rb`**: Asterism のアームを ROS 2 のノード `arm_bridge` として見せる、ただ 1 つの橋渡し。
   - `<アーム>/arm/state` → `/joint_states` (sensor_msgs/JointState、時刻付き)。グリッパーの関節も入れる。止まっていても出し続ける。
   - `<アーム>/arm/world` と手先の位置・跡 → マーカー (visualization_msgs)。`world` を持たないアームでも動く。
   - 単位と関節の名前の変換はここで 1 回だけ。ROS 2 の側から体を動かす道は作らない。
   - ROS 2 が居なくても落ちない。アームが後から来ても、居なくなって戻っても続く。
   - 短く読みやすく書く。Asterism と ROS 2 のつなぎ方の見本になる。
2. **ROS 2 のコンテナ** (`examples/arm/ros2/`): jazzy + rmw_zenoh + robot_state_publisher + rviz2。`sim.sh` の中継役につなぐ。
   - URDF とメッシュは固定の版で取ってくる (`fetch.rb` と同じやり方、git に入れない)。**ライセンスの条文を読み、版と一緒に README に書く。** 使えない条件なら止まる。
   - RViz の設定ファイルを付ける。開いてすぐ、アーム・机・物・手先の跡が見える。
   - MoveIt は M4 で足す。今は入れない。
3. **`sim.sh start --rviz`**: ros.rb とコンテナと RViz も起動する。`stop` で全部片付ける。付けないときは今と同じ動き。
4. 試験、README (2 つの世界の分担の図か表)、report/m2.md。`docs/arm_example.ja.html` は触らない (後で親が直す)。

## 受け入れ

- 同じ角度で、MuJoCo の手先と URDF の手先 (tf で読む) の位置が 1 mm 以内。5 つ以上の姿勢で見る。合わないときは、合わせ方を勝手に決めず、差の中身 (土台の向き、原点、寸法) を調べて書く。変換だけで直るなら ros.rb か launch の 1 か所で直す。
- 手先を動かしている間、RViz のアームが MuJoCo の画面と同じ姿勢で動く。RViz の画面を画像で確認する (窓の絵を撮れないなら、仮想の画面で撮る)。
- `/joint_states` の毎秒の回数と、代役の状態が出てから ROS 2 に届くまでの遅れを測る。
- ros.rb とコンテナを止めても・付けても、M1 の操作の遅れが変わらない (PC の台本、30 回で見る)。
- `grep` で、ROS 2 の型とトピック名が `ros.rb` と `ros2/` の外に無い (説明の文書は除く)。
- `rake test:arm` が通る。fmruby-core のコードは変えないので `rake regress` は流さない。

## 範囲と決まり

- 触ってよい: asterism の `examples/arm/`、fmruby-core の `doc/arm_motion/report/m2.md`。asterism の本体 (`mrblib/`・`lib/`・`data/`) は触らない。型が足りなければ止まる。
- 公開のリポジトリの決まり、コミットの書き方、push しないことは instruction_m1.md と同じ。
- 確認は全部で 45 分ほどを目安にする。

## 止まる条件

asterism の本体を変えないとできない、URDF のライセンスが合わない、寸法が 1 mm を超えて違い変換で直らない、実物・実機が要る。
