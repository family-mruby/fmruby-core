# C3 の指示: 回帰の道具と配布に CoreP4X を足す

> 状態: 進行中 | 更新: 2026-12-10 | 回帰の道具 (targets・描画の記録・画面の台本) と、リリースの CI・Web Installer・サイトに CoreP4X を足す。実機を使う所 (regress:boot の基準) は親が後で行う

計画は plan.md、これまでの経過は report/c0.md・c1.md・c2.md。CoreP4X は Modern の仲間で、画面は 480x480
(`FMRB_HW_TARGET=COREP4X`、設定は config/system_conf_corep4x.toml・storage_exclude_corep4x.txt・
sdkconfig.defaults.corep4x)。esp-hosted は CoreP4X だけ 2.x の線 (`FMRB_ESP_HOSTED_LINE=2`、最上位の CMakeLists.txt が
`FMRB_HW_TARGET` から決める)。

## やること

1. **回帰の道具の機種の表** (tools/regress/targets.rb の `TARGETS`): `corep4x` を足す。family modern、screen [480, 480]、
   hires nil (fullscreen_hires で切り替えない、plan.md「C0 の後に決めたこと」)、conf・exclude は上の 2 つ、firmware "COREP4X"。
   serial は実機の値 (USB の VID:PID・チップ・リセットの仕方・速さ) を report/c0.md〜c2.md と rakelib/device.rake から拾う。
   分からなければ推測で埋めず、report に「親が実機で確かめる」と書く。表を使う道具 (size・screens・boot など) が
   corep4x をどう扱うかを読み、既定で全部の道具に入れてよいか (時間が延びるもの、size_default など) を判断して report に書く。
2. **描画の記録 (`rake regress`)**: 480x480 の画面で動く場面が記録されるようにする (今は 5 つの profile)。足すなら基準は
   別のコミットにし、変化を report に書く (基準の更新は親が検収する)。
3. **画面の台本 (`regress:screens`)**: Modern の sim を 480x480 で 1 回まわすかを判断する (sim の道具は 480x480 に対応済み、
   tools/regress/sim_run.rb)。時間の延びを report に書く。入れる場合は、上がる・エディタに打てる・アプリが開いて閉じるの範囲で。
4. **リリースの CI** (リポジトリ直下 .github/workflows/release-installer.yml と .github/scripts/stash-core-build.sh): Tab5 と同じ形で
   COREP4X のファームを作って退避し、installer の `firmware/<ver>/fmruby-core-corep4x/` に置く。esp-hosted の 2.x の線が CI で
   正しく選ばれること (依存の解決とロックのファイル、dependencies.hosted2.lock は git に入っていない) を確かめ、
   CI で解決が毎回変わりうるなら report に書く。
5. **Web Installer** (/home/kishima/fmrb/family-mruby/tmp/family-mruby-installer の index.html・scripts/stage-firmware.sh):
   機種の選択に CoreP4X を足す。作業ブランチ `feature/corep4x` を切ってコミットまで (push しない)。
6. **サイト** (/home/kishima/fmrb/family-mruby/tmp/family-mruby.github.io): 機種の説明のページに CoreP4X を足す
   (英語と日本語、今の機種の書き方に合わせる。C6 の拡張が要ること、USB-A だけ使えること、microSD は表示の後に載ること)。
   先に `git fetch` して main に合わせ、作業ブランチ `feature/corep4x` でコミットまで (push しない)。
   `./build.sh` と `ruby scripts/check_links.rb` を通す。

## 触ってよい範囲

- fmruby-core (ブランチ feature/corep4x、本体の checkout): tools/regress、test/regress、rakelib の道具の部分、doc/corep4x。
- リポジトリ直下 (ブランチ feature/corep4x): .github/、doc/release.md (機種の一覧に足すだけ)。
- installer とサイトの checkout: 上の作業ブランチだけ。
- 触らない: ファームのコード (main/・components/)、sdkconfig.defaults、ほかのブランチ、dungeon_tale のブランチ、
  family-mruby-apps。push はしない。

## 確認

- `rake regress` を流し、落ちたものだけ見る。描画の記録の基準を足したら、それだけを別のコミットにする。
- screens を変えたら `rake regress:screens` (変えた族だけ、ONLY= などで絞ってよい)。
- CI の YAML は手元で文法と参照 (スクリプトの名前・環境変数) を読んで確かめる (CI は流さない)。
- installer は `scripts/stage-firmware.sh` を手元の COREP4X のビルドで試せるなら試す。ESP32 のビルドを作るときは
  `FMRB_HW_TARGET=COREP4X rake build:esp32` (build/ を使う。終わったら残してよい)。
- 実機は使わない (電源は切ってある。regress:boot の基準は親が実機で取る)。

## 止まる条件

- 道具の既定に CoreP4X を入れると、ほかの機種の試験の意味や時間が大きく変わるとき (判断材料を書いて返す)。
- 実機が無いと決められない値 (serial の設定など) で、ほかに手がかりが無いとき (推測で埋めずに印を付けて続け、report に書く)。
- 範囲外の変更 (ファームのコード、sdkconfig) が要ると分かったとき。
- 利用者から見た動き (仕様) が変わる直し方を選ぶ必要が出たとき。

## report に書くこと

`doc/corep4x/report/c3.md`: やったこと、各道具の時間の延び、描画の記録の基準の変化、CI と installer の変更の要点、
見立てと違った点、親が実機で行う残り (regress:boot の基準と calibrate、serial の値の確かめ)。
