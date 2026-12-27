# 指示: 手先をリアルタイムに動かす (M1)

> 2026-12-27 | 計画は plan.md (特に「手先を動かす操作」「端末からの操作」「画面」)。代役だけ。実物は使わない

先に読む: plan.md、../arm_twin/plan.md、../arm_twin/report/、asterism の examples/arm/README.md と docs/arm_example.ja.html、fmruby-core/CLAUDE.md、family-mruby の doc/agent_workflow.md。端末のアプリはスキル fmrb-app-new。

## すること

1. **体に、目標の差し替えを足す** (`lib/arm_body.rb`): 続けて届く目標の角度を、止まらずに追いかける呼び出し。
   - 決まった時間 (0.3 秒) 次が来なければ、その場で止まる。`stop`、範囲、机との高さの検査は、今の `move` と同じく働く。関節の速さの上限も体が守る。
   - `move`・`grip` との関係 (取り消し、同時に使えるか) を決めて README に書く。操作しながらグリッパーは動かせること。
   - `TwinDrive` に実装する。`MyCobot::Drive` は「できない」と答えるだけにし、`info` の features で分かるようにする (実物は M5)。
2. **`motion.rb`** (`<ノード>/arm/motion`): `jog(velocity)`。土台から見た前後・左右・上下の速さ (m/s) を受け、手先の向きを保って、毎秒 50 回、次の目標を体に渡す。
   - 計算は MuJoCo の `mj_jacSite` (`examples/mujoco/lib` の包みに足す)。伸び切り・関節の端の近くでは、速さを落として止まり、理由を `state` に出す。暴れないこと。
   - 使えるのは 1 人。別の人の `jog` は断る。押している人が 0.3 秒黙ったら空ける。
   - 頼まれた速さへは、急に変えずになめらかに近づける。
   - 送り方 (呼び出しか、トピックか) は、遅れを測って選ぶ。理由を report に書く。
   - 後の段で `plan`・`run`・`go` が同じオブジェクトに入る。箱や「運ぶ」を前提にしない。
3. **端末のアプリ `arm_pilot`**: 今の関節ごとの操作を残し、手先の操作の画面を足す。
   - キーボード: 押している間だけ動く。USB のコントローラ: 左スティックで前後・左右、右スティックの上下で上下、ボタンでグリッパーと停止。倒し具合で速さが変わる。中心の近くは 0。抜けたら止まる。
   - `stop` は `arm/body` へ直接送る。アプリが裏に回った・閉じた・通信が切れたときも止まる。
   - 手先の位置と、止まった理由を出す。
4. **`sim.sh start` / `stop`**: 中継役 (docker)・`twin.rb`・`motion.rb`・MuJoCo の画面をまとめて起動・終了する。画面用の Python (mujoco 3.15.0) は `examples/arm/vendor/` に無ければ作る。既に 7447 が使われていれば、それを使うか止まるかを分かるように出す。画面を付けない選択も持つ。自分が起動した物だけを止める。
5. 試験 (`rake test:arm`)、README、report/m1.md。

## 受け入れ

- 倒して (頼んで) から代役の手先が動き出すまで 0.1 秒以内。中央値と最悪を測る (PC の台本から、100 回)。sim の端末のアプリからも測れるなら測る。
- 円を描くように向きを変え続けて、途中で止まらない。頼んだ向きと実際の動きのずれ、手先の向きのずれを数値で書く。
- 離す・`stop`・アプリの強制終了・`motion.rb` の強制終了・中継役を止める、のどれでも 0.5 秒以内に止まる。
- 伸び切った所、関節の端、机の近くへ押し続けても、暴れず、机に触れない。
- `script.rb` と今の試験がそのまま通る。
- sim の端末 (docker の Linux 版) の `arm_pilot` をキーボードで操作し、代役が動く。コントローラの分は、値の扱いをホストの試験で見る。実機に挿す確認は残件に書く。
- fmruby-core は `rake regress` を 1 回。

## 範囲と決まり

- 触ってよい: asterism の `examples/arm/`・`examples/mujoco/lib/`・`test` の登録、fmruby-core の `flash/app/test/arm_pilot*` と `doc/arm_motion/`。asterism の本体 (`mrblib/`・`lib/`) と、fmruby-core のほかのコードは触らない。
- asterism は公開のリポジトリ。コード・コメント・README は英語で ASCII だけ。IP・ノード名・手元のパス・発表の話を書かない。
- コミットは段の中で意味ごとに分ける。push しない。asterism のコミットの末尾は `Co-Authored-By: Claude Opus 5.6 <noreply@anthropic.com>` だけ。fmruby-core は、その下に `Claude-Session: https://claude.ai/code/session_01Ay4JVQTNZBgB5esMjxJozW` も付ける。
- 確認は全部で 60 分ほどを目安にする。

## 止まる条件

asterism の本体を変えないとできない、`arm/body` の今の呼び出しの動きを変える必要がある、実物・実機が要る、内蔵 RAM が増える。状況を report/m1.md に書いて返す。
