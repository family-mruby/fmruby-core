# A1・A2 の指示: アームの双子と、実機の側

> 状態: 指示 | 更新: 2026-12-27 | asterism の `examples/arm/` に、MuJoCo の双子・実機の体・橋・模擬の相手・台本・表示を作り、端末のアプリから動かす

正は plan.md。先に asterism の `examples/mujoco/` (README・rover.rb・lib/mujoco.rb・fetch.rb) と、fmruby-core の `flash/app/test/rover_pilot.app.rb`・`rover_brain.app.rb` を読む。

## 1. 作る物

asterism の `examples/arm/` (ブランチ `feat/arm-example` を main から切る):

| ファイル | 中身 |
|---|---|
| `fetch.rb`・`MODEL_PIN` | メーカーの `elephantrobotics/mycobot_mujoco` (Apache-2.0) をコミットと sha256 で固定して取る。gitignore した場所に置く |
| `model/` | 自作の場面 (机・小さな箱) と腕の MJCF。見た目だけメーカーのメッシュを使い、衝突は箱・円柱などの単純な形。位置制御の actuator を足す。手先は自作の 2 本指 |
| `lib/arm_body.rb` | 公開するオブジェクト。仕事・範囲・高さの検査・状態。裏の実装を受け取る。順運動学も純 Ruby でここか隣に |
| `twin.rb` | 双子の体 (ノードの既定 `twin`)。`rover.rb` と同じ主ループの形 |
| `lib/mycobot.rb` | シリアルの命令 (組み立てと、途中で切れる・ごみが混ざる受信の読み取り)。TCP とシリアルのどちらでも |
| `real.rb` | 実機の体 (ノードの既定 `desk`) |
| `bridge.py` | アームの計算機で動く橋。Python 3.6 と pyserial だけ。接続は 1 つだけ受け、切れたら停止の命令を出す。既定では待ち受けるアドレスを引数で必ず渡させる |
| `fake_arm.rb` | 模擬の相手。TCP で同じ命令に答え、角度を時間で動かす |
| `script.rb` | 台本。`--arm twin` / `--arm desk` だけで相手が変わる。箱を運ぶ |
| `view.rb`・`view.py` | 状態のキーを受けて MuJoCo の画面に姿勢を出す。双子にも実機にも使える。画面なしで PNG を 1 枚書く形も付ける |
| `README.md` | 使い方。実機の前の注意 (力を抜くと腕が落ちる、電源をすぐ切れる所に) |
| 試験 | 命令の組み立てと読み取り、仕事と検査、順運動学。リポジトリの試験の流儀に合わせる |

fmruby-core: `flash/app/test/arm_pilot.app.rb`・`.app.toml`。関節を選んで動かす・グリッパー・停止・状態の表示。双子と実機のどちらにもつなげる。

## 2. 決まり

- 命令の番号・符号・単位・停止の命令は、`pymycobot` (MIT) の 280 のソースを読んで決め、出どころを README に書く。推測した所は report に「実物で要確認」と並べる。
- 関節の範囲は、メーカーのモデルと文書の狭い方。
- 速さの上限は体の側に置く (実機の既定の上限は 40)。NaN・個数違い・数でない値も断る。
- 実機の体は、網のルータとの接続か橋との接続が切れたら止める。つなぎ直しても自分からは動かない。
- 起動しただけで実機を動かさない (力を入れるのも、呼ばれてから)。
- 順運動学は、双子の MuJoCo の手先の位置と比べて 1 mm 以内。
- つかむ動きが摩擦で安定しないときは、手先に固定する方法 (weld) にしてよい。report と README にそう書く。
- コメントと README は英語の ASCII だけ。MuJoCo の構造体の表を足すときは `layout_gen.rb` を直して作り直し、台車の例が動くことを見る。
- gem の本体 (`lib/`・`mrblib/`)、ほかのリポジトリ、fmruby-core のファームウェアは変えない。

## 3. 確認

- plan.md の受け入れ条件 1〜5。確認の台本は 1 本 1 分ほどに収める。
- 双子の画面を PNG で撮り、腕の形と、箱をつかんで運ぶ途中の 3 枚を自分の目で見る。
- fmruby-core は `rake regress` を 1 回。画面・大きさの回帰は流さない。

## 4. 止まる条件

- 実機・sudo・ユーザの目や手が要る。
- 上の「変えない」所の変更が要る。
- オブジェクトの呼び方 (plan.md の表) を変えたくなった。
- モデルやメッシュのライセンスに疑いが出た。

## 5. 終わり方

- asterism は `feat/arm-example`、fmruby-core は今の develop に、コミットまで。push しない。
- `report/a1a2.md`: 作り、受け入れ条件ごとの結果と実測値、見立てと違った点、撤回した仮説、実物で要確認の一覧、残件。plan.md は変えない。
- 起こしたコンテナ・sim・プロセスは止める。実在の IP・パス・端末の名前を書かない。
