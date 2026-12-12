# L5 の指示: Modern のデスクトップを Spinel にする (問題が無ければ)

> 対象: サブ (Opus) | 作業場所: fmruby-core の本体 checkout、ブランチ y8/patchify | 2026-12-10

## 目的

Modern (Tab5・NARYAv4・CoreP4X、と sim の Modern) のデスクトップ (system_desktop) は mruby のバイトコードで動き、
足したコードの分だけ VM プールが増える (L2 のタブで +7.2 KB)。Retro は既に Spinel のデスクトップ
(Rakefile の BOARD_BUILD_DEFAULTS、NARYAv3 だけ `FMRB_APP_ENGINE_DESKTOP=spinel`)。ユーザは「Modern を Spinel にして
問題ないならそれにしてもいい」(2026-12-10)。**問題が無いかを調べ、無ければ切り替える。あれば止まって返す。**

## 1. 調べる (先に report に書く)

- Modern の構成で `FMRB_APP_ENGINE_DESKTOP=spinel` を組む: `rake spinel:gen` と `rake build:linux` (Modern の sim) と
  `FMRB_HW_TARGET=TAB5 rake build:esp32`。通らない所を全部挙げる (doc/app_state/plan.md に「9 件の NoMethodError
  (battery_level・power・linux_settings ほか)」の記録がある。今もそうかを見る)。
- Modern だけにある機能 (電池・電源・Linux のアプリと設定・高解像度の切り替え・640x360・480x480・Asterism・ほか) が
  Spinel のデスクトップで同じに動くか。ネイティブ版 (rakelib/native.rake) とブラウザ版 (wasm) のデスクトップの
  エンジンも読む (どれも mruby の desktop で組んでいるなら、それらを変えるかは別に書く。今回変えるのは ESP32 の Modern と
  sim の Modern。ネイティブ版・ブラウザ版はそのまま)。
- 数: ESP32 の Modern (TAB5 と NARYAv4) の app の区画の空き (今 9% 前後)、内蔵 RAM (DIRAM・regress:size)、
  起動の時間と M1 の内蔵 RAM (sim のログで分かる範囲)、VM プール (regress:run の Modern のデスクトップ)。
  Spinel にするとファームが大きくなり VM プールが減るはず。その大きさを測る。

## 2. 止まる条件 (どれかに当たったら、調べた結果を report に書いて返す)

- 機能が減る・動きが変わる (Spinel で書けない所を削る必要がある、など)。
- Spinel のデスクトップに足りないもの (Spinel から呼べない C の API・Spinel の側の部品など) は、**実装に無理が
  なければ実装してよい** (2026-12-10 ユーザ)。fmruby-core の中 (Spinel 向けの束ね・kernel の口・デスクトップの Ruby) で
  閉じるもの。止まるのは、無理があるとき: Spinel のコンパイラ (vendor/spinel) に手を入れる必要がある、mruby の
  デスクトップとの動きの違いを作らないと書けない、直しが数千行の規模になる、など。
- ESP32 の Modern の app の区画の空きが 5% を切る、または内蔵 RAM (DIRAM の静的・起動後の空き) が増える。
- ネイティブ版・ブラウザ版を巻き込む必要がある。

## 3. 問題が無ければ切り替える

- BOARD_BUILD_DEFAULTS で Modern の機種 (TAB5・NARYAv4・COREP4X、と sim の Modern) の desktop を spinel にする。
  config/build.env のコメントも直す。
- 確かめ: `rake regress`、`rake regress:run` (Modern のデスクトップの VM プールが減ること。基準の更新は親)、
  `rake regress:screens` (Modern・modern-480 のデスクトップ・エディタの 1 打鍵)、`rake regress:size ALL=1` は親が流すので
  TAB5 と NARYAv4 の size だけ (`ONLY=`)。実機は触らない (ユーザが使っている)。

## 範囲

- fmruby-core。デスクトップの Ruby (main/ruby/kernel/system_desktop など) の Spinel 向けの小さな直しはよい
  (動きを変えない)。sdkconfig は触らない。コミットは英文、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。
  push しない。自分のファイルだけ add。
- report は doc/launcher_curation/report/l5.md (常体)。
