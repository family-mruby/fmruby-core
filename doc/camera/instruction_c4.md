# 指示: カメラの層を分け、撮影中の印を出す (C4)

> 2026-12-27 | ブランチ `feature/tab5-camera`。計画は plan.md の「層と基本ルール」「撮影中の印」

先に読む: plan.md、report/c1c3.md、fmruby-core/CLAUDE.md、doc/agent_workflow.md (family-mruby 直下)。

## すること

1. **分ける**: 今の `components_tab5/fmrb_camera` を、共通の部分と Tab5 のカメラの部分に分ける。
   - 共通の部分は Tab5 専用の置き場から出し (`components/fmrb_camera` を想定)、ESP-IDF のカメラの部品に依存させない。
   - カメラごとの部分は関数の表 1 つで渡す。表の中身は open・capture・close と、大きさの上限。持ち主・強制終了・形式の変換は書かせない。
   - plan.md の基本ルール 1〜9 を、表のヘッダのコメントに英語で短く書く。次にカメラを足す人が読む場所はそこ。
2. **`FMRB_HAS_CAMERA`**: `fmrb_hw_defines.cmake` に足し、`main/app` の `#ifdef FMRB_HW_TAB5` 6 か所を無くす。無い機種と sim では、共通のヘッダの関数が何もしない inline になる。libmruby 側の `FMRB_HAVE_CAMERA` も同じ名前にそろえる (rake と CMake の食い違いに注意)。
3. **基本ルールとの突き合わせ**: 今の実装を 1〜9 と 1 つずつ比べ、外れている所を直す。分かっている物: 呼び出しの時間の上限 (`open`・`capture` の最悪の時間を数えて書く)、終了の合図で `capture` が戻るか、`close` の 2 回目、`release_owner` と強制終了の順。
4. **印**: 共通の部分に「使用中か」を足し、FmrbSystem から聞けるようにして (既にある platform の表の形に合わせる)、デスクトップのメニューバーに小さなカメラの印を出す。
   - 使っている間だけ出す。ほかの表示の位置は動かさない。既存の印や時計と重ならない所を選ぶ。
   - バーの今の更新の周期で聞く。新しいタスクやタイマーを作らない。変わったときだけ描く。
   - Retro と Modern は同じコード。色に 0x01 を使わない。
   - デスクトップは Spinel。基底クラスに ivar を足さない。型が絞れているか、生成された C で見る。
5. sig・API の文書・report/c4.md・plan.md の段の表を更新し、`rake docs:index`。

Ruby の `Camera` の API と動きは変えない。

## 触らない物

sdkconfig 一式、submodule、graphics-audio、カメラ以外の機能。`fmrb_hal_spi` は直さない。

## 確認

- `rake regress` (印の場面を 1 つ足す。使用中の答えを差し替えて描画を記録する)。
- エディタを sim で 1 回開いて 1 打鍵 (デスクトップが Spinel のため)。
- ビルド: Tab5 と、カメラの無い S3 (Retro) を 1 つ。S3 は内蔵 RAM が変わらず、増えた大きさが 1 KB 以内。`main/`・`lib/gems` にカメラのための機種名の分岐が残っていないことを grep で見る。
- Tab5 (下の手順) で、report/c1c3.md の値と比べる:
  - 速さ (毎秒 6.2 回)・開く時間 (230〜335 ms) が悪くなっていない。
  - 開閉 20 回と、**撮影中の強制終了 20 回**の後で、内蔵 RAM と PSRAM の空きが最初と同じ。`Guru|abort` が 0 件。その後も普通に開ける。
  - 2 つ目のアプリの `open` がエラーになる。閉じた後は開ける。
  - 印が、開く・閉じる・強制終了に合わせて出て消える (画面の写しはメニューバーの所だけを切り出して見る)。

全部で 60 分ほどを目安にし、長くなりそうなら確認を絞って report に書く。

## Tab5 の手順

- `board_power` で on (busid を渡す)、`serial_start`、応答は `tab5_ip board: "tab5"`。
- 焼くときは必ず `app_sync: true`。/home はユーザの物で、消さない。試験の物は `tab5_fs tests_push` で送り、終わったら消す。
- 音はミュートのままにする (今もミュート)。
- **カメラの映像は git に入れない。** scratchpad だけに置き、終わったら消す。
- 終わったら serial を止め、開発版を入れたまま電源を切る。

## 止まる条件

止めて、状況を report/c4.md に書いて返す:

- Ruby の API や、利用者から見た動きを変えないと直せない。
- sdkconfig・submodule・範囲外のファイルの変更が要る。
- 内蔵 RAM が増える。
- 人の手 (タッチ・ボタン・耳・QR をかざす) が要る。QR と実際のタッチは、親がユーザに頼む。

## コミット

ブランチに、分ける・印・文書でコミットを分ける。push はしない。件名は `<種類>(<場所>): <要約>`。末尾:

```
Co-Authored-By: Claude Opus 5.6 <noreply@anthropic.com>
Claude-Session: https://claude.ai/code/session_01Ay4JVQTNZBgB5esMjxJozW
```

文書に IP・ノード名・bus id・手元のパスを書かない。この指示書の bus id の行は、コミットの前に親が消す。
