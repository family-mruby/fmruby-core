# Y2c の指示: ブラウザ版と ESP32 のビルドを通す

> 状態: 完了 | 更新: 2026-12-08 | report/y2c.md。 ブラウザ版が上がり regress:checkpoint (ブラウザ版の場面込み) が通る、ESP32 の全機種がビルドでき checkpoint の表が作れる、regress:screens が通るまで

計画は plan.md、棚卸しは report/y1.md・y1_b.md・y1_c.md、直前の段は report/y2a.md・y2b.md。
**まず y2a.md と y2b.md の残件 (Y2c に回したもの) を読む**。

## 今の状態

- fmruby-core のブランチ `feature/picoruby-sync` で、picoruby `39c6c132984c`・mruby `f601369b9` に上がっている。
- sim (Retro・Modern)・ネイティブ版が上がり、`rake regress` と `rake regress:checkpoint SIM=1 WEB=0` が通る (Y2a・Y2b)。
- mruby-checkpoint はブランチ `mruby-f601369` の `577c389` (image の版 2、push 済み)。
- ブラウザ版と ESP32 は、新しい版で一度もビルドしていない。

## やること

### ブラウザ版

1. ブラウザ版をビルドする (`rake wasm:*`、手順は doc/wasm と fmruby-core/CLAUDE.md。emsdk は
   `source ~/emsdk/emsdk_env.sh`)。y2a.md の残件: hosted.cmake の dir_hal_features.h と Prism の生成ヘッダの道、
   wasm.rake の allocf.o の扱い。
2. `web_up` で上がり、エディタに 1 打鍵できることを確かめる。
3. `rake regress:checkpoint` を WEB=0 を付けずに流し、ブラウザ版の場面が通ることを確かめる。

### ESP32

4. 全機種をビルドする: NARYAv3 (S3)・TAB5 (P4)・NARYAv4 (P4-Nano)・ATOMS3R・STICKS3。
   `rake clean_all` の後に `FMRB_HW_TARGET=<機種> rake build:esp32`。開発のビルドで足りる。
   y1・y2a の残件:
   - picoruby-machine の `src/machine.c` を CMake が libmruby とは別にコンパイルしている件で、シンボルが二重に
     ならないか (リンクで分かる)
   - picoruby-random の esp32 の port (`ports/esp32/random.c`) を `components/picoruby-esp32/CMakeLists.txt` の
     PICORUBY_SRCS に足す
   - 上流の新しい sleep の API が ESP32 の port で合っているか
   - 時間の区切り (FreeRTOS の tick) と新しい vm.c の確かめの場所の組み合わせを、コードを読んで確かめる
     (実機で動かすのは Y4。読んで分かった不安は report に書く)
5. ESP32 の構成ごとに checkpoint の表を作る (`rake checkpoint:table FMRB_HW_TARGET=<機種>`)。
   表が git に入るものなら更新してコミットする。

### 最後に

6. `rake regress` と `rake regress:screens` (sim・ブラウザ版・ネイティブ版が上がる・エディタに打てる・アプリが
   開いて閉じる) を流す。`regress:size`・`regress:run` は **流さない** (Y4 で基準と比べる)。
   ただし ESP32 のビルドのログに出る大きさ (idf.py の要約) は report に書き写しておく (Y4 の材料)。

## 触ってよい範囲

- fmruby-core の feature/picoruby-sync: lib/upstream、rakelib、components/picoruby-esp32 (CMakeLists.txt)、
  wasm・hosted・native のビルドの道、main と components (新しい版に合わせる所だけ)、doc/picoruby_sync。
- vendor/mruby-checkpoint: ブランチ `mruby-f601369` にコミットしてよい (push はしない)。
- fmruby-graphics-audio・上流の写し (wt/picoruby_sync) は触らない。**実機は使わない** (焼かない。Y4 で行う)。
- sdkconfig と sdkconfig.defaults は編集禁止 (要るなら提案として report に書く)。

## 書くもの

- `doc/picoruby_sync/report/y2c.md`: 直した所ごとの中身、見立てと違った点、撤回した仮説、踏んだ罠、機種ごとの
  ビルドの結果と大きさの要約、regress:checkpoint・regress:screens の結果、残件 (Y3・Y4 へ回すもの)。
- コミットは feature/picoruby-sync に、まとまりごとに。規約は fmruby-core/CLAUDE.md。push はしない。

## 止まる条件

- 利用者から見た動きが変わる直し方を選ぶ必要が出たとき。
- sdkconfig を変えないと通らないとき、fmruby-graphics-audio を変える必要が出たとき。
- ESP32 の内蔵 RAM が足りずにリンクやビルドが通らないとき (減らし方はユーザと決める)。
- sudo・実機・ユーザの操作が要るとき。
止まったら report に状況を書いて返す。

## 作業の場所の注意

- 本体の checkout で直列に行う。sim・ブラウザ版・ネイティブ版の検証はほかと並べない。終わったら sim_down・
  web_down、ネイティブ版のプロセスも止める。
- ESP32 の build/ は機種を変えるたびに clean_all が要る。最後の機種のビルドは残してよい。
