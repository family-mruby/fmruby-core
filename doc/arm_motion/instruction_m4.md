# 指示: A から B への移動の計画と実行 (M4)

> 2026-12-28 | 計画は plan.md (特に 3、「A から B への流れ」、6、「画面」)。代役だけ。実物は使わない

先に読む: plan.md、report/m1.md〜m3.md、asterism の examples/arm/ 全部と tools/asterism_msggen.rb、MoveIt 2 (Jazzy) の公式の文書。

## 1. MoveIt を試し、使うか決める (先に、30 分まで)

- `examples/arm/ros2/` のイメージに MoveIt (`move_group` と OMPL) を足す。URDF は M2 と同じ物を使う。SRDF と設定は、この例のために短い物を自分で書く (除く組は README の表に合わせる)。
- `ros.rb` から `/compute_ik`、`/plan_kinematic_path`、`/compute_cartesian_path` をサービスで呼ぶ。型は `asterism_msggen.rb` で作り、例の中に置く。
- 次を全部満たせば MoveIt を使う: 起動から計画できるまで 30 秒以内、物をよける計画 1 回の中央値 1 秒以内 (20 回)、20 回の成功が 18 回以上、イメージの増えが 1.5 GB 以内、asterism の本体を変えずに Ruby から呼べる。
- 満たさなければ、測った値を report に書き、MoveIt を足した分を消して、plan.md の「MoveIt を使わないと決めた場合」の形で作る。両方は作らない。

## 2. 作る物

1. **`arm/solver`** (MoveIt の場合は `ros.rb` が見せる): 始め・行き先・物・触れてよい組を受け、候補の動き (時刻付きの角度の列) を返す。体は動かさない。ROS 2 の言葉を外に出さない。
2. **`arm/motion` に `plan(goals)`・`run(id)`・`go(goals)`** を足す。
   - 行き先の列: 手先の位置 (`pos`)、向き (省けば自由か今の向きかを決め、理由を書く)、まっすぐ行く (`straight`)、関節の角度、グリッパーの開き、待つ。それぞれに `touch` を付けられる。
   - 候補を `off: 0` の 1 通りで絞り、残った物を `arm/rehearsal` で最後まで試し、通った中から選ぶ。選び方 (時間とすき間) を README に書く。
   - だめなら体を動かさず、どの行き先が、なぜだめかを返す。
   - `plan` は時間がかかる。待たせている間も `jog`・`state` を止めない。
   - `run` は、計画したときと姿勢や物の位置が変わっていたら断る。動きは体の `follow` で続けて送り、途中の点で止まらない。計画と実際の角度が離れたら止める。
   - 実行中に `jog` が来たら、実行をやめて操作へ移る。操作中の `run` は断る。`stop` は今のとおり体へ直接。
   - 終わりに、着いた所のずれと、物が予定どおりの所にあるか (`moved`) を返す。
3. **例の台本 2 つ**: `carry.rb` を新しい呼び出しで書き直す (角度の直書きと逆運動学を持たない)。もう 1 つは、箱と関係の無い `draw.rb` (空中に形を描く)。`lib/posture.rb` が不要になれば消す。`script.rb` は残す。
4. **画面**: 計画した動きを、実行の前に、MuJoCo の画面では半透明のアームか手先の線、RViz では手先の線で見せる。
5. **端末のアプリ `arm_pilot`**: 手先の操作の画面に、今の位置を覚えるキー (A と B の 2 つ) と、そこへ計画して動くキーを足す。計画中・だめだった理由・実行中を出す。
6. 試験、README、report/m4.md。

## 受け入れ

- 手先の位置だけを渡して着く。10 組の A と B で、着いた所のずれ (最大) を書く。
- A と B の間に物を置くと、よけて着く (3 つの配置)。よけられない配置・届かない所・机の中では、体を動かさず理由を返す。
- `carry.rb` と `draw.rb` が、同じ呼び出しだけで動く。箱を運んだ先のずれを書く。`lib/` と `motion.rb`・`rehearsal.rb`・`ros.rb` に、箱や「運ぶ」に関わる分岐が無い。
- 実行中に `jog` を送ると 0.2 秒以内に操作へ移る。実行中の `stop`・`motion.rb` の強制終了で 0.5 秒以内に止まる。
- MoveIt のコンテナを止めても、`jog`・`move`・`stop` は動き、`plan` は理由を付けて断る。
- `plan` の時間の中央値と最悪 (計画と試しに分けて)。
- 計画の間、`jog` の動き出しの遅れが 0.1 秒以内のまま。
- sim の端末の `arm_pilot` で A と B を覚え、行き来できる。
- `rake test:arm`、fmruby-core の `rake regress` を各 1 回。

## 範囲と決まり

- 触ってよい: asterism の `examples/arm/`・`examples/mujoco/lib/`・`examples/mujoco/layout_gen.rb`、fmruby-core の `flash/app/test/arm_pilot*` と `doc/arm_motion/` (plan.md と指示書は除く)。asterism の本体は触らない。
- 公開のリポジトリの決まり、コミットの書き方、push しないことは instruction_m1.md と同じ。
- 確認は全部で 90 分ほどを目安にする。開いた画面は、終わったら閉じる。

## 止まる条件

asterism の本体を変えないとできない、ライセンスが合わない、`jog`・`follow`・`move` の今の動きを変える必要がある、実物・実機が要る。
