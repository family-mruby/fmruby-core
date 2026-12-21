# Mini MS1 指示書: Mini の storage を許可の一覧にし、StopWatch のタイマーを StopWatch だけに置く

> 状態: 完了 (report/ms1.md) | 更新: 2026-12-21 | StopWatch を取り込んだ後、`rake regress:size ALL=1` で StickS3・AtomS3R の storage の像 (LittleFS、1792K) が溢れた (`LFS_ERR_NOSPC`)。タイマーを外しても直らなかったので、除外の一覧が木の伸びに追いついていない。Mini は「使うアプリだけを載せる」許可の一覧 (allowlist) に変え、StopWatch のタイマーは StopWatch の像にだけ置く

言葉: 文書は常体、「確かめ」ではなく「確認」。端末と呼ぶ。コード・設定のコメントは ASCII の英語。

前提として読むもの: fmruby-core/CLAUDE.md、ルートの CLAUDE.md、doc/headless_s3/plan.md、doc/archive/launcher_curation/plan.md (像だけの除外の一覧の決まり)、トップの CMakeLists.txt の storage の節、tools/regress/targets.rb。

## 1. ユーザの決定 (2026-12-21)

1. StopWatch のプレゼン用タイマー (`flash/app/tool/stopwatch_timer.app.rb`/`.toml`) は **StopWatch にだけ**置く。ほかの端末の storage とすべてのランチャー (Retro、Modern の Tab5・P4-Nano・CoreP4X、Linux の sim、ブラウザ版の束、ネイティブ版) から外す。回帰の場面 (tools/regress/scenes/stopwatch_timer.rb、mini-466x466) は動かし続ける。
2. StickS3・AtomS3R (と同じ形で StopWatch) の storage は「基本的に使いたいアプリだけ」。Mini の 3 台は除外の一覧から**許可の一覧**に変える。ファームが開くシステムのファイル、その端末の startup_app とそれが要るもの、その端末で動かす少数のアプリだけ。後から flash/ に足したファイルは、一覧に書かない限り Mini に載らない。
3. Retro・Modern は除外の一覧のまま。タイマー以外、載るものを変えない。

## 2. 作るもの

1. **端末だけのファイルの置き場**: その端末の像にだけ入るファイルを置く場所を作り、タイマーを flash/ からそこへ移す (flash/ に無ければ sim・ネイティブ版・ブラウザ版・ほかの端末には何もしなくても載らない)。回帰の場面のパスを直す。
2. **許可の一覧**: `config/boards/<board>/storage_include.txt` (1 行 1 パス、storage の根からの相対、`#` から後はコメント) があれば、像はそこに書いたパスだけを残す。トップの CMakeLists.txt の storage の段に、一覧があるときだけ効く手順として足す (一覧の無い Retro・Modern は今のまま)。ビルドが作る /etc のファイル (system_conf ほか) は一覧と関係なく残す。flash_local/ の重ねも一覧で絞る。
3. **Mini の 3 台の一覧**: ファームが実際に開くもの (カーネル、遠隔の受け取り・シェル、Asterism、startup_app) をコードで読んで決める。startup_app と、その端末で動かすアプリ。storage_exclude.txt は消し、targets.rb の carries? が一覧を読むようにする。
4. 回帰の道具 (targets.rb など) が許可の一覧を読むこと。

## 3. 確認 (受け入れ)

- Mini の 3 台が作れる: `FMRB_HW_TARGET=STICKS3` / `ATOMS3R` / `STOPWATCH` で `rake build:esp32` (間に `rake clean_all`)。
- 各 Mini の storage の像の空きを、前と後で出す。端末ごとの一覧と、外れたアプリの一覧 (ユーザが戻してと言えるように) を report に。
- ほかの端末は、タイマー以外の中身が変わらない: NARYAv3 と TAB5 の build/storage_root のファイルの一覧を前と後で比べる。
- `rake regress` が通る (`rake wire:check` はその中)。

## 4. 止まる条件 (決めずに返す)

- 場所を空けるために、ユーザがまだ使うかもしれないアプリを外す必要が出た。
- 許可の一覧に、Retro・Modern に効くビルドの仕組みの変更が要ると分かった。
- 見立てと食い違う事実が出た。

## 5. 決まり

- worktree のブランチ (wt/mini-storage) にだけコミットする (規約は fmruby-core/CLAUDE.md、ファイルは名前で足す)。push・マージはしない。
- コミット・文書に IP・ホスト名・busid・手元のパスを書かない。
- 実機は要らない。使うなら StopWatch だけ (BUSID を明示する)。ほかの端末には触らない。
- 終わりに worktree で `rake clean_all` (build/ を消す)。裏で動くものを残さない。
- 記録は report/ms1.md。
