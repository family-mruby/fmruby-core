# 変わった所だけを描く (部分描画の仕組みと決まり)

> 状態: 完了 | 更新: 2026-12-29 | 画面は、前のフレームから変わった矩形だけを合成して出す。P4-Nano・Tab5・StackChan は fmruby-core の display_local、Retro と sim は graphics-audio が行う。合成の入力を足すときは前のフレームの控えにも足す (忘れると古い絵が残る)。検査のビルドの使い方、`partial_present` の設定、IDF の非公開のヘッダ

経緯と測った値は doc/partial_present/ (しくみの図解は同じ所の explainer.html)。ここは今の形と、直す人が守ることだけを置く。

## 1. どこで動くか

| 端末 | 描く所 | 部分描画 |
|---|---|---|
| NARYAv4 (P4-Nano)・Tab5 | fmruby-core `main/drivers/display_local/` | あり (起動した最初から) |
| StackChan (S3、SPI の LCD) | 同じ `display_local/` (矩形は `display_backend_cpu.cpp` の `cpu_present_rect` が SPI で送る) | あり (同じ) |
| NARYAv3 (Retro)・sim (Retro と Modern) | graphics-audio `main/graphics/partial_present.cpp` | あり (同じ) |
| CoreP4X、AtomS3R・StickS3・StopWatch、ブラウザ版・ネイティブ版 | display_local の全面の道 | なし (毎回、全面) |

sim の 640x360 の全画面のアプリの間は、sim だけの別の道で全面を出す。

**設定**: `/etc/system_conf.toml` の `partial_present` (既定 true)。false なら毎回、全面を描く。起動時に読む。Config の画面には出ない。
false のときだけ、core が起動時に `FMRB_LINK_GFX_SET_PARTIAL_PRESENT` を 1 回、表示の側へ送る。true のときは何も送らない。
表示の側は INIT_DISPLAY を受けるたびに部分描画へ戻るので、前の起動の設定は残らない。この命令を知らない
古い graphics-audio は、もともと全面を描くので、通信プロトコルのバージョンは上げていない。

## 2. 変わった所の求め方

1. **層の比べ**: 合成の直前に、合成に使う物 (canvas の順・位置・大きさ・表示範囲・切り抜き、スプライト、カーソル) を前のフレームの控えと
   比べる。違えば、前と今の矩形の両方が「変わった所」になる。位置を変える・隠すといった命令の側には、何も書かなくてよい。
2. **画素の比べ**: アプリの描いた分は、present の写しのときに行ごとに比べ、違う所だけを写して矩形にする。描画の命令の種類は見ない。
3. 矩形の数には上限 (P4 は 4、graphics-audio は 6) があり、あふれたら近い 2 つをつなぐ。捨てることは無い。
4. P4 と StackChan は合計が画面の 35% を超えたら全面 (拡大で同じ画素を 2 回運ぶため)、graphics-audio は合計が画面以上のときだけ全面。

## 3. 合成の入力を足す人への決まり

**絵を決める物を足したら、前のフレームの控えにも足す。** 忘れると「変わっていない」と見なされ、古い絵が画面に残る。ビルドは通り、
全面を描くきっかけ (Window を開くなど) で消えるので、目では気づきにくい。

| 足す物 | display_local (P4) | graphics-audio |
|---|---|---|
| canvas ごとの値 (位置・切り抜き・透過の色など) | `shown_canvas_t` に足し、`collect_damage` で埋める | `pp_layer_t` に足し、`pp_render_frame` で埋める |
| canvas の上に重ねる物 | `collect_damage` で、前と今の矩形を足す (スプライトの扱いが手本) | `pp_note` (render バッファに描く物)、`pp_overlay_t` (カーソルのように最後に重ねる物) |
| present を通らずに表示用のバッファを書き換える物 | `canvas_damage` か `canvas_damage_all` (動画の扱いが手本) | `pp_note`。分からなければ `pp_force` (次は全面) |
| canvas へ直接描く命令 | 要らない (present で比べる) | `resolve_draw_target` を通らないなら `PP_DRAWS_ON` (背景の canvas は present 無しで見えるため) |
| パネルや映像の面へ直接描く物 | 全面に戻す (控えの `fb` を空にする) | `PP_DRAWS_ON(PP_SCREEN)` か `pp_force` |

控えの構造体は `memcmp` で比べる。項目を足しても 0 で埋めてから使う形を変えないこと。

## 4. 検査のビルド

環境変数 `FMRB_PARTIAL_PRESENT=2` でビルドすると、描いたフレームごとに全面の絵を別に作り、全画素を比べる。**上の表に触ったら、
検査のビルドで、変えた所が動く場面を通す。** 検査は遅いので、時間の測定や配布には使わない。ほかの値と無指定は、ふつうのビルド。

**sim と Retro** (graphics-audio のビルド。環境変数なしで作り直せば元に戻る):

```
FMRB_PARTIAL_PRESENT=2 rake build:linux     # Retro は rake build:esp32
```

graphics-audio のログに 5 秒ごとに `PP check: frames=.. raced=.. BAD=.. (total ..)` が出る。`BAD` が 0 なら合格。違いがあれば
`PP CHECK: N pixels differ in (x,y)-(x,y)` に場所が出る。`raced` は、比べる間に背景が描かれて比べられなかった数。
背景以外の canvas では、比べる 2 枚が同じ render バッファから作られるので、present の写しそのものの誤りは、この検査に出ない。

**P4-Nano と Tab5** (StackChan では使えない。パネルの面を読んで比べるため。fmruby-core のビルド。選択を替えるときは `rake clean_all` から):

```
FMRB_HW_TARGET=NARYAv4 FMRB_PARTIAL_PRESENT=2 rake build:esp32
```

端末の `/tmp/pp.cmd` に命令のファイルを置き、答えを `/tmp/pp.out` で読む。`check 1` で比べ始め、`stat` で数を出す (`bad=` が 0 なら合格)。
命令の一覧は `display_partial_check.h`、流し方の例は doc/partial_present/report/s3.md の `pp` の行。

## 5. P4 の拡大と、IDF の非公開のヘッダ

PPA の拡大は隣の画素を混ぜるので、矩形だけを拡大すると縁の 1 画素が全面のときと違う。そのため 1 画素広い矩形を別の領域 (PSRAM 1 MB、
初めて部分を出すときに取る) へ拡大し、内側だけを 2D-DMA でパネルの面へ写す (`display_partial_ppa.cpp`)。

この写しに、**esp_lcd の非公開のヘッダ `esp_async_fbcpy.h`** を使っている (IDF の DPI パネルのドライバが自分のために使う口)。
公開の API ではないので、IDF を上げるときは次を見る。

- `components/esp_lcd/priv_include/esp_async_fbcpy.h` があるか。`main/CMakeLists.txt` がこのディレクトリを include に足している。
- `esp_async_fbcpy_install`・`esp_async_fbcpy` の引数と `esp_async_fbcpy_trans_desc_t` の項目 (画素の形式の `pixel_format_unique_id` を含む)。
- 前後のキャッシュの扱いを誰がするか (今は呼ぶ側。`copy_to_panel` のコメント)。
- 上げた後、検査のビルドで `shape 0`・`shape 1` と `check 1` の違いが 0 か。

無くなっていたら、写しを PPA の SRM (1:1) に替えられる。遅いが画素は同じ (doc/partial_present/report/s2.md の表)。
