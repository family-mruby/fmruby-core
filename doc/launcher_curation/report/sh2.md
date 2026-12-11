# SH2 の報告: シェルの less を、大きいファイルでも途中から読む形にする

> 状態: 完了 | 更新: 2026-12-11 | File に seek・pos・tell を足し、less は行の配列を持たずに 32 行ごとのバイト位置だけを覚えて、ページごとに seek して読む形にした。452 KB の /help/en.md でシェルのプールが尽きなくなり、操作と見え方は前と同じ (小さいファイルの 12 画面が前の less と画素まで一致)

## 1. 結論

- **File**: 自作の gem picoruby-fmrb-filesystem に `seek(offset, whence = IO::SEEK_SET)`・`pos`・`tell` を足した。
  C (ports/esp32/fmrb_filesystem.c) の `_seek`・`_tell` は fmrb_hal_file_seek / fmrb_hal_file_tell を呼ぶだけ。
  Ruby (mrblib/file.rb) の側で `gets` が先読みして持つ分 (`@_lbuf`) を扱う: `pos` は渡した所までの位置、`seek` は
  先読みを捨て、`IO::SEEK_CUR` は渡した所から数える。`IO::SEEK_SET`・`SEEK_CUR`・`SEEK_END` (0・1・2) は
  picoruby-fmrb-io に seek が無く定数も無かったので、filesystem の gem の初期化で IO に置いた (既にあれば置かない)。
- 入るビルド: ports/esp32 の C は ESP32 (components/picoruby-esp32/CMakeLists.txt)・Linux の sim・ネイティブ版と
  ブラウザ版 (hosted/hosted.cmake) で同じものがコンパイルされるので、4 つとも同じ名前で入る。sim (Retro・Modern) で
  動かして確かめた。ネイティブ版・ブラウザ版は `rake regress:screens` の中でビルドが通り上がったが、seek は動かしていない。
  ESP32 はビルドしていない (7 章)。
- **Spinel のホストの File** は元から `seek`・`tell`・`pos` を持つ (spinel_rt/sp_io.c の sp_File_seek / sp_File_tell。
  fmrb_spinel_host.c が io_seek / io_tell を同じ HAL へつないでいる)。足すものは無かった。
- **less**: 開くときに 1 回だけファイルを先頭から末尾まで読み、画面幅で折った行 (以下「行」) の数を数えながら、
  32 行ごとの行の頭のバイト位置を配列 (`@less_index`) に覚える。ページを描くときは、見る行に近い位置へ seek して
  そこから読み、最大 31 行を読み飛ばして画面の行数だけ文字列にする。持つのは位置の表と、4 KB の片と、画面 1 枚の行だけ。
- 結果 (sim): en.md・ja.md を less で開いて先頭・末尾・前へ・後へが動き、終わった後の `pwd` に応える。シェルの
  プールは less の間も 0.65〜0.77 MB に留まる (前は en.md で 1.39 MB まで埋まり、less の画面も出ずにシェルが応えなくなった)。

## 2. File#seek・pos・tell

| | 中身 |
|---|---|
| C `_seek(offset, whence)` | 閉じていれば RuntimeError "closed stream"。whence が 0・1・2 以外は ArgumentError。HAL が失敗すれば RuntimeError "failed to seek"。0 を返す。offset が 32 ビットを超えると ArgumentError (mrb_int が 64 ビットのときだけ調べる) |
| C `_tell` | fmrb_hal_file_tell の値。失敗は RuntimeError |
| Ruby `seek` | `@_lbuf` があれば捨てる (SEEK_CUR なら先読みの残りの分だけ offset を戻す)。`_seek` を呼ぶ |
| Ruby `pos` / `tell` | `_tell` から先読みの残りを引く |

- sig: sig/fmrb_file.rbs に `seek`・`pos`・`tell` (1 行目は 111 バイト以内)、クラスの説明の「無いもの」から seek を外し
  rewind を足した (rewind は無い)。sig/io.rbs に `SEEK_SET`・`SEEK_CUR`・`SEEK_END` と、File に seek・pos がある旨。
  `rake clean` してからビルドした。
- ホストの試験: test/file_helpers/run.rb に seek・pos・tell を CRuby の File と比べる 1 件を足した (read・gets の後の
  pos、SEEK_CUR・SEEK_END、gets の途中での seek)。C の半分はホストの IO#seek / IO#pos で代える (read と同じ扱い)。
  `file_helpers: 180/180 passed`。

## 3. less の作り

- 行の切り方は前と同じ: 1 つの論理行 ("\n" まで) を文字数で画面幅 (`@max_chars`、開いた時の値) ごとに切る。空の行は
  空の行 1 つ。ちょうど幅で終わる行の後に空の行は付かない。CR は行に残る。最後の改行の後には行を足さない。
  空のファイルは 0 行で、ステータスは `(empty)`。
- 読み方 (`less_walk`): 4 KB ずつ読み、改行が見つかった行は丸ごと処理する。改行がまだ来ない長い行は、手元に
  「幅 × 4 バイト」より多く溜まったら 1 行ずつ `[0, 幅]` で切り出す (1 文字は 4 バイトまでなので、切る所が UTF-8 の
  途中にならず、行全体から切ったときと同じ行になる)。手元に溜まるのは 4 KB の片と 1 行ぶんまで。
- 位置の表: 32 行ごとの行の頭のバイト位置。行の途中 (長い行の折り返しの 2 行目以降) から始まる位置も入る。そこから
  読み始めても切り方は同じ (幅ごとの切れ目が揃い、表に入る途中の位置の後には必ず 1 文字以上残っている)。
- 表の大きさ (幅 47 文字、Retro と、Modern の既定の大きさのシェル):

  | ファイル | 大きさ | 行数 | 表の数 | 表のバイト (sim の 64 ビットで 8 B/個) |
  |---|---|---|---|---|
  | /help/en.md | 452,900 B | 25,969 | 812 | 約 6.5 KB |
  | /help/ja.md | 488,234 B | 23,951 | 749 | 約 6 KB |

  ESP32 (32 ビット) の値は小さいので、これ以下。
- 操作は前と同じ: q/ESC、Space/PgDn、b/PgUp、j/Down、k/Up、g、G、? (検索・行への移動は前から無い)。G は開いたときに
  数えた行数で末尾へ行く。前へ戻る・PageUp も同じ表から読む。開くときの 1 回の通し読みは sim で ja.md が約 0.36 秒
  (`less` を打ってから同じ打鍵列の `pwd` が届くまで)。
- ファイルは less の間開いたまま (`@less_file`)。q/ESC (`exit_less_mode`) とシェルの終わり (`on_destroy`) で閉じる。
  ページを読むときに例外が出たら、その画面を空にしてログに出す (シェルは止めない)。
- 試験 (CRuby): 前の作り (`read_file_wrapped` + `append_wrapped`) を写したものと、新しい `less_walk` を、空・改行だけ・
  CRLF・幅ちょうどの行・UTF-8 の混じった行・改行の無い 20,000 字・UTF-8 の 9,000 字・en.md の頭 60 KB・ja.md の
  12 種を、幅 5 種 × 読む片の大きさ 3 種 (7・64・4096 B) × 表の間隔 3 種 (1・5・32) で比べ、全行・ページごと・ランダムな
  位置から 7 行のどれも一致した (scratchpad の walk_test.rb。リポジトリには入れていない)。試験のファイルは flash/home/sh2/ (gitignore) に置き、終わったら消した。

## 4. sim の結果

台本: シェルを開く → `less <file>` → 6 秒プールを読む → G → PgUp 2 回 → k → g → Space → PgDn → j → b (この間も
プールを読む) → q → `pwd`。プールは SH1 と同じく debugd の `ps` の FM-Shell の mem_used を 0.3 秒ほどごとに読んだ
(scratchpad の less_peak.sh)。

| | less の前 | 開いた後 | 操作の間の最大 | q の後 | `pwd` |
|---|---|---|---|---|---|
| 直す前 Retro en.md | 743,664 | 1,374,112 (less の画面が出ない) | **1,389,904** | 1,393,312 | 応えない |
| 直した後 Retro en.md | 780,640 | 713,048 | 717,232 | 716,008 | 応える |
| 直した後 Retro ja.md | 716,008 | 671,464 | 730,704 | 740,568 | 応える |
| 直した後 Modern en.md | 548,856 | 652,064 | 671,104 | 667,912 | 応える |
| 直した後 Modern ja.md | 667,912 | 641,048 | 700,328 | 607,832 | 応える |

(B、プールは 1,572,864 B)。直した後の数は GC 前のごみで上下するだけで、ファイルの大きさにはよらない。直す前の行は
同じ sim で less を前の作りに戻して測った。

- 末尾の画面: en.md は Retro で `25956-25969/25969`、ja.md は Modern で G → PgUp 2 回 → k の後 `23909-23922/23951`。
  どちらも CRuby で前の作りを写して出した行と一致 (末尾 14 行を突き合わせた)。
- 小さいファイル (Retro): utf8 (先頭・j 2 回・末尾)、long (改行なし 20,000 字の先頭・末尾・PgUp)、exact (幅ちょうどの行を
  含む。PgDn 2 回・G の後 k・? の help)、crlf、empty、無いファイルの 12 画面を、前の作りのビルドと新しいビルドで撮り、
  メニューバー (時計) を除いて比べて **12 画面とも画素まで同じ**。
- Retro の sim で ja.md の日本語は □ で出る (日本語のフォントが無い構成。前から同じ)。Modern の sim でも同じだった。

## 5. 回帰

- `rake regress`: `host: 45 suites, 45 passed, 0 failed (68.8 s)`、`regress: 368 runs (87 scenes on 6 profiles), 368 passed, 0 failed (1.1 s)`
- `rake regress:screens`: `screens: 39 passed / 0 failed (retro 9/9, modern 9/9, modern-480 4/4, web 5/5, native 7/7, native-keys 5/5; 11.8 min)`。ブラウザ版とネイティブ版もこの中で新しい C を含めてビルドされ、上がった。終わった後に `rake build:linux` を既定 (Retro) で作り直した

## 6. 変えたもの

- lib/gems/picoruby-fmrb-filesystem/ports/esp32/fmrb_filesystem.c: `_seek`・`_tell` と IO::SEEK_*。
- lib/gems/picoruby-fmrb-filesystem/mrblib/file.rb: `seek`・`pos`・`tell`。
- sig/fmrb_file.rbs・sig/io.rbs、test/file_helpers/run.rb。
- main/ruby/default_app/shell/shell_commands.rb: `read_file_wrapped`・`append_wrapped` を消し、`less_walk`・`less_rows`・
  `LESS_STEP` に。`cmd_less` はファイルを開いて表を作る。
- main/ruby/default_app/shell.app.rb: `@less_lines` をやめ、`@less_file`・`@less_index`・`@less_total`・`@less_width`。
  `less_close` を足し、`exit_less_mode` と `on_destroy` で呼ぶ。
- HAL (fmrb_hal_file) と土台 (picoruby-fmrb-app) は触っていない。内蔵 RAM は増えない (C はメソッド 2 つと定数 3 つで、
  静的な領域を持たない)。
- コミット: `7ea89adb feat(filesystem): File#seek, #pos and #tell`、`b836c8bb fix(shell): less reads large files in place instead of holding every row`。

## 7. 残り

- ESP32 はビルドもしていない。ESP32 (Retro 800 KB のプール)・ネイティブ版・ブラウザ版での less と File#seek は動かしていない (同じ C と Ruby だが、
  littlefs の seek の速さと、実機での開くときの通し読みの時間は測っていない)。
- 開くときの通し読みは 1 回だけだが、ファイルの大きさに比例する。ESP32 で 450 KB を読む時間が長ければ、先頭のページを
  先に出して数えるのを後回しにする形があり得る (ステータスの総行数の出方が変わるので、今回はしていない)。
- 表は 32 行ごと。間隔を広げれば表は小さくなり、1 ページ読むときに読み飛ばす行が増える。
- less の間にシェルの窓の大きさが変わっても、折り返しの幅は開いたときのまま (前も同じ)。
- `rewind`・`pos=`・`eof?` は足していない (指示の外)。
