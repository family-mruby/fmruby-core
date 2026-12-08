# Y1 の報告 (y1_c): picoruby の gem と gem の構成

> 状態: 完了 | 更新: 2026-12-08 | 指示は ../instruction_y1.md。調べるだけ (コード・上流の写しは変えていない)

基準: picoruby 旧 `c932f70b` → 新 `39c6c132984c`、mruby 旧 `f56d44ecc` → 新 `f601369b9`。
差は「手元の写し と `git show <旧>:<上流のパス>`」(Family mruby の変更) と
「`git diff <旧> <新> -- <上流のパス>`」(上流の変化) で見た。

## 結果の数

対象 24 ファイル (`lib/upstream/patch/` の picoruby-eval 1・json 1・require 3・sandbox 1・yaml 1・env 1・
gpio 3・i2c 2・socket 7・net-http 1・net-websocket 2・mbedtls 1)。

| 分け | 数 | ファイル |
|---|---|---|
| 要らない | 4 | env の ports/posix/env.c、sandbox の mrbgem.rake、net-websocket の mrbgem.rake、socket の src/mruby/ssl_socket.c |
| 作り直す | 12 | eval.c、json.rb、gpio.c、i2c.h、i2c.c、mbedtls の mrbgem.rake、http_client.rb、websocket の client.rb、require の mrbgem.rake・require.c、socket の mrbgem.rake・src/mruby/socket.c |
| そのまま | 8 | gpio.h、gpio.rb、picogem_init.c.erb、yaml の mrbgem.rake、socket の ports (esp32 の tcp・ssl、posix の tcp・ssl) |
| 分からない | 0 | |

作り直すものの大きさ: **大 0 / 中 1 / 小 11** (中は socket の mrbgem.rake)。

`lib/upstream/patch/esp_littlefs/CMakeLists.txt` は picoruby と関係しない (components/esp_littlefs へ写す)。対象外。

上書きの外で、gem の構成と Family mruby の HAL の gem に**ビルドが止まる変化が 3 つ**ある
(下の「計画に響くこと」1〜3)。上書きそのものより、こちらの方が手間になる見込み。

## 上書きごと

表の「Family」は手元の写しと旧の上流の差、「上流」は旧→新の差。行数は diff の +/- の行。

### 要らない (4)

| 上書き | Family の変更 | 上流の変化 | 理由 |
|---|---|---|---|
| picoruby-env/ports/posix/env.c | **無し** (旧の上流と同じ中身。以前の直し "fix global val issue on ENV" は旧の時点で上流に入っていた) | +6 (`ENV_get_timezone_offset` を足した。picoruby-time が呼ぶ) | 写しは何もしていない。残すと新しい関数を消してしまう (Family mruby は picoruby-time を使わないので今はリンクに響かないが、消すべき) |
| picoruby-sandbox/mrbgem.rake | `build.picoruby?`/`femtoruby?` を `vm_mruby?`/`vm_mrubyc?` に書き換えただけ (4 行) | 0 | 新旧とも `vm_mruby?` は `picoruby?` の alias (lib/picoruby/build.rb)。中身が同じ |
| picoruby-net-websocket/mrbgem.rake | mruby-pack の gemdir を `picoruby-pack` → `mruby-pack` に直す | 同じ直しが入った (+ `picoruby-rng` → `picoruby-random`) | 上流が同じ直しをした |
| picoruby-socket/src/mruby/ssl_socket.c | "family-mruby (pr#2)": GC の解放で `SSLSocket_closed` を見ずに必ず `SSLSocket_close` (TLS のセッションの漏れ) | +144 -48。`mrb_ssl_socket_free` が必ず close する形になった (RP2040 の queue の外しを前に足しただけ) | 上流が同じ直しをした。ほかの変化は RP2040 (`PICO_CYW43_ARCH_POLL`) の中 |

### 作り直す (12)

| 上書き | Family の変更 | 上流の変化 | 理由と難しさ | 大きさ |
|---|---|---|---|---|
| picoruby-eval/src/mruby/eval.c | "fmrb: fix" 1 か所: `mrb_proc_new` の後で `mrb_irep_decref` (eval のコードの漏れ、3.4.0) | +3 -24 (a4d8eba5 "Catch up mruby upstream")。`mrb_env_new` を自前で持たず mruby の internal.h から使う、`ci->nk` → `ci->kw` | 今の写しは新しい mruby で通らない (`nk` が無い、`mrb_env_new` の二重定義)。新しい mruby でも `mrb_proc_new` は incref し、mruby-compiler `27a47f9` の irep は refcnt=1 で作られる (codegen.c 446 行) ので、直しはそのまま要る。新しい版に 1 行足すだけ。Y5 で mruby-eval に替えるなら写しごと要らなくなる | 小 |
| picoruby-json/mrblib/json.rb | (1) wasm で Regexp が無いときに速い経路を取らない、(2) 例の文字列の MAC・製造番号を伏せる (コメント)、(3) Digger が配列の外を指したら raise (`raise` 抜けの直しと空の配列)、(4) NaN・Infinity の generate を拒む、(5) `\u` のサロゲートの組を 1 文字に、pack を使わず UTF-8 を組む | +575 -307 (c7a9f682 ほか 13 コミット)。バイトの位置で読む形、JSON::State・Fragment・CRuby の API、`Object#to_json` (GeneratorMethods を Object に include) | (1) は**要らない**: 新しい版は Regexp を一切使わない。(3)(4)(5 のサロゲート) は上流が同じことをした (`found` で配列の外、`allow_nan?` で NaN、parse_escape でサロゲート)。残るのは 2 つ: **新しい版は `\u` を `[code].pack('U')` で組む (mruby のとき)**。mruby-pack は wasm の build_config と、net-websocket の依存で入る機種にしか無く、**ATOM_DISPLAY (net の gem を入れない) では `\u` を含む JSON.parse が NoMethodError になる** (ATOM_DISPLAY は 2026-08 からサポート中断中なので、今すぐ困る機種は無い)。pack を使わない `utf8_encode` を当てるか、gembox に mruby-pack を足す (足すなら写しは要らなくなる)。もう 1 つは例のコメントの MAC (上流は実在風の値のまま。手元は 2026-10-08 に伏せた)。新しい mrbgem.rake の `spec.aot = true` は picoruby-aot を入れない限り効かない (gem.rb の `aot?`) | 小 |
| picoruby-gpio/src/mruby/gpio.c | GPIO_claim (ボードのピン表に聞いてから設定・書き込み、断られたら raise)、読めなかったら raise、`_init(pin, flags)` | +22 -18 (af95a38c・b42acc80)。**`pin_num` の `mrb_get_args("oi", ..., int*)` が MRB_INT64 で呼び手の int を越えて書く不具合の直し**、`mrb_fixnum_value` → `mrb_int_value` | Family mruby は全機種 MRB_INT64 なので、**今の写しにこの不具合がある** (`set_dir_at`・`set_function_at`、Family が足した `_init` の flags がスタックの int に 8 バイト書く)。上流の pin_num を取り込んで claim を当て直す。重なりは pin_num だけ | 小 |
| picoruby-i2c/include/i2c.h | エラーの値を足す (BUSY -2、FIXED_PINS -3、NOT_READY -4、BUS_FAILED -5)、`I2C_release` | +10。`I2C_ERROR_UNIT_MISMATCH = -2`・`I2C_ERROR_UNDETERMINED = -3`、`I2C_resolve_unit_num`・`I2C_unit_num_from_pins` の宣言 | **-2・-3 が上流と Family で別の意味に重なる**。Family の値を -4 以降へずらす (picoruby-i2c-proxy は名前で返すので proxy は変えなくてよい) | 小 |
| picoruby-i2c/src/mruby/i2c.c | `I2C#close`、I2C.new の失敗の理由ごとのメッセージ | +19 -12。`_init` が `I2C_resolve_unit_num` を使う (RP2 以外は従来の名前引き、src/i2c.c)、`mrb_integer` などの書き換え | 上流の版に close とメッセージを当て直す。新しい i2c.rb は `unit:` を省略できる (nil → "" → proxy では Invalid unit になる。挙動は変わらない) | 小 |
| picoruby-mbedtls/mrbgem.rake | ESP-IDF の mbedTLS を使うときの判定を `build.platform?(:esp32)` → ビルド名 (`esp32`・`esp32-microruby`・`esp32p4`)。(R2P2 の symlink の初期化の部分は旧より古い形のまま) | +7 -1。依存 `picoruby-rng` → `picoruby-random`、`-Wno-undef` | `platform?(:esp32)` は `PICORB_PLATFORM_ESP32` の定義を見る。Family の ESP32 の build_config は `ESP32_PLATFORM` しか定義しないので、名前の判定は要るまま。上流の依存の変更 (下の「計画に響くこと」4) と警告の抑えを取り込む。ESP32 の build_config に `PICORB_PLATFORM_ESP32` を足せば写しは要らなくなるが、socket・random など他の gem の分岐も変わるので別に判断する | 小 |
| picoruby-net-http/mrblib/http_client.rb | URI オブジェクトを受ける (respond_to?(:host))、ヘッダとチャンクを readpartial で読む、Content-Length をバイトで数える、chunked の解読、finish で必ず close | +5 -1。`require 'uri'` (URI が新しい gem picoruby-uri へ移った)、URI::HTTP でない URI に ArgumentError、finish で必ず close | finish の直しは上流に入った。ほかの直し (readpartial・バイト数・chunked・URI オブジェクト) は上流に無いので当て直す。上流の差は小さい | 小 |
| picoruby-net-websocket/mrblib/client.rb | 101 の行だけで判定、Host に既定でないポート、受信の待ちを 30 ms (Linux は 5/10/30/100 ms の段) | +27 -28。`require 'rng'` → `'random'`、鍵とマスクを `Random.urandom`、鍵を `strict_encode64`、**`SSLSocket.open` の後で `connect` を呼ばない** (5d55a123)、接続の失敗を WebSocketError に | 今の写しは open の後で connect を呼ぶ。新しい socket ではハンドシェイクを 2 度することになるので、上流の版に Family の 3 つを当て直す | 小 |
| picoruby-require/mrbgem.rake | 依存に picoruby-fmrb-filesystem、picogem_init.c を中身が変わったときだけ書く (毎回の作り直しを止める) | +16 -3。`cruby_features` (task-thread → thread など)、`gem.require_features`、mrbc を前提に足す | 別の箇所なので当て直しは機械的。`gem.require_features` は lib/picoruby/gem.rb (上流の新しい版) にある。Family の build.rb の写し (y1_b) が新しい gem.rb を読む形になっている必要がある | 小 |
| picoruby-require/src/mruby/require.c | `prebuilt_gems` を `const char *const` に (1 行) | +63。`__dir__`・`require_relative`、`RUBY_RELEASE_DATE` | 1 行の当て直し。**`picorb_release_date()` は src/version.c.in と include/version.h に足された** (6d11b012)。version.c を書くのは Family の build.rb の写し (y1_b) なので、写しが新しい version.c.in から作る形でないとリンクで止まる | 小 |
| picoruby-socket/mrbgem.rake | ESP-IDF のビルド名 (esp32・esp32-microruby・esp32p4) の判定、そのときに gem の中だけ `PICORB_PLATFORM_POSIX=1`、`picoruby-machine` の依存を外す | +27 -1。`picoruby-net` の conflict を消す (gem ごと消えた)、femtoruby の metaprog、ESP32 でも POSIX でもない mruby に mruby-task、**POSIX + mruby VM では mruby-io と mruby-errno を依存にし、ソケットを IO にする (`PICORB_SOCKET_IO`、mrblib_io/)**、mbedtls の config の指定 | Family の Linux・ネイティブ・ブラウザ版は POSIX + mruby VM なので、上流の版を使うと mruby-io が入り、picoruby-fmrb-io (`add_conflict 'mruby-io'`) と衝突して止まる。写しを残して IO の分岐を入れない形に当て直す。IO 版のソケット (IO.select、wait_readable) を取るかは別の判断 (fmrb-io との関係を決める話になる) | 中 |
| picoruby-socket/src/mruby/socket.c | ESP-IDF の裸のツールチェーンに `<sys/socket.h>` が無いので、`ESP32_PLATFORM` のときは代わりの定数、`TCPSocket.timeout_ms`/`timeout_ms=` | +268 -2。Socket::Constants (AF_*・IPPROTO_*・SHUT_*)、`#include <netinet/in.h>` (POSIX の枝)、RP2040 の Task::Queue・DNS、IO 版の init | `ESP32_PLATFORM` の除外は新しく増えた `<netinet/in.h>` も含めて要る (同じ #if の中なので 1 か所)。新しい定数は `#ifndef` の代わりの値を持つので ESP32 でも通る見込み。timeout_ms の 2 メソッドを足し直す。追加はほとんど RP2040 と IO 版の #ifdef の中 | 小 |

### そのまま (8)

| 上書き | Family の変更 | 上流の変化 (行数) | 理由 |
|---|---|---|---|
| picoruby-gpio/include/gpio.h | GPIO_claim と USE・CLAIM の定数 | 0 | 上流が変わっていない |
| picoruby-gpio/mrblib/gpio.rb | `_init(pin, flags)` | 0 | 同上 |
| picoruby-require/templates/mruby/picogem_init.c.erb | `const char *const prebuilt_gems[]` | 0 | 同上 |
| picoruby-yaml/mrbgem.rake | 依存を picoruby-fmrb-io だけにする | +5 (femtoruby の metaprog) | 写しは依存をまるごと置き換えており、上流の追加は mruby/c だけの話。yaml.rb は +390 (上書きしていないので新しい版がそのまま入る) |
| picoruby-socket/ports/esp32/tcp_socket.c | 既定のタイムアウト (10 s、TCPSocket.timeout_ms で変える)、非ブロッキングの connect + select、recv の EINTR と SO_RCVTIMEO の扱い、freeaddrinfo | +7 (`TCPSocket_connection_state`) | 足された関数を呼ぶのは RP2040 の poll モード (`PICO_CYW43_ARCH_POLL`) の中だけ。socket.h の POSIX の構造体は変わっていない |
| picoruby-socket/ports/esp32/ssl_socket.c | 証明書のバンドル (esp_crt_bundle)、SSLSocket_ready の作り直し、connect のタイムアウト、close_notify を EOF に、PSA の初期化 | +20 (`SSLSocket_connection_state`・`finish_connect`・`event_socket`) | 同上 (呼ぶのは RP2040 だけ) |
| picoruby-socket/ports/posix/tcp_socket.c | esp32 と同じタイムアウトと EINTR の扱い | +36 -4 (connect・send・recv の EINTR、connection_state) | 上流の EINTR の手当ては Family の写しが既にもっと広く持っている。connection_state は RP2040 だけ |
| picoruby-socket/ports/posix/ssl_socket.c | SSL_connect・read・write を EINTR で繰り返す | +20 (3 関数) | 同上 |

そのままの 4 つの socket の ports も、写しは旧を元にしているので、上流の新しい行 (使わない関数) は入らない。
将来 RP2040 向けの経路が ESP32 にも来たら、そのとき足す。

## gem の構成 (gembox と build_config)

Family mruby の gembox (`lib/upstream/family_mruby.gembox`) と `family_mruby_*.rb` が名前で使う上流の gem は、
新しい版にも**全部ある** (picoruby: mruby-compiler・machine・require・sandbox・env・crc・rng・eval・yaml・json・
gpio・rmt・i2c・socket・net-http・net-websocket・base64・mbedtls、mruby: kernel-ext・string-ext・array-ext・time・
objectspace・metaprog・error・sprintf・math・dir・pack・task)。名前が変わったものも無い。

変わったのは依存。

| gem | 新しい依存・変化 | Family mruby への響き |
|---|---|---|
| mruby-dir | **`add_dependency 'mruby-io', core: 'mruby-io'`** (ba45c8913、Dir.glob が File.fnmatch を使う) | 全機種で mruby-dir を入れているので、**picoruby-fmrb-io の conflict で全部のビルドが止まる**。計画に響くこと 1 |
| mruby-dir | include/dir_hal.h が `dir_hal_features.h` を読む。ports/<名前>/include に置く決まり | ESP32 (ports を選ばない) とネイティブ (hal-dir-fmrb) で見つからない。計画に響くこと 2 |
| picoruby-socket | POSIX + mruby VM で mruby-io・mruby-errno | 写しで止めている (上の表)。写しを外すと 1 と同じ衝突 |
| picoruby-net-http | `picoruby-uri` (新しい gem。URI は net-http の mrblib から移った) | 自動で入る。純 Ruby、Regexp を使わない |
| picoruby-mbedtls・net-websocket | `picoruby-rng` → `picoruby-random` | picoruby-random は mruby-random と mruby-random-urandom (新しい mruby の gem) を引く。計画に響くこと 4 |
| picoruby-json・picoruby-uri | `spec.aot = true` | `conf.aot` を書かない限り効かない。ただし `aot=` は上流の lib/picoruby/gem.rb の属性なので、Family の build.rb の写し (y1_b) がそれを読む版でないと mrbgem.rake の読み込みで止まる |
| picoruby-require | `gem.require_features` | 同上 (lib/picoruby/gem.rb) |
| picoruby-require | `picorb_release_date()` | version.c (Family の build.rb の写しが書く) に要る |

picoruby の gem の置き場で消えたもの: hal-picoruby-task、picoruby-net、picoruby-filesystem-fat、picoruby-prk-* と
prk_firmware.gembox、picoruby-bin-sqlite3-test。Family mruby はどれも使っていない。
足されたもの: picoruby-aot・aot-probe・benchmark・digest・median_filter・midibase (3)・picooptparse・pulse_counter・
random・regexp・string-bitops・uart-midi・uri・usb-cdc-midi。
mruby の mrbgems で足されたもの: mruby-coerce・encoding-transcode・io-ftype・objectspace-finalizer・
objectspace-weakmap・process・random-formatter・random-urandom・signal・string-bitops・task-monitor・task-thread・
warning (消えたものは無い)。

## Family mruby の HAL の gem・proxy が頼る上流の API

| Family の gem | 頼るもの | 変化 | 響き |
|---|---|---|---|
| hal-task-freertos (名前だけ) | mruby の `MRuby::Gem::List#resolve_external_hal!` (`hal-<short>-*` で ports を外す) | 仕組みは残った。新たに「**置き換える port が include/ で出すヘッダを provider も出すこと**」を確かめ、無ければビルドを止める | mruby-task の ports に include/ は無いので、このままでよい |
| hal-dir-fmrb (名前だけ、ネイティブ) | 同上 | mruby-dir の posix port が include/dir_hal_features.h を出すようになった | **provider に include/dir_hal_features.h が無いのでビルドが止まる** ("does not export dir_hal_features.h")。足す (小)。計画に響くこと 2 |
| hal-esp32-dir/dir_hal.c (ESP32 は CMake、ネイティブも) | mruby-dir の dir_hal.h の関数 | seek・tell・chroot が `MRB_HAL_DIR_HAS_*` の宣言つきに。宣言しないと Dir#seek・#tell・Dir.chroot 自体が定義されない (今は ENOSYS を返す) | 関数はそのままでよい。ESP32 では dir_hal_features.h を include の道に置く手当てが要る (2)。seek などを宣言しない形にすると、メソッドが消える (今は呼ぶと例外) |
| picoruby-gpio-proxy | picoruby-gpio の include/gpio.h | 変化なし | そのまま |
| picoruby-i2c-proxy | picoruby-i2c の include/i2c.h | `I2C_resolve_unit_num` (src/i2c.c、RP2 以外は名前引き)、`I2C_unit_num_from_pins` (RP2 だけが呼ぶ)、エラーの -2・-3 | proxy の変更は要らない。i2c.h の値の重なりだけ直す (上の表) |
| picoruby-rmt-proxy | picoruby-rmt の include/rmt.h | 変化なし (src/mruby/rmt.c が mrb_int_value に変わっただけ) | そのまま |

ESP32 の port のソースを CMake が名前で並べている所 (components/picoruby-esp32/CMakeLists.txt の PICORUBY_SRCS) にも、
新しい依存の分が要る: picoruby-random の ports/esp32/random.c (`picorb_random_bytes`)。これが無いと
`mrb_hal_urandom` (mruby-random-urandom) の実体が無くリンクで止まる。範囲外 (y1_b か Y2 の CMake) なので記録だけ。

その他の上流の gem で、Family mruby が上書きせず使い、中身が大きく変わったもの:
picoruby-sandbox (+177 の C、suspend・resume が Ruby の側へ。シェルが使う compile・execute・wait・suspend・
terminate・stop・result・state・error は残っている)、picoruby-yaml (yaml.rb +390)、picoruby-env (env.rb +205)、
picoruby-base64 (C を書き直し、strict_encode64)、picoruby-socket の mrblib (下の 5)。どれも回帰の道具で見る。

## 上流の gembox と Y5 の候補

上流の gembox の新しい中身 (mruby VM のとき):

- minimum: mruby-compiler、picoruby-mruby (POSIX は mrbc と picoruby のコマンドも)。旧と同じ
- core: picoruby-require・machine・picorubyvm・time、POSIX でなければ vfs・littlefs・watchdog。旧と同じ
- stdlib: dfu、**picoruby-random** (旧は rng)、base16・base64・json・yaml、**benchmark** (新)、mruby-binding と
  **mruby-eval** (旧から)、marshal、**mruby-data** (旧は picoruby-data)、logger・terminus・karmatic_arcade (wasm 以外)、
  mruby の toplevel-ext・object-ext・numeric-ext・kernel-ext・string-ext・**encoding** (新)・array-ext・hash-ext・
  sprintf・objectspace・metaprog・error・math・pack、**fiber・enum-ext・enumerator・enum-lazy** (新)、
  **picoruby-regexp** (wasm 以外、旧は regexp_light)
- ほかに mruby-posix・networking・peripheral_utils・peripherals・shell の gembox がある

Y5 の候補の置き場 (新しい版):

| 候補 | 置き場 | 旧の版にも有る | 上流の stdlib | 依存 |
|---|---|---|---|---|
| mruby-eval | picoruby-mruby/lib/mruby/mrbgems/mruby-eval | 有る | 入っている | mruby-compiler (core。picoruby の mruby-compiler になる)、mruby-binding |
| mruby-enum-ext | 同 mrbgems/mruby-enum-ext | 有る | 入っている | 無し |
| mruby-hash-ext | 同 | 有る | 入っている | mruby-array-ext |
| mruby-object-ext | 同 | 有る | 入っている | 無し |
| mruby-numeric-ext | 同 | 有る | 入っている | 無し |
| mruby-compar-ext | 同 | 有る | 無い | 無し |
| mruby-data | 同 | 有る | 入っている | 無し |
| mruby-struct | 同 | 有る | 無い | 無し |
| mruby-catch | 同 | 有る | 無い | 無し |
| mruby-fiber・enumerator・enum-lazy | 同 | 有る | 入っている | enumerator は fiber、enum-lazy は enumerator と enum-ext |
| mruby-encoding | 同 | 有る | 入っている | 無し |
| picoruby-regexp | picoruby の mrbgems/picoruby-regexp (新しい gem) | 無い (旧は picoruby-regexp_light) | wasm 以外に入っている | mruby-string-ext。regexp_light と conflict |

**Y5 の mruby の候補は旧の mruby にも全部ある**。新しくしないと手に入らないのは picoruby-regexp と
picoruby-random、それに Task の中の Fiber の手当て (mruby-task の側、y1_a)。

## 計画に響くこと

1. **新しい mruby-dir が mruby-io を依存にした** (ba45c8913)。Family mruby は全機種で mruby-dir を入れ、
   picoruby-fmrb-io が `add_conflict 'mruby-io'` なので、そのままでは**全部のビルドが gem の解決で止まる**。
   Dir.glob (新しい mrblib/glob.rb) は File.fnmatch・File::FNM_*・File.symlink? を使い、Family の File
   (picoruby-fmrb-filesystem) にはどれも無い。手は 3 つ: mruby-dir の mrbgem.rake を上書きして依存を外す
   (Dir.glob は使えない、または File.fnmatch を Family の File に足す)、mruby-io と fmrb-io の関係を見直す、
   mruby-dir を外す。上書きが 1 つ増える (または fmrb-io の作業)。Y2 の最初に決める必要がある。
   (mruby-dir の写しは y1_a の範囲だが、gem の解決の話なのでここに書く)
2. **mruby-dir の dir_hal_features.h**。ESP32 の 2 つの build_config は ports を選ばない (CMake が hal-esp32-dir を
   使う) ので、mruby-dir の src/dir.c を rake が作るときにこのヘッダが無く止まる。ネイティブは hal-dir-fmrb に
   include/ が無いので `resolve_external_hal!` が止める。hal-dir-fmrb に include/dir_hal_features.h を足し、
   ESP32 にも同じものを置く (hal-esp32-dir を名前だけの gem 兼ヘッダの置き場にするなど)。小。
3. **socket の IO 版**。上流のソケットは POSIX + mruby VM で mruby-io の上の IO になった (IO.select・
   wait_readable・io/wait)。Family mruby は fmrb-io のため写しで止める (上の表の中)。1 と同じく、
   mruby-io と fmrb-io の関係を決めれば、写しを減らせるかが変わる。
4. **乱数の gem**。mbedtls と net-websocket の依存が picoruby-random になり、mbedtls の mrblib/cipher.rb は
   読み込み時に `Random.urandom(32)` を呼ぶ。net の gem を入れる機種には mruby-random・mruby-random-urandom・
   picoruby-random が新たに入る (大きさは Y4 で測る)。ESP32 は CMake に picoruby-random/ports/esp32/random.c を
   足さないとリンクで止まる。Family のアプリ (blockgame、AREA512 の層の 4 本) は `RNG.random_int` を使うので
   picoruby-rng は残す。picoruby-rng と mruby-random はどちらも `Kernel#rand` を定義し、引数なしの意味が違う
   (rng は整数、mruby-random は 0.0 以上 1.0 未満の Float)。どちらが勝つかは gem の順で決まるので、
   アプリの `rand` の挙動が変わりうる。Y2 で確かめる。
5. **socket の mrblib が picoruby-machine の Signal に頼る**。TCPServer#accept と UDPSocket#recvfrom (待つ形) が
   `Signal.__dispatch_pending` と `Signal.trap` を使う。Family mruby は picoruby-machine を丸ごと置き換えており
   (y1_b)、その Signal に `__dispatch_pending` が無い。Family のコードは今 `recvfrom_nonblock` だけを使うので
   すぐには響かないが、置き換えの側に足すか、使わないことを決めておく。
6. **今の写しの不具合**: picoruby-gpio の gpio.c の `pin_num` が MRB_INT64 で int に 8 バイト書く (上流 af95a38c
   で直った)。`GPIO.new`・`set_dir_at`・`set_function_at` で呼び手のスタックを壊しうる。追従を待たずに直す価値が
   あるかはユーザが決める (直すなら gpio.c に数行)。
7. **Y0 (json.rb を先に)**: 新しい json.rb は今の mruby でも動く見込み (`getbyte`・`byteslice` は旧の mruby の
   src/string.c にある。Regexp も使わない)。ただし `\u` の組み立てが `pack('U')` に頼るので、mruby-pack の無い
   ATOM_DISPLAY では手当てが要る (上の表)。また `Object#to_json` が全オブジェクトに付き、`JSON.generate` が
   知らないオブジェクトに `to_json(state)` を呼ぶ形になった (Family mruby の Ruby には `to_json` の定義も呼び出しも
   無いので、今は響かない)。
8. **y1_b への引き継ぎ**: picoruby の gem の mrbgem.rake が上流の lib/picoruby/gem.rb の
   `require_features`・`aot`・`aot_include_widened`・`aot_exclude` を使い、picoruby-require の C が
   `picorb_release_date()` (src/version.c.in) を使う。Family の build.rb の写しがこれらを持つ版から作られて
   いることが前提になる。
9. 想定と違った点: 上書きの多くは上流の変化が小さいか、Family の直しが上流に入っていた。socket は上流が
   +4972 行と大きく変わったが、ほとんどが RP2040 と IO 版の #ifdef の中で、Family の ESP32・POSIX の写しへの
   響きは小さかった。手間の中心は上書きよりも 1〜4 (gem の依存と HAL の決まりの変化) にある。
