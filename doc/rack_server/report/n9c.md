# N9c の報告: 見つかった不具合 2 つの直し

> 状態: 完了 | 更新: 2026-12-21 | sim とネイティブ版で、相手が切った socket へ書いても core が落ちず Ruby の例外になった (TCP は MSG_NOSIGNAL、TLS は呼び出しの間だけ SIGPIPE を塞ぐ。ネイティブ版は TLS を別スレッドで書くので、そちらにも同じ塞ぎが要った)。family-mruby-apps の from_core は置き場の API の形で運ぶようになり、運び直しても書き直しと sd_ok が保たれる

指示書 instruction_n9c.md。止まる条件には当たらなかった。push はしていない。実機は使っていない。

## 1. SIGPIPE

### 1.1 直したこと

- **TCP** (lib/upstream/patch/picoruby-socket/ports/posix/tcp_socket.c): `TCPSocket_send` の send に `MSG_NOSIGNAL` (無い OS では 0)。
  TCPServer が受けた接続も同じ `TCPSocket_send` を通るので、Rack の Web アプリの答え (picoruby-fmrb-rack の `sock.write` →
  BasicSocket#write → send) もこれで済む
- **TLS** (picoruby-socket.patch の ports/posix/ssl_socket.c): OpenSSL の socket の BIO は MSG_NOSIGNAL を付けずに書くので、
  SSL_connect・SSL_read (TLS 1.3 の key update や alert で書くことがある)・SSL_write・SSL_shutdown の間だけ、呼んだスレッドの
  SIGPIPE を `pthread_sigmask` で塞ぎ、その間に出た 1 つを `sigtimedwait` で捨てる (native/wlr/wl_clip.c と同じ書き方。Linux のみ)
- **ネイティブ版** (native/net/net_wrap.c): ネイティブ版は待つ SSL_* を blocking-call gate の別スレッドで呼ぶ (`run_ssl`) ので、
  上の塞ぎ (呼んだ task のスレッド) が届かず、TLS の試しでネイティブ版がプロセスごと落ちた。`run_ssl` の中でも同じ塞ぎをした。
  TCP の send は flags をそのまま渡すので MSG_NOSIGNAL が届く
- プロセス全体の `signal(SIGPIPE, SIG_IGN)` は使っていない
- 試しのアプリ flash/app/test/socket_epipe_probe (127.0.0.1 で両端を持ち、相手が閉じた後に書く。`/home/epipe_probe_tls.txt` に
  `ホスト ポート` があれば TLS でも。`epipe_probe:` の行と最後の `alive`)

### 1.2 確かめた結果

| どこで | 試し | 結果 |
|---|---|---|
| sim (TAB5) | probe: 受けた側が、相手が閉じた後に書く | 2 回目の書きで `RuntimeError: send failed`、core は動いたまま |
| sim | probe: つないだ側が、相手が閉じた後に書く | 同じ |
| sim | probe: TLS (同じ docker の網の CRuby の TLS サーバ、握手の後すぐ閉じる) | 2 回目で `RuntimeError: SSL send failed`、core は動いたまま |
| sim | Web: static files で 64 KB の画像を要求し、132 バイト読んで切る (RST 3 回・FIN 3 回、同じ網のコンテナから) | 6 回とも `rack: write failed: send failed` を出して続く。その後の要求は 200・65,948 バイト |
| ネイティブ版 | probe (TCP 2 つと TLS) | 直す前は TLS でプロセスが落ちた。net_wrap.c を直した後は 3 つとも例外で、`alive` |
| ネイティブ版 | Web: static files で同じ切り方 6 回 | 落ちない (2 回が write failed、残りは切る前に送り終わった)。その後 200 |

- `rake regress`: host 48/48、記録 367/367 (lib を直して `rake clean` → `FMRB_HW_TARGET=TAB5 rake build:linux` の後と、コミットの前)

### 1.3 指示書と違った点

- 例外は Errno::EPIPE ではなく、今までの `RuntimeError: send failed` / `SSL send failed` (binding の src/mruby/*.c が決めた文言。
  Errno は compat の中にしか無い)。上流の形を変えないためそのままにした。mqtt の gem は `rescue Exception` で受けるので困らない
- ネイティブ版の TLS は picoruby-socket の直しだけでは足りず、native/net/net_wrap.c も直した (別のコミット)
- sim の 8080 はホストの 18080 に出ているが、docker の proxy が答えを溜めるので、ホストから切っても core の send は失敗しない。
  切る試しは同じ docker の網のコンテナから行った
- sim_up は .env の FMRB_HW_TARGET (NARYAv3) と照合して止まるが、コンテナは TAB5 の 426x240 で上がるのでそのまま使った (N9b と同じ)

## 2. from_core

### 2.1 直したこと (family-mruby-apps、作業木 store/gems)

- 表の `subst` が、置き場を API の形で書く: 自分のファイルの場所は `APP_DIR = FmrbApp.respond_to?(:app_dir) ? FmrbApp.app_dir : "/app/usr/<id>"`
  (smf_player・midi_apu・shooter・mahjong)、自分の部品の require は API を問う 1 行 (robo_explorer・mahjong) か定数 (ai_helper・chat)、
  imu_graph の設定ファイル、chat のスタンプのパック (両方の置き場、`app_dir_of`)。出す文字は N9b で手で書いた物と同じ
- 運ぶ物が、コメントの外で `/app/usr` を API を問わずに書いていれば止まる (validate.rb の sd_ok? と同じ決まり、`Validate::SD_OK_HARD`)。
  `subst` の元の文字がファームの木のファイルに見つからなくなったときも止まる (黙って決め打ちに戻らないため)
- 見つけた不具合 (別のコミット): ファームの .app.toml に `app_category` が入った (core 9f3baf5f) ので、運ぶとストアの区画の
  `app_category` と 2 つになり TOML として壊れていた。ストアの区画にある鍵は、ファームの側から落とす

### 2.2 確かめた結果

- `from_core --check` (全 23 本): 違うのは apps/mahjong/mahjong.app.rb の 1 か所だけ (core 側のコメントの直し
  `config/storage_exclude_naryav3.txt` → `config/boards/naryav3/storage_exclude.txt`、運び直しで正しく入る物)。直す前は 33 ファイルが違い、
  N9b の書き直しが 10 ファイルで戻り、.app.toml 24 本に app_category が 2 つ入るところだった
- 1 本運んだ: shooter は「the same as the firmware's tree」。mahjong も運び、差がコメントの 1 行だけで、`rake registry` の後も
  `sd_ok: true` のままを見た (mahjong は版を上げていないので戻した)
- `rake` (apps): selftest・runtime_test 6/6・validate 40 apps 9 gems・check_registry 通る。ruby:3.2 のコンテナでもコミットの後に通る

## 3. コミット

fmruby-core (develop):

- `fix(socket): a write to a closed socket raises instead of ending the process`
- `fix(native): TLS writes on a gate helper no longer end the program by SIGPIPE`
- `test(socket): an app that writes after the other end closed`
- `docs(rack_server): N9c report` (この文書)

family-mruby-apps (store/gems):

- `fix(tools): from_core writes a key of the store's block only once`
- `fix(tools): from_core keeps the place API instead of naming /app/usr`

## 4. 残件

- ファーム内蔵の chat (flash/app/modern/chat/stamps.rb) はスタンプのパックを `/app/usr` だけで探すので、SD に入れたパックが出ない。
  直すと利用者に見える物が変わるので入れていない (ストアの chat は両方を見る)。from_core の subst で運ぶ形にしてある
- mahjong の core 側のコメントの直しを apps へ運ぶのは、次に mahjong の版を上げるとき
- 例外を Errno::EPIPE にするか (上流の binding の文言・型の変更になる)
- ESP32 (lwIP) は元から SIGPIPE を出さないので触っていない。実機での確かめはしていない
- 両方の作業木のコミットの push・マージ (親)
