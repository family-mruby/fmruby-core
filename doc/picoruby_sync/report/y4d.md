# Y4d の報告: ESP32 のメソッドキャッシュ 64 件・rand を CRuby に揃える・Headless 2 機種の区画 (2026-12-08)

> 状態: 完了 | 更新: 2026-12-08 | ESP32 (S3・P4) に 64 件のメソッドキャッシュを入れた (VM ごとに +1,280 B、内蔵 RAM の増えなし)。全端末に mruby-random を入れ、引数なしの `rand` を 0 以上 1 未満の Float にし、`Random`・`srand`・`shuffle`・`sample` をブラウザ版も含めて使えるようにした (Y2a の手当ては外した。既定の並びの種は VM ごとに端末の乱数で与える)。AtomS3R・StickS3 の区画を factory 0x630000・storage 0x1C0000 にし、ファームの区画の空きは 3% → 13〜14%、storage は git の木で 398/448 ブロック。regress・regress:size ALL=1 FIRMWARE_ONLY=1・checkpoint WEB=0 通過

指示は ../instruction_y4d.md。決定は plan.md の「決まったこと (2026-12-08 ユーザ、Y4a の後)」、材料は y4a.md の 5 章。

## 0. まとめ

| 項目 | 結果 |
|---|---|
| メソッドキャッシュ (1 章) | ESP32 の build config・picoruby-mruby の上書き・CMake (mruby_abi_defines.cmake と checkpoint の表を作る道具) を上流のマイコン向けの形 (baseline の profile + `KHASH_INITIAL_SIZE=16` + `MRB_METHOD_CACHE_SIZE=64`) に揃えた。`sizeof(mrb_state)` は 32 ビットで 9,048 → 10,328 B (+1,280)。sim・ネイティブ版・ブラウザ版は 256 件のまま |
| rand (2 章) | 共通の gembox に mruby-random (picoruby-random 経由) を入れ、picoruby-rng より後に初期化させた。引数なしの `rand` は全端末で Float。Y2a の `rng.add_dependency 'picoruby-random'` (4 つの build config) を外した。既定の Random の種は picoruby-random の初期化で端末の乱数から与える (上書き 1 つ) |
| 区画 (3 章) | `config/partitions_atoms3r.csv` (2 機種で共用) を factory 0x580000 → 0x630000、storage 2,496K → 0x1C0000 (1,792K)。sdkconfig は変えていない |
| 内蔵 RAM | 5 機種とも増えなし (Y4c の記録と DIRAM・IRAM が同じ) |
| 確認 (4 章) | `rake regress` 通過、`regress:size ALL=1 FIRMWARE_ONLY=1` ok、2 機種の storage の像 (git の木) は 1,792K に収まる、sim (Retro・Modern)・ブラウザ版で rand/Random/shuffle、`regress:checkpoint WEB=0` 通過、Random を持ったアプリを checkpoint で運んで並びが続くこと |
| 利用者から見える動き | 決まった 3 つだけ: 引数なしの `rand` が小数、`Random` などが全端末に、2 機種の /home の余地が約 0.9 MB → 約 200 KB (と、区画が変わるので全体の書き直し) |

## 1. メソッドキャッシュ

### 1.1 変えた所

| ファイル | 中身 |
|---|---|
| `lib/upstream/family_mruby_esp32.rb`・`family_mruby_esp32p4.rb` | `MRB_CONSTRAINED_BASELINE_PROFILE=1` をやめ、`MRB_BASELINE_PROFILE=1`・`KHASH_INITIAL_SIZE=16`・`MRB_METHOD_CACHE_SIZE=64` (build 全体の define。gem の mrbgem.rake で足しても、その gem 自身のソースには届かないため) |
| `lib/upstream/patch/picoruby-mruby/mrbgem.rake` | 上流 (bcce62cb) と同じ形に戻した: 全部 baseline、マイコンの build だけ `MRB_HEAP_PAGE_SIZE=128` (gem の中だけ)・`KHASH_INITIAL_SIZE=16`・キャッシュ 64 (build config が決めていなければ) |
| `components/picoruby-esp32/mruby_abi_defines.cmake` | IDF の側も baseline。linux 以外に `MRB_32BIT`・`KHASH_INITIAL_SIZE=16`・`MRB_METHOD_CACHE_SIZE=64` |
| `tools/ckpt_table/CMakeLists.txt` | checkpoint の表を作るホストの組み立ても同じ define (constrained をやめ、キャッシュと hash の大きさを足す) |

constrained の profile が決めていたのは 3 つ (キャッシュなし・`KHASH_INITIAL_SIZE` 16・`MRB_HEAP_PAGE_SIZE` 256) だけで、
hash の大きさは同じ値を明示し、heap の頁は picoruby-mruby の gem の中で 128 (前と同じ) なので、変わるのはキャッシュだけ。
mruby.h は `MRB_METHOD_CACHE_SIZE` があれば `MRB_NO_METHOD_CACHE` を外す。checkpoint の復元は、キャッシュがあれば
`mrb->cache` を空にする (checkpoint_restore.c、前から)。

### 1.2 VM ごとの増え

ESP32 と同じ define (`MRB_INT64`・`MRB_NO_BOXING`・`MRB_32BIT`・task・debug hook・safepoint hook) で `sizeof(mrb_state)` を
32 ビットで測った: **9,048 → 10,328 B (+1,280 B)**。キャッシュの 1 件 (`struct mrb_cache_entry`: クラス 2 つ・シンボル・
`mrb_method_t`、どれも 4 バイト) は 20 B で、xtensa・riscv32 でも同じ。mrb_state は VM プールの中 (P4 は PSRAM、S3 も
アプリのプール) にあり、内蔵 RAM の静的な領域は増えない (4 章)。

実機での速さの前後 (時間) は Y4b で測る。

## 2. rand・Random

### 2.1 変えた所

- `lib/upstream/family_mruby.gembox`: picoruby-rng の直後に mruby-random を gemdir で足し、`add_dependency 'picoruby-rng'`
  を付けた。続けて picoruby-random (mruby-random-urandom を引く)。gem の初期化の順は依存で決まるので、mruby-random
  (C の `Kernel#rand`) が picoruby-rng (mrblib の `Kernel#rand`) より後になり、mruby-random のものが残る
  (linux の gem_init.c で順を確かめた)。gembox は全部の build config (ESP32・P4・sim・ネイティブ版・ブラウザ版・
  checkpoint の表) が読むので、net の gem の有無に関係なく全端末に入る。
- 4 つの build config (linux・native・esp32・esp32p4) から、Y2a の「picoruby-rng を picoruby-random の後にする」依存を外した。
- picoruby-rng は残した (`RNG.random_int`・`RNG.uuid` などはそのまま)。
- `lib/upstream/patch/picoruby-random/src/mruby/random.c` (上書きを 1 つ足した。`rakelib/setup.rake` に 1 行): gem の初期化で
  `mrb_hal_urandom` から 4 バイトを取り、`Random.srand` に渡す。理由: mruby-random は既定の Random の種を
  `time(NULL)` と番地から作る。ESP32 は時計を合わせていないので `time(NULL)` は起動からの秒数で、起動のたびに同じ時刻・
  同じプールの位置で開くアプリ (autostart など) が毎回同じ並びを引く。前の picoruby-rng はハードウェアの乱数を
  そのまま返していたので、これは追従で黙って入る変化になる。端末の乱数は ESP32 が esp_random()、posix の build
  (sim・ネイティブ版・ブラウザ版) が `/dev/urandom` (ブラウザは crypto.getRandomValues)。ESP32 の ELF に入っていることを
  確かめた (`mrb_picoruby_random_gem_init` 72 B)。
- 費用: ESP32 のアプリのイメージは STICKS3・TAB5 で前と同じバイト数 (区切りの埋めの中)、NARYAv3 +2,656 B。ブラウザ版も
  組み立て直して動いた。

### 2.2 端末ごとの動き (一時的な試験アプリ、コミットしていない)

| 式 | sim Retro・Modern | ブラウザ版 | 前 (picoruby-rng) |
|---|---|---|---|
| `rand` | Float (0 以上 1 未満) | Float | Integer (0〜4294967295) |
| `rand(0)` | Float | Float | Integer |
| `rand(10)` | Integer 0〜9 | 同じ | Integer (`random_int % 10`) |
| `rand(2.5)` | Integer (0 か 1。CRuby の Kernel#rand と同じ) | 同じ | Float |
| `rand(1..6)` | Integer 1〜6 | 同じ | エラー |
| `srand(42)` の後の `rand(1000)` 2 回 | 同じ値 | 同じ値 | `srand` が無い |
| `Random.new(7).rand(100)` 2 つ | 同じ値 | 同じ値 | `Random` が無い (ブラウザ版)・あった (net の gem の機種) |
| `Random.rand`・`Random.rand(5)`・`Random.urandom(4)` | Float・Integer・4 バイト | 同じ | 同上 |
| `shuffle`・`shuffle(random: Random.new(3))`・`shuffle!`・`sample`・`sample(2)` | 動く (種を与えると同じ並び) | 動く | ブラウザ版に無かった |
| `RNG.random_int`・`RNG.uuid` | Integer・36 文字 | 同じ | 同じ |
| `Random.new_seed` | NoMethodError (mruby-random に無い) | 同じ | |

- 2 つのアプリを続けて開くと、`rand` の最初の値は別 (種を VM ごとに与えている)。
- **同じ種でも、32 ビットの端末 (ESP32・ブラウザ版) と 64 ビットの端末 (sim・ネイティブ版) で並びが違う**
  (`srand(42)` の後の `rand(1000)` が sim 293・ブラウザ版 595)。mruby-random の PCG が `MRB_32BIT` で別の掛け数を使うため
  (上流の設計)。sig にも書いた。
- ESP32 の実機ではまだ見ていない (Y4b)。ESP32 の build は sim と同じ gembox・同じ C で、違うのは乱数の元 (esp_random) だけ。

### 2.3 checkpoint

- `rake regress:checkpoint WEB=0` は standard・mruby とも通った (`4860 names alike`、Y2b の時点は 4861。picoruby-rng の
  mrblib の `Kernel#rand` が無くなった分などで、運べないものが増えたのではない)。
- 追加で、`srand(11)` と `Random.new(5)` を持つアプリ (movable) をネイティブ版で 14 歩進めてから checkpoint で書いて
  すぐ再開し、15 歩目から先の値 (`r.rand(1000)` と `rand(1000)`) が、止めずに流した別の回と同じであることを確かめた。
  `Random` の状態も既定の並びも運べる (mruby-checkpoint は前から `Random` (ISTRUCT) を扱っている)。
- 32 ビットと 64 ビットの端末の間で運ぶと、状態は運ばれるが、その先の並びは上の理由で止めずに流した場合と一致しない
  (乱数としては問題ない)。

### 2.4 sig・文書

- `sig/kernel.rbs`: モジュールの説明と `rand` を書き直し (引数なしは Float、Integer・Float・Range を受ける、種、語の幅で並びが
  違うこと)、`srand` を足した。
- `sig/random.rbs` を新しく: `Random.new`・`.rand`・`.srand`・`.bytes`・`.urandom`、`#rand`・`#srand`・`#bytes`。
- `sig/array.rbs`: `shuffle`・`shuffle!`・`sample` (`random:` のキーワード)。
- `sig/rng.rbs`: 「`srand` も `Random` も無い」を直し、種を与えるなら `Random` と書いた。
- fmruby-core の中のアプリ向けの文書 (flash/usr/share/doc・samples・tools の案内) に rand・Random の記述は無かった。
  doc/ の report の中の記述 (asterism_protocol2 p2d・p3c、ai_coding a1、ai_app_dev d2 など) はその時点の記録なので直していない。

### 2.5 family-mruby-apps で直すとよいもの (直していない)

| 場所 | 今 | 直すなら |
|---|---|---|
| `.claude/skills/fmrb-app/app-guide.md` 265〜267 行 (「Missing in 3.2.0」) | `shuffle`・`sample` を無い物に挙げ、「`a[rand(a.length)]` で選ぶ」 | 次の版から `shuffle`・`sample`・`Random`・`srand` がある、`rand` は CRuby と同じ (引数なしは Float) と書く。3.4.0 以前の端末向けに残すなら版で分ける |
| `.claude/skills/fmrb-app/SKILL.md` 259 行 (sig の表) | random numbers → `rng.rbs` | `random.rbs`・`kernel.rbs` (rand・srand) を足す |
| アプリ (apps/dungeon_tale・lottery ほか) | `rand(Integer)` だけ (y4a 5.3 のとおり) | 直すものは無い。ただし `rand(n)` の n が 0 になりうる所 (例: `lottery.app.rb` の `rand(@card_h * 2 / 3)`、空の配列の `a[rand(a.length)]`) は、前は大きな整数、今は Float が返る。どちらにしても意図しない値なので、気になるなら 0 を避ける |

## 3. AtomS3R・StickS3 の区画

### 3.1 前後

`config/partitions_atoms3r.csv` (StickS3 も同じ表。sdkconfig.defaults.atoms3r が名前で指していて、名前は変えていないので
sdkconfig は変えていない)。flash は 8 MB、すき間なし。

| 区画 | 前 (2026-11-07〜) | 後 (2026-12-08〜) |
|---|---|---|
| nvs | 0x9000、24K | 同じ |
| phy_init | 0xF000、4K | 同じ |
| factory | 0x10000、0x580000 (5,767,168 B) | 0x10000、**0x630000 (6,488,064 B)** |
| storage | 0x590000、2,496K (2,555,904 B) | **0x640000、0x1C0000 (1,835,008 B)** |

| | 前 (この段の追従のファーム) | 後 |
|---|---|---|
| StickS3 のファーム / 空き | 5,615,472 B / 151,696 B (2.6%) | 同じファーム / **872,592 B (13.4%)** |
| AtomS3R のファーム / 空き | 5,600,720 B / 166,448 B (2.9%) | 同じファーム / **887,344 B (13.7%)** |
| storage の像 (git の木 + 生成物) | 398 / 624 ブロック、空き 925,696 B | **398 / 448 ブロック、空き 204,800 B** |

- 13% を目安に、factory は 64 KB の切れ目で 13% を超える最小の 0x630000 にした。0x640000 (14.3%) にすると storage の空きは
  約 136 KB。
- storage の像の数え方: 2 機種をそれぞれ `rake build:esp32` で組み立て (この PC では git 外のファイルが溢れて像の段で
  止まる。下)、ビルドが作った `build/storage_root` から、git に入っていないもの (`app/usr` の AREA512 のアプリ・
  `flash_local/` の音楽と声・`flash/home` と `flash/data` の sim の中身) を除き、生成物 (`etc/`・`cache/`・`help/`・
  `usr/share/asterism/msgs`・`transfer`、`var/cache/.keep`) は残した (native:scan と同じ区別)。それをビルドと同じ
  littlefs-python (block 4 KB、name_max 64、`--fs-size=0x1C0000`) で像にし、全部が 0xFF でないブロックを数えた。230 ファイル・
  中身 726,962 B が 398 ブロック。2 機種の差は system_conf だけ。
- この PC では、2 機種の `rake build:esp32` (像まで作る方) は git 外のファイル (約 0.9 MB) のため前から storage に入らず
  止まる (Y4c で FIRMWARE_ONLY を足した理由)。区画を減らしたので、`flash_local/` や `flash/app/usr` を置いた PC でこの 2 機種を
  焼くときは、それらを外すか除外の一覧で落とす必要がある (前より余地が約 700 KB 少ない)。
- Headless の像の中で意味の無いもの (doc/reference/flash_layout.md 6 章の案: `app/modern` の残り、`app/basic`・`lua`・`python`・
  `c`・`rust`・`zig` の窓の見本、`app/tool` の画面のツール) を外せば /home の余地は戻る。外すのは利用者から見える変化
  なので、この段ではしていない (ユーザの判断)。

### 3.2 直した文書

- `config/partitions_atoms3r.csv` の頭の注釈 (経緯と数)、`config/storage_exclude_atoms3r.txt`・`_sticks3.txt` の注釈の大きさ。
- `doc/reference/flash_layout.md` の 2.3 (表と経緯)。3 章の使っている量はその日の記録なので直していない。
- 直していないもの: `Rakefile` の注釈「ATOMS3R: its factory partition is 5.5M」(触る範囲の外)、doc/headless_s3/plan.md の
  2026-11-07 の記録。

### 3.3 リリースの手順 (family-mruby/doc/release.md の Before you update) に要る情報

- **flash の割り付けが変わる: AtomS3R と StickS3 だけ**。factory 0x10000〜0x640000、storage 0x640000〜0x800000 (1,792 KB)。
  ほかの機種 (NARYA v3・Tab5・P4-Nano) は変わらない。
- この 2 機種は次に焼くとき**全体の書き直し**が要る (bootloader・区画の表・app・storage)。app だけの更新 (`rake flash:app`・
  app_sync) は古い表の端末に使えない (新しい app が古い storage の頭に重なる)。Web Installer は全体を書くので、そのまま
  /home が消える。開発の端末は keep_home (3.2.0 からはシリアルの `keep_home_serial` も) で /home を控えて戻す。
- **/home に使える量が約 0.9 MB から約 200 KB に減る**。控えた /home がそれより大きいと戻しきれない。焼く前に /home の
  大きさを見る (大きい物は PC に移す)。nvs は同じ場所なので残る。
- 移し方の手順は doc/headless_s3/plan.md の「区画表を変えた端末の移し方」(2026-11-07 の移行と同じ形)。
- WROVER (graphics-audio) の書き直しはこの段では関係しない (GA は変えていない)。

## 4. 確認

| 確認 | 結果 |
|---|---|
| `rake regress` (sim を組み立て直した後) | host 44 suites 通過、描画の記録 312 runs 通過 |
| `rake regress:size ALL=1 FIRMWARE_ONLY=1` (区画を変えた後) | 下の表。`size: 5 boards vs baseline 4452d6c5, ok` |
| 2 機種の storage の像 (git の木) | 3.1 のとおり 1,792K に収まる |
| sim Retro・Modern、ブラウザ版の rand/Random/shuffle | 2.2 のとおり |
| `rake regress:checkpoint WEB=0` | standard・mruby とも ok (4.7 分) |
| Random を持つアプリを checkpoint で運ぶ (ネイティブ版) | 2.3 のとおり並びが続く |

regress:size (develop の基準 4452d6c5 との差。Y4c の記録 (8c721fad) と比べると DIRAM・IRAM は 5 機種とも ±0):

| 機種 | DIRAM | IRAM | アプリのイメージ | 区画の空き |
|---|---:|---:|---:|---:|
| NARYAv3 | 121,083 (-464) | 16,384 (+0) | 7,306,560 | 1,082,048 (13%) |
| TAB5 | 129,232 (-464) | - | 7,448,064 | 875,008 (11%) |
| NARYAv4 | 124,706 (-490) | - | 7,427,072 | 896,000 (11%) |
| STICKS3 | 110,523 (-4,004) | 16,384 (+0) | 5,615,472 | 872,592 (13%) |
| ATOMS3R | 110,159 (-4,004) | 16,384 (+0) | 5,600,720 | 887,344 (14%) |

アプリのイメージは Y4c の記録より NARYAv3 +2,896 B、TAB5・NARYAv4 +3,168〜3,184 B、STICKS3 +368 B・ATOMS3R +352 B (キャッシュの
コードと mruby-random を全部に入れた分)。

後片付け: sim・ネイティブ版・ブラウザ版は止めた。試験アプリ (`flash/app/test/y4d_*`、ブラウザ版の /home に置いたもの) は
消した。build/ は ATOMS3R の組み立て (像の段で止まったもの) が残っている。

## 5. 見立てと違った点・踏んだこと

- mruby-random の既定の種が `time(NULL)` と番地で、ESP32 では時計が合っていないため、起動ごとに同じ並びになりうる。
  前の picoruby-rng (ハードウェアの乱数) からの黙った後退になるので、picoruby-random の初期化で端末の乱数から種を与えた
  (指示に無い上書きを 1 つ足した。利用者から見て前と同じ「毎回違う並び」を保つため)。
- 同じ種でも 32 ビットと 64 ビットで並びが違う (上流の PCG の作り)。CRuby とも並びは違う。
- `Random.new_seed`・`Random::DEFAULT` は mruby-random に無い。
- 引数のある `rand` の意味もいくつか変わる: `rand(2.5)` が Float → Integer、`rand(-3)` が 0 以下 → 0〜2、`rand(1..6)` が
  使えるように。y4a 5.3 のとおり、git の中のアプリと family-mruby-apps のアプリはどれも使っていない。
- 区画の表は sdkconfig を変えずに変えられた (sdkconfig.defaults が表のファイルの名前を指していて、中身だけ変えた)。

## 6. 残件

- **Y4b (実機)**: ESP32 (S3・P4) でメソッドキャッシュの前後の速さ (時間) と VM プールの増え、`rand`・`Random`・`shuffle` が
  ESP32 で動くことと、起動し直しても並びが変わること (esp_random の種)。AtomS3R・StickS3 は新しい区画の表で全体を
  焼き (keep_home)、/home が戻ること、storage の空き。
- **リリースのノート**: 3.3 のとおり (2 機種の区画・全体の書き直し・/home の余地が約 200 KB)。利用者向けには
  「`rand` が CRuby と同じに (引数なしは小数)、`Random`・`srand`・`shuffle`・`sample` が全端末で使える」。
- family-mruby-apps の app-guide と SKILL の表 (2.5)。
- Headless の像から意味の無いアプリを外すか (3.1 の最後、ユーザの判断)。
- `Rakefile` の ATOMS3R の注釈 (5.5M)。

## 親の検収 (2026-12-08)

- storage_exclude の 2 つの変更はコメントだけで、Headless の像に入る中身は変わらない。
- 設定の切り替え (CONSTRAINED_BASELINE → BASELINE + KHASH_INITIAL_SIZE=16 + MRB_METHOD_CACHE_SIZE=64) で、mrbconf.h の
  CONSTRAINED が決めていた残りの 1 つ (MRB_HEAP_PAGE_SIZE) は、上流の picoruby-mruby の mrbgem.rake が ESP32 で 128 を
  指定しているので前と同じ。変わるのはキャッシュだけ。
- 指示に無かった乱数の種の上書き (picoruby-random の random.c) は受け入れる。ESP32 で起動のたびに同じ並びになる退行を
  防ぐもので、ユーザの決めた方向 (CRuby と同じ rand) に沿う。
- 親が `rake regress` を流し直した: 通過。個人の値なし。
- family-mruby-apps の文書 (app-guide の shuffle・sample、SKILL.md の random.rbs) は Y6 (リリース) で直す。
