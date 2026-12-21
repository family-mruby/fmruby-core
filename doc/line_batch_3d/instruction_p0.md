# P0 の指示書: 線の重さの内訳、esp-dsp、画面の消去、GfxBlock、on_update の上乗せ

## 前提

- 計画は plan.md。依頼は family-mruby-apps の dev/games の `apps/vector_wing/doc/core_request_wire3d.md` (読むだけ。
  apps のリポジトリには書かない)。主の的は ESP32-P4 (P4-Nano)
- この段は「確かめと測り」。L1 以降の形を決めるための数と事実を出す。本体の機能は入れない

## やること

1. **`draw_line` 1 本の重さの内訳** (P4-Nano): Ruby からの呼び出し、`gfx_cmd_t` の組み立て、流れの制御のセマフォ、
   host のキュー、描画側 (display_local、コア 1) で引く所、の時間を分けて測る。測るための小さな試験のアプリ
   (flash/app/test/) と、要るなら一時的な計装 (コミットしないか、既定で無効の形)。N 本を 1 フレームで描く場合の
   アプリ側 (コア 0) の時間と、描画側の時間の両方
2. **esp-dsp**: ESP-IDF の component manager か写しで esp-dsp を P4 のビルドに入れ (試しは手元だけでよい)、
   `dspm_mult_s16` (と比べに `dspm_mult_f32`、素の C のループ) で 4x4 × N 点 (N = 100・1000) の時間を P4-Nano で測る。
   普通の C の版 (ansi) を、ブラウザ版 (emscripten) と Linux 版・sim でビルドできるかを確かめる (できるなら、どのファイルを
   どう取り込むか)。ライセンス (Apache-2.0) と大きさ (flash の増え) も
3. **画面の消去**: 毎フレームの clear が今どう行われているか (P4 の display_local、`display_backend_ppa.cpp` の周り)。
   PPA の塗り (fill) や 2D-DMA で置き換えられるか、どれだけ速くなりそうかを読みと小さな測りで
4. **GfxBlock** (`fmrb_gfx_define_prog` / exec_prog、描画側の小さなプログラムの仕組み): 線の一括描きや 3D の投影の代わりに
   なるか、何が足りないかを読んで判断する
5. **`on_update` の待ちの上乗せ**: 返した待ち (例 23 ms) に約 10 ms 上乗せされる (P4-Nano、依頼書)。原因を読みと測りで
   決める (FreeRTOS の刻みへの切り上げか、ほかか)。memory にある「ESP32 の delay_ms が約 1/10 しか待たない見込み」の件と
   同じ根かも見る。直しは入れない (刻みを変えるのは影響が大きいので、案と影響を report に)

## 出すもの

- report/p0.md: 各項目の数と判断、L1 の命令の形の案 (1 通 176 バイトを超える線の渡し方を含む)、L2 で esp-dsp を
  使うか (使うなら取り込み方)、上限の数の案 (機種ごと)、on_update の原因と直し方の案
- 試験のアプリと道具は fmruby-core にコミットしてよい (app/test は storage に入らない)。esp-dsp の取り込みはコミットしない

## 実機

- P4-Nano: USB ホスト PC (ssh 別名 gmktec) に local で挿してある (busid と IP は親が渡す)。今は電源が入っている。
  焼くのは rake の CLI (MCP の flash は環境の違いで断る)。/home は残す (app_sync / keep_home)。鍵は消さない。
  終わったら board_power off
- ほかの板には触らない。sim・ブラウザ版・ネイティブ版は使ってよい

## 作業の決まり

- fmruby-core の本体 checkout (develop)。push しない。`rake clean_all` は ESP32 のビルドの選択の守りが求めるときだけ
- コメントは ASCII、PC 固有の値 (IP・ホスト名・busid・手元のパス) をコミットと文書に書かない
- コミットはファイル名を指定し、規約どおり
