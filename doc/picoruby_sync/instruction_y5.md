# Y5 の指示: gem の候補を 1 つずつ足して測る

> 状態: 完了 | 更新: 2026-12-09 | report/y5.md。 plan.md の Y5 の表の候補を、1 つずつ足したときの大きさ・VM プール・内蔵 RAM の増えを測り、表にする。入れるものはユーザが選ぶ (この段では入れない)

計画は plan.md (Y5 の節と「決まったこと」)、直前の段は report/y4f.md (5 章: Retro の VM の余裕と、残る選択)・y4d.md・y4a.md。

## 候補

| 候補 | 中身 | 備考 |
|---|---|---|
| `mruby-eval` (picoruby-eval と替える) | エラーに元のファイル名と行、文字列の instance_eval・class_eval | 替えると lib/upstream の picoruby-eval の写しが要らなくなる。`mruby-binding` は入っている |
| `mruby-enum-ext` | sort_by・sum・group_by・each_slice・tally ほか | |
| `mruby-hash-ext` | dig・fetch・slice・transform_values ほか | |
| `mruby-object-ext` | instance_exec・tap・then | |
| `mruby-numeric-ext` | even?・odd?・positive?・digits ほか | |
| `mruby-compar-ext` | clamp | 上流の標準には無い |
| `mruby-data`・`mruby-struct` | Data.define・Struct | struct は上流の標準には無い |
| `mruby-catch` | catch・throw | 上流の標準には無い |
| `mruby-fiber`・`mruby-enumerator`・`mruby-enum-lazy` | Fiber、Enumerator#next、Lazy | doc/reference/mruby_task_fiber.md の決まり (入れない) を改めるかの材料。y4a で 3 つの再現はホストで通った |
| `picoruby-regexp` | 正規表現 | Retro にも入れるか、Modern だけか |

`picoruby-fmrb-core-ext` (C で足したメソッド) と重なるものは、重なる分を数える (足すなら core-ext の側を外す)。

## 測るもの (候補ごと)

1. **ファームの大きさ**: `rake regress:size ALL=1 FIRMWARE_ONLY=1` で、全 5 機種の flash と区画の空き、DIRAM・IRAM (内蔵 RAM は増えないはず。増えたら書く)。
2. **VM プール**: sim (Retro・Modern) の `rake regress:run` で、アプリごとの使用量の増え (基準は更新しない)。
3. **Retro の実機**: 候補を全部足した版と、推奨の組み合わせの版の 2 つだけ、NARYAv3 の実機で VM を開いた直後と実行中の使用量
   (report/y4f.md と同じ測り方、Board Tour)。1 つずつは sim の値で見当を付ける。
4. **Fiber**: mruby-fiber を足した版で、doc/reference/mruby_task_fiber.md の 3 つの再現を sim と Retro の実機で流す
   (y4a ではホストだけ)。
5. **gem ごとの動き**: 足した gem のメソッドが sim で動くこと (一時的な試験のアプリで 1 回。コミットしない)。

足した変更は測ったら戻す。候補を入れたままコミットしない。測るための道具の直しや一時的な build config はコミットしない
(残す価値のある道具の直しだけ、別のコミットにしてよい)。

## 書くもの

- `doc/picoruby_sync/report/y5.md`: 候補ごとの表 (flash・区画の空き・内蔵 RAM・VM プール (sim Retro・Modern)・重なり)、
  Retro の実機の 2 つの組み合わせの値、Fiber の結果、推奨の組み合わせとその理由 (Retro の小さい区画の 7 割の線、
  ATOMS3R・STICKS3 の区画の空き、ユーザから見た価値)。
- コミットは feature/picoruby-sync に report だけ (と、残す価値のある道具の直し)。push はしない。

## 実機

- **NARYAv3 (S3) だけ**。手順と注意は instruction_y4f.md の「実機」と同じ (電源を入れて使い、終わったら lend して電源を落とす。
  WiFi が無いので keep_home_serial。/home の控えは消さない。秘密は表示しない)。ほかの実機は使わない。
- 終わったら実機には feature/picoruby-sync の最後の版 (候補を入れない版) を入れておく。試験のアプリは消す。

## 止まる条件

- 内蔵 RAM が増える候補があり、測るのに手当てが要るとき (表に書いて続けてよい。手当てはしない)。
- 実機が起動しない・クラッシュが続くとき (前の版に焼き戻してから止まる)。/home の控え・書き戻しの失敗。
- graphics-audio・sudo・ボタン・初めての usbipd bind が要るとき。
