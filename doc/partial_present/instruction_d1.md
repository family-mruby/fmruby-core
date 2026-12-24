# D1: 部分描画を develop に入れる形にする (P4-Nano・Tab5・Retro・sim)

試作 (`proto/partial-present`、両リポジトリ) を、製品の既定の動きとして入れ直す。採用は決まっている (plan.md)。
新しい工夫は足さない。画素と時間は試作で確かめてあるので、作り替えた所が試作と同じ動きをすることを見る。

## 先に読む物

- ../../CLAUDE.md、../../../CLAUDE.md、../../../doc/agent_workflow.md (決まり。ここには繰り返さない)
- plan.md、explainer.html (しくみ)、report/s2.md・s3.md・r1.md (値と、残した仕事)
- 差分: 両リポジトリで `git diff develop...proto/partial-present`

## 作業場所

- 両リポジトリとも develop から `dev/partial-present` を切り、そこへコミットする。試作の履歴は持ち込まず、差分を入れて整える。
  develop・`proto/partial-present` は動かさない。push しない。
- 本体の checkout を使う。同時に作業するサブはいない。終わったら `dev/partial-present` のままでよい。
- コミットしない物 (作業の前からある): 両リポジトリの submodule の変更、graphics-audio の `flash/etc/display_conf_linux.txt` と `flash/home/`。
  消したり戻したりもしない。
- **端末に触らない** (書き込み・シリアル・電源とも)。Retro はユーザが使っている。

## 作る物

1. **既定で入れる**。P4-Nano・Tab5 (fmruby-core) と、Retro・sim (graphics-audio) のビルドは、環境変数が無くても部分描画が入り、
   起動した最初から有効。CoreP4X・ブラウザ版・ネイティブ版は今のまま (全面)。
   `FMRB_PARTIAL_PRESENT` は検査付きのビルド (`2`) を選ぶためだけに残す。コメントから「試作」の説明を消し、今の動きを書く。
2. **見比べ用の物を外す**。Ctrl+F12、画面の札 (PARTIAL / FULL)、`FMRB_LINK_GFX_PARTIAL_TOGGLE`、
   それだけのためのコード (`FMRB_PARTIAL_PRESENT_LINK` など)。Ctrl+F12 は今の製品と同じくアプリへ届く。
   検査が札や切り替えに頼っている所は、検査のビルドの中だけに残す。
3. **戻すための設定**。`/etc/system_conf.toml` の `partial_present` (既定 true)。false なら全面を描く。Config の画面には出さない。
   Retro と sim でも同じ設定が効くようにする: false のときだけ、起動時に graphics-audio へ命令を 1 つ送る。
   true のときは何も送らない。命令は `fmrb_link_protocol.h` に足し、通信プロトコルのバージョンはその近くの決まりに従う
   (上げるのはリリースごとに 1 回。3.8.0 の後にもう上がっていれば、その番号に足す)。
   設定の雛形と、設定を説明している文書に、1 行ずつ足す。
4. **Retro の内蔵 RAM の +24 バイトを 0 にする**。増やした静的な変数を PSRAM へ置く。割り込みやキャッシュの止まる間に触る物が
   あれば、置けない理由を report に書いて残す。
5. **決まりを文書にする**。`doc/reference/` の表示の資料 (`display_pipeline_p4.html` と同じ話題の文書があればそこ、無ければ
   短い 1 本) に、合成の入力を足す人への決まり (前のフレームの控えに足す。忘れると古い絵が残る。検査のビルドの使い方) と、
   IDF の非公開のヘッダ `esp_async_fbcpy.h` を使っていること (IDF を上げるときに見る所) を書く。
   コードの、控えの構造体の所にも 1〜2 行の英語のコメントで同じ決まりを書く。

## 受け入れ条件

| | 条件 | 見方 |
|---|---|---|
| 1 | 環境変数なしのビルドが、NARYAv3・NARYAv4・TAB5 と、graphics-audio の ESP32・linux で通る | ビルド |
| 2 | sim (Retro と Modern) で、検査付きのビルドの違う画素が 0。文字の追記・Window の移動・カーソル・メニュー・スプライト・全画面のアプリ・アプリの起動と終了を通す | 検査のログ |
| 3 | `partial_present = false` で全面に戻る (sim で 1 回)。true では追加の命令を送らない | ログ |
| 4 | 内蔵 RAM の静的な使用量が、graphics-audio・core の 3 機種とも develop と同じ | size / map |
| 5 | `rake regress` が通る | 1 回。直して落ちたものだけ流し直す |

重い回帰 (`regress:screens`・`:run`・`:size`) は流さない。親がまとまりの終わりに流す。sim の画面が変わるはずは無い。
時間は測り直さない。待ち時間を減らすため、互いに関係しないビルドは順に流す間に文書を書く (build/ は 1 組なので並べない)。
検査は 1 場面 1 分ほどで足りる。見込みは全部で 90 分以内。

## 止まる条件

止まったら report に状況を書いて返す。

- ユーザの作業や端末が要る
- 違う画素が出て、原因が試作から持ち込んだ作りにある (対症で境を変えて消さない)
- 通信プロトコルの古い相手と話せなくなる形しか取れない
- 設定・操作・見え方が、上に書いた以外で変わる
- 範囲外の変更、sdkconfig、submodule の変更が要る

## report/d1.md に書くこと

受け入れ条件の結果、試作から変えた所、内蔵 RAM・PSRAM・ファームの大きさの差、見立てと違った点、残り、端末で見るとよい所。
コミットは種類ごとに分ける (core のコード・graphics-audio のコード・文書)。plan.md は親が直す。
