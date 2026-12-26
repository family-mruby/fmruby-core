# Spinel 上流への PR 候補台帳

上流 (matz/spinel) へ送る候補を 1 か所に集める台帳。**作業中に見つけた
上流の不具合・移植の穴はここに行を足す**。旧台帳
`doc/spinel_aot/reports/fork_pr_candidates.md` (2026-07〜08) の未処理分は
下に引き継いだ。旧台帳は経緯の記録として残し、以後は更新しない。

## 書き方の決まり

- 1 候補 1 行。ID は `U-連番` (上流不具合)、`P-連番` (移植・組み込み向け)、
  `F-連番` (機能・設計提案)。一度振った ID は変えない。
- **最小再現**は `repro/<ID>.rb` (必要なら `.c` や手順の `.md`) に置く。
  fmrb のコードに依存しない形にする。無い候補は状態を「候補」から進めない。
- **上流での確認**欄には、再現を確かめた上流 commit を書く。上流は変化が
  速いので、PR を準備する直前にもう一度 HEAD で確かめて更新する。
- 状態の流れ: `候補` → `再現済` (上流 HEAD で再現、repro あり) → `PR 準備`
  (修正ブランチあり、`make test` / `make bench` 通過) → `PR #番号` →
  `取り込み済` / `見送り`。上流で直っていたら `上流で解消 (commit)`。
- 提出は**ユーザの判断**。PR・Issue の作成は、明示の指示があるまでしない。
- 上流の作法 (焦点を絞った小さい PR、自己ホスト一致、`make test` /
  `make bench` 通過、`test/` への回帰テスト、既定の出力を変えない) に
  合わない候補は、見込み欄にその理由を書く。
- サブエージェントは台帳を直接編集せず、report の「PR 候補」節に書く。
  親が検収時にここへ移す (同じファイルを同時に書かないため)。

## 上流不具合 (U)

判定は上流 `01521b1e` (2026-09-26、report/p0.md)。

| ID | 内容 | 最小再現 | 上流での確認 | フォークの修正 | 見込み | 状態 |
|---|---|---|---|---|---|---|
| U-1 | poly レシーバの `Array#delete(int)` が `String#delete` に誤ってディスパッチされる | — | `01521b1e` で CRuby と一致 | 無し | — | 上流で解消 (commit 未特定) |
| U-2 | module/class の `def self.name` が組み込みの `Module#name` に解決される | — | `01521b1e` で一致 | 無し | — | 上流で解消 (`c3d1106b` 付近) |
| U-3 | module 直下の書き換え可能なグローバル配列で `gv_calls undeclared` | — | `01521b1e` で一致 | 無し | — | 上流で解消 (`67449806` が候補) |
| U-4 | 条件式の単項 `!` の下の呼び出しで、前置きの文が式の中に落ちる (`if !f(x)`) | 未 (元の発生条件を捉えられていない) | 未 | 無し | 高 | 候補 |
| U-5 | 戻り値が `:void` の FFI メソッドを末尾で呼ぶとメソッド全体が void 推論 | 未 | 未 (上流の単純な再現は通る) | 無し | 中 | 候補 |
| U-6 | ivar の型が親と子で食い違い、構造体の先頭一致が崩れる。**呼ばれないクラスの中の 1 行で起き、実行時に TypeError** (fmrb の editor でも発生) 。上流の既存テスト `super_attr_mid_redeclare` にも同じ食い違いが隠れていて、pr/U-6 が直す| `repro/U-6.rb` (27 行) | `01521b1e` で再現 (親セッションも再確認) | `ca0709c` + 検査 `622750c` | 高 | **取り込み済** (#5068、上流 `e2ee9e6d`、2026-09-26) |
| U-7 | 埋め込み NUL の扱いの食い違い (`String#*`、poly の `size`) | — | `01521b1e` で一致 | `56394f2d` `a8c3c201` | — | 上流で解消 |
| U-8 | poly のディスパッチ漏れ群 (`byteslice` `index` ほか、旧台帳 B-1) | フォークの test/poly_*.rb | `01521b1e` で 64bit/32bit とも一致 | 複数 | — | 上流で解消 |
| U-9 | インスタンスを作り直すと TU の static が前回の値を指す | — | 対象外 (上流に複数インスタンスが無い)。P1: 上流の ext でも init を再度呼んでもモジュール変数は戻らない (上流の設計どおり) | `c7de66c` | 低 (F-1 とセット) | 候補 |
| U-10 | sprintf / format の書式が GC ルートの要る呼び出しのとき、ルートの文が `const char *` の初期化子の途中に出て C が壊れる。**system_desktop が上流でコンパイルできない原因** | `repro/U-10.rb` | `01521b1e` で再現 (親セッションも再確認) | `8a298cb` + `286de9b` | 高 | **取り込み済** (#5066、上流 `d3be4004`、2026-09-26) |
| U-11 | 大域変数・クラス変数への `+=` の右辺が poly のとき C が壊れる (局所・ivar・定数は通る) | `repro/U-11.rb` | `01521b1e` で再現 | `9474d92` | 高 | **取り込み済** (#5064、上流 `df237e56`、2026-09-26) |
| U-12 | 大域変数に入れた String の破壊的変更 (`<<`、`upcase!`) が黙って失われる (`$g << "ab"` の後も `g`) | `repro/U-12.rb` | `01521b1e` で再現 (親セッションも再確認) | 無し (フォークでも起きる) | 高 | **取り込み済** (#5069、上流 `0b53c2d5`、2026-09-26) |
| U-13 | `SPINEL_WARN_UNRESOLVED` (spinel-doctor の unresolved) が、poly の受け手で `?` 付きのユーザメソッドを呼ぶだけで「unresolved call 'foo?' on poly receiver」と出す。生成 C は正しい (cls_id の分岐でユーザメソッドへ、既定は NoMethodError)。原因: 解析が `?` の名前すべてに組み込みの答え (bool) を `poly_builtin_ty` に記録し、`emit_poly_builtin_default` が既定の腕のために組み込みの腕を試しに生成する。組み込みに無い名前は試しの中で未解決の経路に入って警告を印字し、その試しは捨てられる。`?` の無い `hit(x)` では出ない。誤検知が本物の未解決 (黙って nil になる呼び出し) を埋もれさせるのが問題 | `repro/U-13.rb` (20 行) | `01521b1e` で再現 (HEAD `79094a83` は未確認) | fmrb-ext `6e7b9da4` (ブランチ `fmrb-ext-poly-trial-warning` を早送りで取り込み、push 済、SPINEL_PIN もこれ、2026-11-17): 試しの間の警告を溜め、試しを採ったときだけ出す (3 か所の試し: 文字列の前置きの腕・組み込みの既定の腕・容器の読み)。回帰 `test/warn_unresolved/` (誤検知が消えることと、本物の未解決が残ること)。生成 C は不変。fmrb の doctor の許可から `hit?` `fires_on_press?` `on?` `move` を外した (`move` も同じ試しから出ていた) | 中 (警告だけの小さな修正。doctor の信頼に効く) | 再現済 (フォークに取り込み済、上流 PR は未提出) |
| U-14 | `spinel-doctor` が上流の文書の勧める ext カーネルの形 (`if __FILE__ == $0` の型推論ブロック付き) を必ず behavior の ERR にする。コンパイルした実行ファイルでは `$0` が実行ファイルのパスでブロックが走らない | `repro/U-14.rb` | `01521b1e` で再現 (親セッションも再確認) | 無し | 中 (doctor が ext の形を知ればよい) | **再現済** |
| U-15 | `sp_time_strftime` が `static char out[8192]` を使い、`SP_THREADS` で競合しうる | 未 (読んだだけ) | `01521b1e` | 無し | 中 (未再現) | 候補 |
| U-16 | 値の位置の String 破壊メソッドで、受け手が大域変数・クラス変数だと変更が消える (`x = ($g << "q")`) | 未 (PR1 で確認のみ) | `01521b1e` | 無し | 中 (U-12 の続き) | U-12 に統合済 (`f44d4b06`) |
| U-17 | 大域変数の String の別名が破壊的変更を見ない (`t = $g; $g << "x"`)。直すには共有される可変 String (TY_STRBUF) の解析が大域変数を追う必要があり、設計の変更 | 未 | `01521b1e` | 無し | Issue 向き | 候補。**Issue はユーザの判断で保留** (2026-09-26)。PR 本文でも Issue に触れない |
| U-18 | 定数に入れた String の破壊的変更が消える (`S << "d"`) | 未 | `01521b1e` | 無し | 中 | U-12 に統合済 (`f44d4b06`) |
| U-19 | 値の位置の `replace` に文字列リテラルを渡すと受け手が凍結され、以後の破壊的変更が FrozenError になる (局所変数でも起きる) | `repro/U-19.rb` | `01521b1e` で再現 (親セッションも再確認) | 無し | 高 | **再現済** |
| U-20 | poly の受け手で、値の位置の `<<` の結果が受け手に残らない | 未 | `01521b1e` | 無し | 中 | 候補 |
| U-21 | `sp_String_new_shared` が非バイナリ文字列の長さを strlen で測り、NUL で始まる複製を空文字列にする (fmrb の kernel でクリックが全部 IndexError になった) | 未 (ホストの最小再現は作れていない) | fmrb-next | 無し (fmrb 側は `.b` で回避) | 中 (最小再現が先) | 候補 |
| U-22 | `sp_poly_eq_deep` が `sp_obj_eq_hook` を検査せずに呼び、Xtensa でアドレス 0 への呼び出しになりリンクが止まる | Xtensa のリンク | fmrb-next | fmrb-next `88465f2a` | 中 | 候補 |
| U-23 | 多重インスタンスで、エントリごとの初期化がポインタの枠しか戻さず、整数・小数の枠が前回の値のまま残る (2 回目の起動で古い値) | フォーク側 | fmrb-next | fmrb-next `0b350247` (`SP_TU_NIL_SLOT`) | 対象外 (U-9 と同じくフォークの多重インスタンス) | 記録 |
| U-24 | 壊れた UTF-8 にも ASCII7 の印が付き、`s[i]` の結果が 1 回目と 2 回目で変わりうる | 未 | fmrb-next | 無し | 中 (最小再現が先) | 候補 |
| U-25 | 強制インライン (always_inline) に幅の上限が無く、多くの葉メソッドを呼ぶ関数の C フレームが葉の合計に近づく (fmrb の kernel で 4,192 → 12,448 バイト)。深い呼び出しや Fiber のスタックで溢れる | 未 (方針は report/p2b2.md 10 節) | fmrb-next | fmrb は `--no-inline-hot` で回避 | 中 | 候補 |
| U-26 | `sp_poly_*` の比較経路の C フレームが大きい | 未 | fmrb-next | 無し | 低 | 候補 |
| U-27 | 多重インスタンスで、遅れて確保する TU の領域 (ブロックからの break のスタック、`-"str"` の凍結文字列の表) がインスタンスの開始で戻らず、同じプログラムを開き直すと消えた領域を指す | フォークの `test/multi_ctx/lazy_slots.sh` | 対象外 (上流に複数インスタンスが無い。`303c0ab3` で確認) | fmrb-ext `0bba87dc` | 対象外 (U-9・U-23 と同じくフォークの多重インスタンス。F-1 を出すときに一緒に) | 記録 |
| U-28 | バイナリの String (`.b`、FFI の `:binstr`) で、`index`・開始位置つきの `index`・`rindex`・位置つきの `rindex` が「一致より前の UTF-8 の文字数」を返す。同じ String を `[]` と `length` はバイトで数えるので、返った位置で切り出すとずれる (`"\xE6\x96\x87\xE5\xAD\x97 <<en>> draw".b` で `index("<<en>>")` が 3、CRuby は 7。`s[i + 6, s.length]` が `"en>> draw"`)。fmrb ではエディタの補完・型の表示の要約 (`日本語 <<en>> English`) が、英語設定で日本語の尻尾と印つきで出て、日本語設定で 2 文字で切れていた (doc/ai_coding の A6b の後の確認で発見、2026-11-24) | `repro/U-28.rb` (21 行、CRuby の出力が `.expected`) | 未 (フォーク `fmrb-ext` `6e7b9da4` で再現。上流の HEAD は確かめていない) | fmrb-ext `63da875b`: 受け手がバイナリのとき 4 つともバイトの位置を返す。回帰 `test/string_index_binary_bytes.rb`。UTF-8 の String は今までどおり文字で数える。SPINEL_PIN もこれ (2026-11-24)。fmrb のエディタ側も `byteindex`・`byteslice` に直した (`0c1b0bb0`) | 高 (ランタイムの 4 行の小さな修正、CRuby と食い違う結果が出る) | 再現済 (フォークに取り込み済、上流 PR は未提出。提出の前に上流の HEAD で再現を確かめる) |
| U-29 | 子クラスの `attr_reader` (`attr_accessor`) が親の `def` を上書きしているのに、受け手が多態 (poly) の呼び出しでは振り分けの switch が子クラスにも親の `def` を選ぶ (`comp_poly_candidates` の `pc_build` が `comp_method_in_chain` だけを見て、途中のクラスが宣言した reader を見ない)。受け手の型が決まっている呼び出しは field を読む (既存の `test/attr_override_dispatch.rb` の ChildA) ので、同じ式が受け手の型の分かり方で違う値になる。fmrb では FmrbUI の Scrollbar の `value` が 0 になり、Spinel 版のデスクトップでスクロールバーが効かなかった (2026-12-02) | `repro/U-29.rb` (22 行、CRuby の出力が `.expected`: 5 0 7、フォークは 0 0 7) | 未 (フォーク `fmrb-ext` `63da875b` で再現。上流の HEAD は prism の取得が要り未確認) | fmrb-ext `aaf58f5c`: `comp_method_in_chain` が、def より手前で reader を宣言したクラスで止まる (そのクラスは reader で答える)。回帰 `test/attr_reader_override_poly_dispatch.rb`。`make test` 4056 通過 (残る 1 件 systemcallerror_hierarchy は並列実行で 10 秒を超える既存のもので、単独では通る)。SPINEL_PIN もこれ (2026-12-02) | 高 (CRuby と結果が食い違う。数行の修正と `test/` の回帰 1 本) | 再現済 (フォークに取り込み済、上流 PR は未提出。提出の前に上流の HEAD で再現を確かめる) |
| U-30 | 1 つの式の中で作った 2 つの文字列のうち片方が GC から守られない (`"<#{a}>".include?("<#{b}>")`)。`emit_operands_in_order` が副作用のある引数だけを守り、文字列の埋め込みを数えない。`start_with?` `index` `split` `gsub` `File.join` など広く起き、文字列の Range の両端も別の場所で同じ | `repro/U-30.rb` (`SPINEL_GC_STRESS=1` でほぼ毎回) | `91cf7a35` (2026-12-26) で再現しない。`ea53627f` で再現、次の `a07741ff1` で直っている | 案あり: `9977639b` `4a8e01aa` (`fmrb-ext-gc`)。2026-12-26 に取り込み済み、fmrb の生成した C は一時変数の番号のほか同じ | — | 上流で解消 (`a07741ff1`、2026-10-11) |

メモ (2026-12-02): 文字列リテラルへの `<<` が FrozenError になるのは不具合ではない。上流は
`frozen_string_literal: true` を既定かつ変更不可と決めている (上流 `docs/limitations.md`
「String literals are frozen by default」、共有の可変文字列の仕組みがこの保証に依存)。
コンパイラは「`buf` は凍結リテラルしか持たない」と警告も出す。候補にはしない。mruby と
Spinel で同じに動かすには、可変の文字列を `String.new`・`+"..."`・式展開・`dup` で作る。

## 移植・組み込み向け (P)

| ID | 内容 | 最小再現 | 上流での確認 | フォークの修正 | 見込み | 状態 |
|---|---|---|---|---|---|---|
| P-1 | `sp_time.c` の `__int128` で 32bit がコンパイルできない | — | `01521b1e` で通る | `d9e363e` | — | 上流で解消 (`a635431a`) |
| P-2 | bigint の公開署名の幅の食い違い | — | `01521b1e` で揃った | `1242ad3` | — | 上流で解消 (`6ffca36a`) |
| P-3 | `SP_EXC_STACK_MAX` / `SP_CATCH_STACK_MAX` / `SP_GC_MARK_STACK_MAX` が無条件 `#define` | 不要 (`-D` で再定義) | `01521b1e` で未修正 (親セッションも再確認) | `b8b5a02` `94c2f89` | 高 | **取り込み済** (#5067、上流 `6e409526`、2026-09-26) |
| P-4 | POSIX ヘッダの無条件 include。調査時より 11 件増えた (report/p0.md 分類 5 の表) | newlib 相当でのコンパイル | `01521b1e` で未修正 | `4e33a00` 系 | 高 (上流の `lib/wasi/` の差し替えヘッダ方式に寄せる) | 再現済 |
| P-5 | 32bit の回帰テスト | — | 上流に `-m32` CI レーン | `73a2083` | — | 上流で解消 (`8350fef0` `2d7e8c54`) |
| P-6 | `SP_STACK_SCRATCH_MAX` (スタック上の 4KB/8KB 配列 13 個) | — | `01521b1e` で口無し | `d0f0232` | 中 | 再現済 |
| P-7 | 例外スタック push の高水位の記録 | — | 境界検査はあり (`7cc36f38`)、高水位は無し | `7b1feb7` | 中 | 再現済 |
| P-8 | `SP_TU_BSS` (TU の static の配置属性を差し込む口) | — | `01521b1e` で口無し | `16333bf` | 低め (P-4 に相乗り) | 再現済 |
| P-9 | FFI の `:varargs` が整数を全部 long long で渡し、32bit で `%d` の後がずれて SIGSEGV。上流は該当テストを 32bit から外している | `repro/P-9.sh` + `P-9.rb` (32bit ランタイムが要る) | `01521b1e` で再現 | `53941f6` | 高 (32bit CI がある今は動機が通りやすい) | **取り込み済** (#5065、上流 `dad85886`、2026-09-26) |
| P-10 | slab アロケータ (`d43371a8`) にコンパイル時の切替が無く、`mmap` `munmap` `madvise` と `sys/mman.h` を無条件に参照 | `nm` で参照を見る | `01521b1e` | 無し | 中 (P-4 に同梱。wasi の分岐と同じ形) | 再現済。P2a で `SP_NO_SLAB` を実装 (fmrb-next `93dac1dc`) |
| P-11 | 凍結された文字列リテラルが書き換え可能な `static struct` になり `.data` を食う (kernel 100B→13.4KB、editor 796B→24.6KB、x86-64)。P1 追記: Integer 定数も `SP_INT_NIL` 初期化で .bss から .data に移る (editor で 251 個) | 生成 C の `size -A` | `01521b1e` | 無し | 中。**案: リテラルのハッシュを生成時に計算してヘッダに入れれば `const` (.rodata) にできる** (今は `sp_str_hash_miss` が実行時にヘッダへ書くので .data。P2a 見立て) | **fmrb-next で実装** `fc5870d6` (変換時にハッシュと ASCII7 を計算して const。make test 退行なし) |
| P-12 | 上流を丸ごと `-m32` でビルドすると i386 の libcrypt が要る 。回避: 空の `crypt()` だけの静的ライブラリを `LIBRARY_PATH` で渡すと sudo 無しで 32bit のコーパスが回る (PR1)| 手順のみ | `01521b1e` | 無し | 低 | 候補 |
| P-13 | 64bit の値を使うのに `# spinel: int64` の印が無い試験 (`bigint_if_value_temp` `block_given_else_arm_overflow_modes` `file_utime_nanoseconds` ほか)。32bit で答えが違う | `make test-corpus CC='cc -m32'` | `01521b1e` | fmrb-next `b259d0a3` で skip 表を整理 | 高 (印を足すだけ) | 候補 |
| P-14 | `GC.start` (`sp_gc_collect_request`) と `sp_Thread_pass` が `sp_sched.c` にあり、スケジューラを外すとリンクできない | ポート構成のリンク | `01521b1e` | fmrb-next `f9cc21ef` (sp_nosched.c) | 低-中 | 候補 |
| P-15 | 生成 TU の init が `sp_stack_guard_init` (SIGSEGV の代替スタック 64KB) を無条件に呼び、ライブラリとして組み込むホストのシグナル処理を入れ替える | 生成 C の `sp_tu_init` | `01521b1e` | 無し | 中 (ext の init でも同じ) | 候補 |
| P-16 | `sp_str_shape[8192]` (64KB) と `sp_alloc_stats` (256KB) が常に .bss に載る (組み込み・wasm では丸ごと載る) | `size -A lib/libspinel_rt.a` | `01521b1e` | 無し | 低 (口を足す提案) | 候補 |
| P-17 | ESP-IDF の newlib でコンパイル・リンクできない 7 点 (`poll.h`、`__freadahead`、AF_UNIX / PF_UNIX、getline、getpriority、WCOREDUMP、signal) | ESP32 ビルド | fmrb-next | fmrb-next `88465f2a` | 中 (P-4 と同じ流儀で) | 候補 |
| P-18 | ランタイムの .bss の表 (`sp_hdr_char_cache` 16KB、`sp_slab_wk`) と生成プログラムの `sp_bt_buf` の置き場所を選べない (`SP_TU_BSS` が効かない) | `size -A` | fmrb-next | 無し | 低 (P-8 に相乗り) | 候補 |
| P-19 | 1 バイト文字列の表 (`sp_hdr_char_cache` / `sp_char_cache`) を実行時に埋めているが、内容は定数なので const にできる | `size -A` | fmrb-next | fmrb-next `0b350247` | 中 | 候補 |
| P-20 | `SP_NO_SLAB` で `sp_slab_on` / `sp_slab_owns` を定数にし、slab の表と原子操作の補助を外す | ポート構成 | fmrb-next | fmrb-next `0b350247` | 中 (P-10 と同梱) | 候補 |
| P-21 | execinfo が無い対象でも `sp_bt_buf` を複数枠持つ | `size -A` | fmrb-next | fmrb-next `0b350247` | 低 | 候補 |
| P-22 | ランタイムの冷たい表 (GC の段階の計数・報告用の作業領域) の置き場所を選ぶ口 (`SP_RT_COLD`) | `size -A` | fmrb-next | fmrb-next `0b350247` | 低 (P-8 に相乗り) | 候補 |
| P-23 | 組み込みの構成で `atexit` を使う | map | fmrb-next | 無し | 低 | 候補 |

## 機能・設計提案 (F)

| ID | 内容 | 上流での確認 | 見込み | 状態 |
|---|---|---|---|---|
| F-1 | 複数ランタイムの同居 (`sp_ctx`、アロケータと I/O の差し替え口)。最小の `sp_runtime_create(config)` から | 差し替え口は無し。ランタイムの大域状態は 109→377 シンボルに増加 | 低。Issue で設計相談から | 候補 |
| F-2 | ext の変換結果を複数リンクしたときのシンボル重複 (40 個) を分離する | `01521b1e` で同じ 40 個 | 中。2 gem で再現して Issue | 再現済。P3a: 多重インスタンスの構成では 40 個のうち 36 個は重ならず、残る 4 個のフックを static にして解消 (fmrb-ext `36cab1d8`) |
| F-3 | `:binstr` の長さを汎用の口で返す | 未 | ext 移行で不要になる見込み | 候補 |
| F-4 | `Exception#backtrace` / `caller` を `--line-map` から埋める | 未 | 中 | 候補 |
| F-5 | `Integer#chr`、`hash[k] \|\|= v`、`ffi_buffer` のバイト単位読み、bundled `set.rb` の `Set#&` | 未 | 項目ごとに判断 | 候補 |
| F-6 | GC ヘッダ (`sp_gc_hdr`) の縮小 | 未 (上流は slab を導入済みで前提が変わった) | 大改修 | 候補 |
| F-7 | ext 生成ヘッダの include guard が固定名 `SPINEL_EXT_H` で、2 本の ext ヘッダを 1 つの .c で読めない | `01521b1e` | 中 (F-2 と同じ PR) | 再現済。P3a で init 関数名から付けるよう修正 (fmrb-ext `36cab1d8`) |
| F-8 | 既定の `--int-overflow=raise` で `+ - *` のたびに nil 番兵検査 (`9fa647ef`) が入り、nil になりえない Integer どうしでも省かれない。raycast でフォーク比 15-45% 遅い (ホスト) | `01521b1e` | 低-中 (上流の bench で差を示せるかが先) | 候補 |
| F-9 | ext の String 引数はランタイムの文字列 (`sp_str_from_bytes`) でなければならないが、生成ヘッダにも文書にも書かれていない | `01521b1e` | 低 (文書の追記) | 候補 |
| F-10 | 浮動小数の四則演算ごとに nil 番兵の検査 (`SP_FLOAT_NIL_CK`) が入り、倍精度の計算で 25-30% 遅い (fmrb の FFT)。`--int-overflow` では外れない | fmrb-next | 低-中 (F-8 と同じ性能の提案) | 候補 |
| F-11 | `_try` が例外のクラスを大域の `sp_last_exc_cls` ではなく自分のフレームの枠から読む (状態を .data に残さない) | fmrb-ext | 低-中 | 候補 |
| F-12 | ext の型推論ブロックで `$0` を使うときの扱い (`$0` を TU の .data に置かない) | fmrb-ext | 低 | 候補 |
