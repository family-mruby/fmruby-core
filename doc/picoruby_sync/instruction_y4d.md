# Y4d の指示: メソッドキャッシュ・rand・Headless 2 機種の区画

> 状態: 完了 | 更新: 2026-12-08 | report/y4d.md。 ユーザが Y4a の後に決めた 3 つを入れる (plan.md「決まったこと (Y4a の後)」)

計画は plan.md、測定は report/y4a.md (4 章と 5 章)、直前の段は report/y4c.md。

## やること

1. **ESP32 のメソッドキャッシュを 64 件にする**。y4a.md のとおり、新しい mruby は ESP32 の設定
   (CONSTRAINED、`MRB_NO_METHOD_CACHE`) ではキャッシュが無く、古い版より遅い。64 件のキャッシュを入れる
   (picoruby-mruby の mrbgem.rake の上書きと ESP32 の build config。CMake の側の MRB_* の定義も揃える:
   「rake/CMake で MRB_* 定義を揃える。ずれると GC クラッシュ」)。sim・ネイティブ版・ブラウザ版は今の設定
   (256 件) のまま。VM ごとの増え (mrb_state) を測って report に書く。実機の速さの前後は Y4b で測る。
2. **引数なしの `rand` を小数に揃える**。mruby-random (CRuby と同じ: 引数なしは 0 以上 1 未満の Float) を、
   ブラウザ版を含む全端末に入れる。Y2a で入れた「picoruby-rng を picoruby-random の後に初期化して整数の意味を保つ」
   手当て (build config の add_dependency) は外す。`Random`・`Array#shuffle`・`Array#sample` が全端末で使えることを
   sim で確かめる。picoruby-rng は残す (アプリが RNG を直接使っている)。sig (`sig/*.rbs`) と、アプリ向けの文書
   (family-mruby-apps の app-guide・skill の「無いもの」など、fmruby-core の中の文書) に rand・Random の記述があれば直す
   (family-mruby-apps の側は report に書くだけにし、直さない)。
3. **ATOMS3R・STICKS3 の区画を見直す**。デスクトップとしての利用は想定しないので、ユーザ用のファイルシステム
   (storage) を減らしてアプリの区画を広げてよい (ユーザ許可)。
   - 今の区画表 (config/ の partitions) と、Headless の 2 機種の storage の像に入るもの (追跡されている flash/ と
     config/storage_exclude_*.txt) を読み、storage の像がそれでも入る大きさにする。
   - アプリの区画の空きの目安は、Retro (NARYAv3) と同じ 13% 前後か、それ以上。
   - doc/flash_layout の記述と、リリースの手順で「区画が変わった」ことを書く所 (family-mruby/doc/release.md の
     Before you update) に要る情報を report に書く (release.md は直さない)。
   - 区画を変えると、この 2 機種は次に焼くとき全体の書き直しが要る (keep_home / Web Installer)。report に書く。
4. 確認:
   - `rake regress`
   - `rake regress:size ALL=1 FIRMWARE_ONLY=1`: 内蔵 RAM が増えていないこと、2 機種の区画の空き
   - 2 機種は storage の像まで作れること (この PC の git 外のファイルを除いた状態で。除き方は道具の既存の口を使うか、
     作れないなら理由を書く)
   - sim (Retro・Modern) で `rand`・`Random`・`shuffle` を一時的な試験アプリで確かめる (コミットしない)
   - `rake regress:checkpoint WEB=0` (Random の状態が checkpoint で運べるか。運べないなら、前と比べて運べるものが
     減ったかを見て、減ったなら止まる)

## 触ってよい範囲

- fmruby-core の feature/picoruby-sync: lib/upstream (build config・patch)、config/ (区画表、Headless の 2 機種のもの
  だけ)、components/picoruby-esp32/CMakeLists.txt、sig、doc (picoruby_sync・flash_layout・regression)。
- sdkconfig と sdkconfig.defaults は**編集禁止**。区画表の切り替えが sdkconfig でしかできないなら止まって提案にする。
- fmruby-graphics-audio・上流の写し・実機は触らない。family-mruby-apps は読むだけ。

## 書くもの

- `doc/picoruby_sync/report/y4d.md`: 3 つそれぞれの中身と測った値、区画の前後の表、文書の直し、残件 (Y4b・リリースへ)。
- コミットは feature/picoruby-sync に。規約は fmruby-core/CLAUDE.md。push はしない。

## 止まる条件

- 内蔵 RAM が増えるとき。
- sdkconfig を変えないと区画を変えられないとき。
- checkpoint で前は運べたものが運べなくなるとき。
- 利用者から見た動きが、決まった 3 つ以外で変わるとき。
- graphics-audio・実機・sudo が要るとき。
