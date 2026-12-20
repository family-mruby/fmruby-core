# N5 の指示書: gem の require を速く、入れる道具を丈夫に

## 前提

- report/n3.md の最後の節: P4-Nano で Sinatra の起動 13.5 s のうち約 8 s は、require が load path (gem 9 本の lib) x 拡張子を
  SD の `File.file?` (1 回約 3 ms) で確かめる分。読む本体は 0.9 s
- report/n4.md: gem.json に `lib_files` (lib/ の下の .rb、lib/ からの相対) と `mrb_root` がある。端末で入れる部分は
  main/ruby/default_app/common/fmrb_gems.rb、shell は shell/shell_gem.rb、ストアは appstore/appstore_gems.rb。
  require が SD の gem を見つける口は lib/gems/picoruby-fmrb-const の `__require_more_paths`、探す本体は picoruby-require
  (lib/upstream/patch/picoruby-require に差し込みがある)
- 実機で見つかったこと (report/n4.md の最後の節): 入れる側は 1 ファイルの失敗で止まる (取り直しが無い)。shell の VM のピークが
  1,025,136 / 1,048,576、スタックの空き 2,524 B

## やること

1. **require を一覧から引く**: SD (と内蔵) の gem を load path に足すとき、各 gem の gem.json の `lib_files` から
   「require の名前 → 実際のファイル」の表を 1 回作り、その gem の lib に当たる require は表で引いて `File.file?` を SD に打たない。
   .mrb は gem.json の `mrb_root` が自分の root と同じとき、`lib_files` の .rb と同じ名前の .mrb があるものとして使う
   (無いと分かったら .rb に戻る)。`lib_files` の無い古い gem.json は今の探し方のまま。成功する require の結果 (どのファイルを読むか、
   $LOADED_FEATURES、__FILE__) は今と同じにする
2. **入れる側の取り直し**: 1 ファイルの取り込みが失敗したら、少し待って 2 回まで取り直す。それでも駄目なら今のとおり止まる
3. **shell の gem のメモリ**: 一覧を読むところのピークを下げる (例: 一覧を 1 行ずつ読んで要る行だけ持つ)。ピークとスタックの使用を
   前と後で測る

## 確認

- `rake regress`。sim (またはネイティブ版) で wiki の `compare.rb --app wiki` が 13/13、sinatra_base も同じ
- require の速さ: sim で `require "sinatra/base"` の時間と `File.file?` の回数 (数えられれば) を前と後で
- `rake regress:size` (内蔵 RAM ±0)。`FMRB_HW_TARGET=NARYAv4 FMRB_IMU=1 rake build:esp32` (焼かない。実機は親)

## 止まる条件

- require の結果 (読むファイル・順・$LOADED_FEATURES) が今と変わる必要が出たとき
- 内蔵 RAM が増えるとき、範囲外の変更が要るとき、利用者から見た動きを変える直し方を選ぶ必要が出たとき
- 止まったら report (report/n5.md) に書いて返す

## 作業の決まり

- fmruby-core の本体 checkout (develop)。コミットはファイル名を指定し、規約どおり。push しない。`rake clean_all` はしない。lib/ を直したら `rake clean`
- コメントは ASCII だけ。PC 固有の値を書かない。実機は使わない
- report (report/n5.md): 変えたこと、前と後の数、見立てと違った点、残件
