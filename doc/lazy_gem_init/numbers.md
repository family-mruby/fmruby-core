# gem の初期化を遅らせる: 数字

> 計画: [plan.md](plan.md) | 報告: [report/l1.md](report/l1.md) | 更新: 2026-12-18 (L1)

ブログに使う数字をここに集める。表ごとに、測った構成・コミット・測り方を上に書く。

## 共通の測り方

- **端末**: ネイティブ版 (Linux の 1 プロセス、x86-64、`rake native:mruby native:core`、エンジンは standard、
  machine sdl、headless)。mruby の VM の数え方 (estalloc の VM プール) は sim と同じだが、値は sim と数十〜数百バイトずれる
- **VM の量**: debug server の `gc` (アプリごとの完全な GC) を 2 回 → `ps` の `mem_used` (その VM の estalloc の使用量、バイト)。
  同じビルドで同じアプリを 2 回測って同じ値 (揺れ 0) を確かめてから使う
- **最小のアプリ** (L1 hello): 一時のアプリ。`on_create` で Window (120x40) に `"Hello"` を 1 行描いて present するだけ。
  コミットしていない (下に全文)

```ruby
class L1HelloApp < FmrbApp
  def on_create
    @gfx.draw_text(4, 4, "Hello", 0x00)
    @gfx.present
  end
end
```

- mruby の VM のオブジェクト (RVALUE、このビルドで 40 B) は 1,024 個ずつのページ (40,992 B) で取る。GC は空になったページだけを
  返す。よって「オブジェクトが減った分」は、ページの枚数が減ったときだけ VM の量に出る

## 1. #8066 を当てた前後 (lazy の gem なし)

- 前: b26fab40 (develop、patch の行を一時に外した木)。後: a06d337b (patch を当てた木、`rake clean` から作り直し)

| アプリ | 前 | 後 |
|---|---:|---:|
| L1 hello | 450,720 | 450,720 |
| Kamon | 486,720 | 486,720 |
| MML | 480,296 | 480,296 |
| system_desktop (mruby) | 947,200〜947,208 | 947,200〜947,208 |

## 2. gem ごとの起動時の費用

- ビルド: a06d337b + **一時の計装** (コミットしていない)。生成された `gem_init.c` (全体の 1 つと gem ごとの 69 個) に、
  完全な GC をしてから VM の量を記録する関数を差し込んだ。差し込んだ所は、gem の初期化の前・C の初期化 (`mrb_<gem>_gem_init`)
  の後・mrblib (`mrb_load_proc`) の後
- アプリ: L1 hello の VM (起動のときの `mrb_open()` の中)。gem の並びは `gem_funcs[]` の順
- **数の出し方**: 各点で「estalloc の使用量 − メソッドの表の余り − ページの量 + 生きているオブジェクトの数 × 40」を取り、
  前の点との差をその gem の費用とした
  - メソッドの表の余り: mruby は表を 8→16→32 と倍に伸ばし、Family mruby は `mrb_open()` の最後に余りを詰める
    (trim_method_tables)。途中の点では詰める前なので、詰めた後の量に直した
  - ページ: 1 ページ 40,992 B の段差を外し、オブジェクトは 1 個 40 B で数えた。gem ごとの比べがページの境目に左右されないように
- C の分と mrblib の分の境目は目安。C の初期化の後の点は、その gem の初期化が終わる前 (GC の arena が戻る前) なので、
  C の初期化が作った一時のオブジェクトが C の分に入り、mrblib の分から引かれることがある (picoruby-require の負の値)。
  mrblib の動的なシンボル (`*_proc_init_syms`) は C の分に入る。計 (C + mrblib) は確か
- C の分の「-」は C の初期化の関数が無い gem、mrblib の分の「-」は mrblib の無い gem

| gem | 計 | C の分 | mrblib の分 | オブジェクト (個) | うちオブジェクトの枠 | うち malloc の分 |
|---|---:|---:|---:|---:|---:|---:|
| picoruby-fmrb-app | 59800 | 9320 | 50480 | 729 | 29160 | 30640 |
| picoruby-asterism | 54168 | - | 54168 | 764 | 30560 | 23608 |
| picoruby-fmrb-midi | 40048 | 3704 | 36344 | 428 | 17120 | 22928 |
| picoruby-net-http | 20440 | - | 20440 | 231 | 9240 | 11200 |
| picoruby-fmrb-picorabbit | 19784 | - | 19784 | 279 | 11160 | 8624 |
| picoruby-fmrb-asterism | 13552 | - | 13552 | 191 | 7640 | 5912 |
| picoruby-json | 12392 | - | 12392 | 169 | 6760 | 5632 |
| picoruby-asterism-zenoh | 12072 | 6176 | 5896 | 129 | 5160 | 6912 |
| picoruby-fmrb-const | 8272 | 8192 | 80 | 20 | 800 | 7472 |
| picoruby-socket | 8168 | 3320 | 4848 | 92 | 3680 | 4488 |
| picoruby-net-websocket | 7504 | - | 7504 | 95 | 3800 | 3704 |
| picoruby-fmrb-filesystem | 7280 | 5600 | 1680 | 36 | 1440 | 5840 |
| picoruby-midi | 6648 | - | 6648 | 50 | 2000 | 4648 |
| picoruby-machine | 5872 | 2376 | 3496 | 50 | 2000 | 3872 |
| picoruby-fmrb-kernel | 5288 | 3568 | 1720 | 28 | 1120 | 4168 |
| picoruby-mbedtls | 5160 | 4112 | 1048 | 47 | 1880 | 3280 |
| picoruby-fmrb-fft | 4448 | 912 | 3536 | 49 | 1960 | 2488 |
| picoruby-uri | 3280 | - | 3280 | 42 | 1680 | 1600 |
| picoruby-fmrb-raycast | 3120 | 664 | 2456 | 38 | 1520 | 1600 |
| mruby-task | 2856 | 2440 | 416 | 18 | 720 | 2136 |
| mruby-enumerator | 2640 | - | 2640 | 39 | 1560 | 1080 |
| picoruby-env | 2480 | 400 | 2080 | 37 | 1480 | 1000 |
| picoruby-fmrb-editor-core | 2352 | 1976 | 376 | 10 | 400 | 1952 |
| picoruby-midi-mml | 2304 | - | 2304 | 34 | 1360 | 944 |
| picoruby-yaml | 2160 | - | 2160 | 34 | 1360 | 800 |
| mruby-enum-ext | 2072 | 32 | 2040 | 37 | 1480 | 592 |
| mruby-dir | 2032 | 672 | 1360 | 26 | 1040 | 992 |
| picoruby-fmrb-spinel-hello | 1904 | 624 | 1280 | 19 | 760 | 1144 |
| picoruby-fmrb-debug | 1880 | 1304 | 576 | 12 | 480 | 1400 |
| mruby-math | 1664 | 1664 | - | 6 | 240 | 1424 |
| picoruby-require | 1648 | 5256 | -3608 | 23 | 920 | 728 |
| mruby-array-ext | 1640 | 112 | 1528 | 27 | 1080 | 560 |
| mruby-enum-lazy | 1576 | - | 1576 | 26 | 1040 | 536 |
| mruby-hash-ext | 1520 | 136 | 1384 | 25 | 1000 | 520 |
| mruby-kernel-ext | 1424 | 1424 | - | 8 | 320 | 1104 |
| mruby-binding | 1208 | 1208 | - | 8 | 320 | 888 |
| picoruby-fmrb-log | 1096 | 1096 | 0 | 3 | 120 | 976 |
| picoruby-sandbox | 1040 | 592 | 448 | 10 | 400 | 640 |
| mruby-numeric-ext | 1008 | 368 | 640 | 12 | 480 | 528 |
| picoruby-fmrb-bmp332 | 1000 | 624 | 376 | 10 | 400 | 600 |
| picoruby-fmrb-io | 888 | 456 | 432 | 10 | 400 | 488 |
| mruby-struct | 840 | 400 | 440 | 10 | 400 | 440 |
| mruby-fiber | 824 | 824 | - | 4 | 160 | 664 |
| picoruby-fmrb-msgpack | 728 | 576 | 152 | 6 | 240 | 488 |
| mruby-data | 728 | 576 | 152 | 5 | 200 | 528 |
| mruby-catch | 696 | 64 | 632 | 8 | 320 | 376 |
| mruby-string-ext | 696 | 152 | 544 | 10 | 400 | 296 |
| picoruby-rng | 656 | 464 | 192 | 7 | 280 | 376 |
| picoruby-base64 | 576 | 424 | 152 | 5 | 200 | 376 |
| mruby-time | 536 | 536 | - | 3 | 120 | 416 |
| picoruby-crc | 496 | 496 | - | 3 | 120 | 376 |
| mruby-random | 480 | 480 | - | 1 | 40 | 440 |
| picoruby-syntax-highlight | 472 | 472 | - | 3 | 120 | 352 |
| mruby-objectspace | 464 | 464 | - | 3 | 120 | 344 |
| mruby-object-ext | 360 | 152 | 208 | 4 | 160 | 200 |
| mruby-metaprog | 264 | 264 | - | 0 | 0 | 264 |
| picoruby-fmrb-core-ext | 216 | 216 | - | 0 | 0 | 216 |
| mruby-sprintf | 160 | 64 | 96 | 2 | 80 | 80 |
| picoruby-mruby | 96 | 0 | 96 | 2 | 80 | 16 |
| mruby-eval | 96 | 96 | - | 0 | 0 | 96 |
| mruby-compar-ext | 96 | - | 96 | 2 | 80 | 16 |
| mruby-pack | 48 | 48 | - | 0 | 0 | 48 |
| mruby-random-urandom | 16 | 16 | - | 0 | 0 | 16 |
| picoruby-fmrb-area512 | 16 | 16 | - | 0 | 0 | 16 |
| mruby-compiler | 0 | 0 | - | 0 | 0 | 0 |
| mruby-checkpoint | 0 | 0 | - | 0 | 0 | 0 |
| picoruby-random | 0 | 0 | - | 0 | 0 | 0 |
| mruby-error | 0 | 0 | - | 0 | 0 | 0 |
| picoruby-ti | 0 | 0 | - | 0 | 0 | 0 |
| (合計) | 345248 | | | 3979 | 159160 | 186088 |

(バイト。並びは計の大きい順)

- 計の合計 345,248 B のうち、オブジェクトの枠が 159,160 B (3,979 個)、malloc の分 (メソッドの表・定数と ivar の表・
  シンボルの表ほか) が 186,088 B
- 0 の gem (mruby-compiler・mruby-error・picoruby-random・picoruby-ti・mruby-checkpoint) は、初期化が VM に何も残さない

## 3. 最小のアプリ (L1 hello) の内訳

- ビルド: 2 と同じ (計装あり)。最後の行の合計だけは計装なしの a06d337b
- 「詰めた後」は、各点の estalloc の使用量からメソッドの表の余りを引いたもの (`mrb_open()` の最後に詰める量)

| 部分 | VM の量 (B) | 中身 |
|---|---:|---|
| VM 本体 (`mrb_open()` の core、gem の前) | 85,968 | 88,784 − 表の余り 2,816。オブジェクトのページ 1 枚 (40,992) を含む。生きているオブジェクト 200 個 |
| gem 69 個の初期化 | 350,056 | 詰めた後 436,024 (使用量 465,336 − 表の余り 29,312) − 85,968。ページ 4 枚の増え (163,968) を含む。gem ごとの計 (2 の表) の合計 345,248 との差 4,808 は、ページとオブジェクトの数え方の差 |
| アプリ自身 (コンパイル後に残るもの・アプリのオブジェクト・Window) | 15,304 | 計装ありの合計 451,328 − 436,024 |
| 合計 (計装あり) | 451,328 | |
| **合計 (計装なし、a06d337b)** | **450,720** | 計装の GC が起動の途中の空きの並びを変えた分 (608) だけ違う |

計装なしの L1 hello の VM (`ObjectSpace.count_objects`、GC の後):

| | 値 |
|---|---:|
| オブジェクトのページ | 5 枚 (5,120 枠) = 204,960 B |
| 生きているオブジェクト | 4,251 個 (うち RProc 2,573・REnv 379・String 477・Class 239・Module 64) |
| オブジェクト以外 (malloc) | 245,760 B |

## 4. 遅らせる候補と、最小のアプリでの見込み

- 候補ごとの値は 2 の表から。「malloc の分」はページに関係なく減る。オブジェクトの分はページの枚数が減ったときだけ減る
  (L1 hello は 4,251 個で 5 ページ。4,096 個以下で 4 ページ、3,072 個以下で 3 ページ、2,048 個以下で 2 ページ)

| まとまり | gem | 計 (B) | うち malloc の分 | オブジェクト (個) |
|---|---|---:|---:|---:|
| Asterism | picoruby-asterism-zenoh・picoruby-asterism・picoruby-fmrb-asterism | 79,792 | 36,432 | 1,084 |
| MIDI | picoruby-midi・picoruby-midi-mml・picoruby-fmrb-midi | 49,000 | 28,520 | 512 |
| ネット | picoruby-mbedtls・picoruby-socket・picoruby-uri・picoruby-net-http・picoruby-net-websocket | 44,552 | 24,272 | 507 |
| PicoRabbit | picoruby-fmrb-picorabbit | 19,784 | 8,624 | 279 |
| JSON | picoruby-json | 12,392 | 5,632 | 169 |
| Spinel の核の Ruby 側 | picoruby-fmrb-fft・picoruby-fmrb-raycast・picoruby-fmrb-spinel-hello | 9,472 | 5,232 | 106 |
| **6 つの合計** (16 gem) | | **214,992** | **108,712** | **2,657** |

### 見込みと、確かめ

- 見込み: 16 gem を遅らせると、L1 hello の生きているオブジェクトは 4,251 → 1,594 個で、ページは 5 → 2 枚 (−122,976 B)。
  malloc の分 −108,712 B と合わせて **−231,688 B**
- 確かめ: a06d337b に、16 gem を `lazy_init` にする一時の設定 (lib/upstream/family_mruby_native.rb の末尾、コミットしていない)
  を足して `rake clean` から作り、同じ測り方で測った。const_missing の仕組みは無いので、これらを使うアプリは動かない。
  使わないアプリだけの値 (MML は起動できなかった)

| アプリ | 遅らせなし (a06d337b) | 16 gem を遅らせた一時のビルド | 差 |
|---|---:|---:|---:|
| L1 hello | 450,720 | 218,352 | **−232,368 (−51.6%)** |
| Kamon | 486,720 | 253,720 | −233,000 |
| system_desktop (mruby、起動の直後) | 947,200 | 716,720 | −230,480 |

- 見込みとの差は 680 B (0.3%)。L1 hello のページは 2 枚 (2,048 枠、生きているもの 1,594 個) になった
- system_desktop は Asterism を使うので、遅らせる仕組み (L2) では、使い始めた時点でその分が戻る
