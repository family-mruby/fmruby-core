# S1b の報告: _spin の直し (S1) の影響の確認と、範囲の狭い別案との比べ

> 状態: 完了 | 更新: 2026-12-11 | S1 の前後を sim で同じ操作で比べ、不具合になる動きの違いは見つからなかった。違いは 1 つだけで、S1 の前のビルドと後のビルドの間ではアプリを運べない (checkpoint の gem が理由つきで断り、アプリは元の端末で続く。仕組みどおり)。別案 B: 増えは上流の多くの変更に散っていて 1 つの局所ではないが、vm.c の `MRB_FLATTEN` を外せば `mrb_vm_exec` は 3,728 → 2,688 B (追従の前と同じ大きさ) に戻る

## 1. 結論

- **不具合になる動きの違いは見つからなかった** (2 章の表。止まる条件には当たっていない)。
- 違いが 1 つ: **S1 の前のビルドと後のビルドの間でアプリを運ぶ (checkpoint) と断られる** (3.1)。イメージには走っている
  main_loop のフレームが乗り、S1 で main_loop のコードが変わったため。gem が「書いた側の mrblib の `FmrbApp#main_loop` の中に
  フレームがあり、このビルドのものとコードが違う」と理由を返して断り、アプリは元の端末で続く。mrblib の main_loop を変えれば
  必ず起きる種類のもので、壊れ方ではない。
- **別案 A** (ランチャーのタブで `gfx_sync_file_raw` を通さない): デスクトップの Ruby (launcher.rb) だけで済む。ただし直るのは
  タブを押した 1 つの経路だけで、S1 の前の土台では on_event の Ruby が始まる所で既に約 13.0 KB (空き約 3.3 KB) なので、
  on_event からファイル・ディレクトリ・設定の保存などの C を呼ぶ経路が全部、空き 1〜2 KB の所に残る (4 章)。
- **別案 B** (`mrb_vm_exec` のフレーム): 1 つの局所ではなかった。上流の 1,327 コミットの間で 10 段ほどに分けて増えた
  (16 B の `mrb_value` の局所・一時値が約 40 個)。flatten は前からあり (前も 2,704 → 1,968 B の差)、増えの原因そのものではないが、
  `MRB_FLATTEN` (`__attribute__((flatten))`、vm.c の呼び出しを全部 `mrb_vm_exec` にインラインする) を空にすると P4 で **3,728 → 2,688 B** (追従の前の 2,704 B と同じ)、.text も 88,084 → 76,556 B。lib/upstream の
  vm.c の差し込み (mruby-core.patch) に 1 行で足せる。VM の速さへの影響は測っていない (5 章)。
- S1 を残すか替えるかの材料は 6 章。

## 2. 影響の確認 (sim)

S1 の前 (`d8d4f042^` の app.c・fmrb-app.rb に一時に戻して `rake clean` から作り直したもの) と後 (y8/patchify の HEAD) を、
同じ台本で動かした。Retro (NARYAv3、デスクトップは Spinel) と Modern (TAB5、デスクトップは mruby、サービスのホストあり)。
試験のアプリは一時に flash/home/s1b/ (gitignore) に置き、終わったら消した。

| 項目 | S1 の前 | S1 の後 | 違い |
|---|---|---|---|
| `rake regress:live` (Modern、17 場面) | 流していない | 17 passed / 0 failed (2.6 分) | - |
| on_event の中の `require` (小さいファイル) | 0 ms で読めた | 0 ms で読めた | なし |
| on_control (topic_data) の中の `require` (2 回) | 0 ms で読めた (止まらない) | 0 ms で読めた (止まらない) | なし |
| Shell の `svc enable hourly_chime` (サービスのホストの on_control) | 遅らせた読み込みで started・enabled | 同じ | なし (後回しは変えていない) |
| `request_early_update` (on_update は 2,000 ms を返す) | 0 ms 後に on_update | 0 ms 後に on_update | なし |
| on_event で 300 ms 回り続ける間に、同じ VM の別の Task (Task.pass で回る) が進んだ歩数 | 0 | 0 | なし |
| 時報 (hourly_chime: on_event で鳴らし wake_in(200) で止める。Modern) | 鳴った窓 12 (20 ms 窓、約 240 ms) | 鳴った窓 11 (約 220 ms) | なし (30 秒鳴り続けない) |
| マウスの移動 300 回の注入 (mruby のアプリの Window の上) で on_event に届いた数 | 1 回あたり 10 (6 回とも) | 1 回あたり 10〜11 (6 回とも) | なし (カーネルがまとめる) |
| 同じ注入の間のコアのプロセスの CPU (10 ms 単位、4 秒) | 12〜13 | 14〜17 | 誤差の範囲 (何もしない 4 秒で 14) |
| マウスの移動 300 回 × 5 (mruby のデスクトップの上、Modern) の CPU (4 秒) | 11〜13 (何もしない 4 秒で 14) | 7〜8 (何もしない 4 秒で 9) | なし (どちらも何もしない時と同じ) |
| Shell: 60 文字を一度に打つ | 全部届いて 1 つのコマンドになった | 同じ | なし |
| Shell: `run` で終わらないスクリプト (puts を回す) の長い出力 | 出続ける | 同じ | なし |
| Shell: その最中の Ctrl+C (Ctrl を押してから c) | **止まらない** (Retro) | **止まらない** (Modern) | なし (前から) |
| Shell: `cat /help/en.md` (452 KB) | **Shell が応えなくなる** (プールが 1,470,584 / 1,572,864 B) | 同じ | なし (前から) |

- sim には `hid_lat` と周期ダンプ (`fmrb_task:`) が出ないので、CPU はコンテナの中のプロセスの utime+stime で見た。注入した
  移動はカーネルが 1 回の注入あたり 10 前後にまとめるので、アプリの側の負荷はほとんど変わらない。
- `cat` の 452 KB と Ctrl+C が効かない件は S1 の前から同じで、S1 とは関係ない (7 章の残り)。

## 3. checkpoint

### 3.1 ビルドをまたぐ

- 流し方: ネイティブ版を S1 の後で作り (3.2 と同じもの)、app.c と fmrb-app.rb を S1 の前に戻して `rake clean` してから
  `STALE_OK=1 rake regress:checkpoint WEB=0 ONLY=standard SIM=modern NO_BUILD=1` (Modern の sim が S1 の前、ネイティブ版が後)。
- 結果: ネイティブ版の場面 (同じビルドどうし) は全部通り、sim の場面の to native (カウンタを sim からネイティブ版へ) で落ちた
  (道具は最初に落ちた場面で系列を止めるので、その先の to sim・window などは流れていない)。答え:
  `status: stayed`、`reason: cannot restore /tmp/ckpt_counter.ckpt: restore failed: a frame is inside 'M:FmrbApp#main_loop' of
  the writer's mrblib, and this build has another version of that method`、`here: continued`。
- 読み: mruby-checkpoint は、フレームが走っている mrblib のメソッドの irep をイメージに入れ、着いた側の mrblib と中身が違えば
  その irep のフレームを持つイメージを断る (checkpoint_restore.c の「the writer's mrblib run from the image」、`GK_PERM_BODY`)。
  S1 で main_loop の命令列が変わった (`_spin` → `_spin_wait`) ので、どちら向きでも断られる見込み (逆向きは流れていない)。
  初めは「運ばれた古い main_loop が新しい `_spin` を呼んでコールバックを捨てる」と読んだが、gem がその手前で断るので起きない。
- 影響: S1 を含むファームと含まないファームの端末の間では、アプリを Asterism で移せない (断られて元で続く)。同じファームどうしは
  移せる。fmrb-app.rb の main_loop を変えるたびに同じことが起きる (S1 に限らない)。

### 3.2 同じビルド

`rake regress:checkpoint WEB=0 ONLY=standard SIM=modern` (S1 の後、ネイティブ版と Modern の sim) は全部通った (6.6 分。restart・wait・
window・self・shell・move・window move・asterism の各場面と、sim restart・sim hold・sim window・to native・to sim・window・wide・
full・calls・requires)。

読み: イメージを書くのは、checkpoint の message を受けた `_spin` が `@_spin_break` で待ちを終えて nil を返した直後の命令の境目
(`_spin_wait` の `while m` の所) だけ。そこでは m が nil なので、続けた後は `_spin_wait` を抜けて main_loop に戻り、次の
`_spin_wait(timeout)` が `@_spin_until_tick`・`@_spin_until_us` を書き直す。よって運んだ先で古い期限 (書いた端末の tick) を
`_spin(-1)` で使うことは無い。`@_spin_arg`・`@_spin_until_*` はアプリの ivar としてイメージに乗るが、害は無い。

## 4. 別案 A: タブを押した時の `gfx_sync_file_raw`

- 経路: タブ (`lnc_select_tab`) → `draw_foreground` → `draw_launcher_cells` → `ensure_icon_sprites_range` → まだ作っていない
  アイコンだけ `build_icon_sprite_image` → `File.exist?` (PNG を探す) → `@gfx.sync_file` → C の `fmrb_kernel_sync_file` →
  `calc_file_crc32` (256 B の局所の buffer で全部読む) → graphics 側に STATUS を聞き、大きさと CRC が同じなら送らない。
- CRC を取る理由: アイコンを直した時に graphics 側の写しを入れ替えるため (launcher.rb のコメント。存在だけを見ると古い絵が残る)。
  1 つのアイコンの SpriteImage は `@icon_sprite_images` に覚えるので、同じアイコンでは 2 回目から通らない。タブを初めて開いた時・
  読み直しで新しいアイコンが出た時だけ。
- Ruby だけで済む直し方 (どれも launcher.rb の中):
  1. `draw_launcher_cells` では作ってある SpriteImage だけ使い、無いものは控えに積み、on_update (tick_rescan と同じ所) で 1 つずつ
     作って描き直す。on_update は VM が 1 段の所なので、S1 の前の土台でも sync の深さは約 6.3 KB + 2.2 KB で済む。
  2. 起動の走査・読み直しの終わり (rescan_finish、on_update の側) で全部のアイコンを先に作っておく。タブでは作らない。
     起動の時間が延びる (1 つあたり CRC と STATUS の往復)。
  - Spinel のデスクトップも同じ launcher.rb を使うので両方に効く (Spinel はタスクが 24 KB で、もともと困っていない)。
- 効き目の見込み (S1 の前の土台、P4、S1 の 3 章のフレームから): タブの経路の 15,188 B (割り込み込み 15,604 B) のうち、
  `gfx_sync_file_raw` から下の約 2,160 B が on_event の外へ出る。しかし on_event の Ruby は 2 段目の VM の上で走るので、
  入口で既に約 13,030 B (空き約 3,350 B、割り込みの約 400 B を引くと約 2,950 B)。on_event から呼ぶ C (ファイルマネージャーの
  ディレクトリの読み、設定の保存 (littlefs の書き込みは読みより深い)、読み直しでのクラスの作成など) は全部この残りに収まる
  必要がある。L5d の 1,268 B (読み直しを含む操作) のように、タブ以外でも 1〜2 KB まで下がる経路が既にある。範囲は狭いが、
  守れるのはタブの 1 か所だけ。
- S1 の後の土台では、この経路は 1 段の VM の上なので A の効き目は小さい (アイコンを作る所の深さは on_update と同じになる)。

## 5. 別案 B: `mrb_vm_exec` のフレームが増えた原因

### 5.1 調べ方

上流の mruby (追従の前 f56d44ecc → 後 f601369b9、first-parent で 1,327 コミット) の src/ と include/ を取り出し、P4 の構成
(family_mruby_esp32p4.rb と同じ -march・-mabi・定義、mruby の既定の `-O3`) で vm.c だけを `-fstack-usage` でコンパイルした
(ESP-IDF のコンテナの riscv32-esp-elf-gcc 14.2、presym はネイティブ版のビルドのものを借りた)。Family の差し込み
(mruby-core.patch) は当てていない: 当てない上流だけでも 2,704 → 3,728 B が出る (実機の 3,712 B は差し込みと定義の差)。

### 5.2 どこで増えたか

40 コミットごとに測り、増えた所を 1 コミットずつ詰めた。

| first-parent の位置 | 日付 | フレーム (B) | 増えたコミット |
|---|---|---|---|
| 0 (追従の前) | 2026-07-11 | 2,704 | |
| 102〜117 | 2026-08-09 | 2,736 → 2,928 | `vm-getidx0-refresh-regs`・`getidx0-string-branch`、dec5978e9 (OP_ADDILV・OP_SUBILV で演算子を C から呼ぶ、+128) |
| 506 | 2026-08-26 | 2,928 → 3,168 | 990fe5afe (`etc.c: give every NaN an identity of its own`、+240) |
| 699 | 2026-09-06 | 3,264 → **2,656** | a9151d778 (`MRB_FLATTEN` がたまたま `mrb_vm_interrupt` に付いた) |
| 712 | 2026-09-06 | 2,656 → **3,440** | 2a28bb581 (`MRB_FLATTEN` を `mrb_vm_exec` に戻した、+784) |
| 720〜1,327 | 9〜12 月 | 3,440 → 3,728 | 小さい増えが 6 回ほど (+48〜+96) |

- `-fdump-rtl-expand-details` でスタックの区画を数えると、128 区画 2,288 B → 171 区画 2,961 B。増えたのはほとんど 16 B の
  `mrb_value` (MRB_NO_BOXING + MRB_INT64) の一時値と局所 (`exc` が 8 つ、`ret`・`self`・`args`・`splat` など、インラインされた
  関数のもの) で、互いに場所を分け合えていない。1 つの大きな局所ではない。
- インラインを止める (`-fno-inline` 一式) と 1,600 → 2,288 B。`-fconserve-stack`・`-O2`・`-Os`・`-fno-inline-functions` などの
  フラグではほぼ変わらない (3,712〜3,728 B)。
- **`MRB_FLATTEN` を空にする** (vm.c の `#define MRB_FLATTEN __attribute__((flatten))` を `#define MRB_FLATTEN` に):

  | | flatten あり | flatten なし |
  |---|---|---|
  | 追従の前 | 2,704 B | 1,968 B |
  | 追従の後 | 3,728 B | **2,688 B** |
  | 追従の後の vm.o の .text | 88,084 B | 76,556 B |

### 5.3 lib/upstream の差し込みで戻せるか

- 1 つ 1 つの局所を戻すのは現実的でない (10 段、数十の `mrb_value`)。
- `MRB_FLATTEN` を外すのは mruby-core.patch に 1 行足せば済む (vm.c の定義は無条件の `#define` なので、cc の定義では上書きできない)。
  flatten は上流が速さのために付けているので、外すと VM が遅くなるかもしれない。命令数で測る必要がある (測っていない。
  memory の「VM の速さは命令数で比べる」)。内蔵 RAM は増えない (コードは flash、.text は 11.5 KB 減る)。
- 効き目の見込み (1 段あたり −1,040 B):
  - S1 の前の土台 (VM 2 段): タブの経路 15,604 → 約 13,520 B、空き約 2.9 KB。
  - S1 の後 (VM 1 段): 4,856 → 約 5.9 KB。
  - A と B を両方 (S1 の前の土台): タブの経路は約 11.4 KB になるが、on_event の入口は約 11.0 KB (空き約 5.4 KB から割り込みと C の分)。

## 6. S1 を残すか替えるかの材料

| | S1 (今) | S1 の前 + A | S1 の前 + B | S1 + B |
|---|---|---|---|---|
| 変える所 | mruby のアプリの土台 (全アプリ) | launcher.rb | lib/upstream の vm.c (全 VM) | 両方 |
| 最小の空き (P4-Nano のデスクトップ、見込み) | 4,856 B (実測) | タブ以外の経路で 1.3 KB 前後 (L5d) | 約 2.9 KB | 約 5.9 KB |
| on_event の中から呼ぶ C の余裕 | VM 1 段ぶん (約 9 KB) | 約 3 KB | 約 5 KB | 約 10 KB |
| 動きの違い | S1 の前のファームとの間で運べない (3.1、断られて元で続く)。ほかは見つからない | なし | 速さ (未測)。vm.c が変わるだけで mrblib は同じなので運べる | 3.1 と速さ |
| ほかへの効き目 | 全 mruby のアプリのコールバックが 1 段浅い | デスクトップのタブだけ | 全 VM (入れ子の無い所も) | |

- 3.1 は断るだけで壊れない。S1 を残すなら、S1 を含むファームを出した後は古いファームの端末との間で運べなくなることを
  リリースの注意に書くかを決める (main_loop を変えるたびに同じ)。
- 同じビルドの中では、S1 の後もコールバックの順番・`request_early_update`・on_control の後回し・入力の数・時報の長さは前と同じ
  だった。sim では、on_event の中で回り続けても同じ VM の別の Task は前後とも進まなかった (S1 の report の「コールバックの途中に
  別の Task に順番が回ることがある」は、sim のこの試し方では見えなかった)。
- 深さの余裕は S1 が一番大きい (on_event の中の C に VM 1 段ぶんの余裕)。A は 1 か所だけ、B は全 VM に効くが速さが未測。

## 7. 調べた grep

- ストアのアプリ (/home/kishima/fmrb/family-mruby-apps、147 の .rb) と flash/ (390 の .rb) で `_spin`・`_spin_wait`・
  `@_spin_arg`・`@_spin_until`・`def main_loop` を探した: **当たりなし** (`start_spin`・`draw_spinner` などの別の名前と、
  コメントの言及だけ)。main_loop を上書きするのは fmruby-core の kernel (fmrb_kernel.rb、FmrbApp ではない) と Spinel の基底だけ。
- C で `_spin` を呼ぶ所も app.c の定義だけ。
- 負の timeout: S1 の後の `_spin` は負を「続きの待ち」と読む。on_update が負を返すアプリが最初に呼ぶと、期限の ivar が nil
  (0) なので待たずに戻る。S1 の前は `pdMS_TO_TICKS` の桁あふれで約 14.7 日の待ちになっていた (実質止まる)。負を返すアプリは
  前から壊れていたので、見える違いではない (前の方がひどい)。

## 8. 残り

- 3.1 (S1 の前のファームとの間で運べない) をリリースの注意に書くか。逆向き (S1 の後 → 前) と window などの残りの場面は流れていない。
- B (flatten を外す) の速さを命令数で測る (Retro の 1〜2 割の遅さの件とも関わる)。
- Shell: `cat` で大きなファイル (452 KB) を開くとプールがほぼ尽きて応えなくなる。`run` の最中の Ctrl+C が効かない
  (sim の注入では Ctrl を押してから c)。どちらも S1 の前から。
- services.app.rb のコメントは 43d71785 で直してある。shell.app.rb の「_spin の間は VM ごと待つ」はまだ古い (今は on_event も
  main_loop の VM で走る)。動きは変わらない。
- 実機の計測 (A・B の見込みの確認) は親が決める。
