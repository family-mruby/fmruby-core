# N3 の指示書: 本物の rack・Sinatra を端末で動かす

## 前提

- fmruby-web では、本物の rack 3.2.9・Sinatra 4.2.2 ほかがブラウザの VM で動いている (fmruby-web の doc/report/r0〜r3、
  web/gems.json・web/gems.rb (版と sha256 の固定、ライセンスの確かめ)、build_config/gems.rb (VM に足した gem))。
  端末の VM には、そこで足した物 (mruby-regexp・mruby-struct ほか、picoruby-cruby-compat) の一部が無い
- 端末側の今の Web アプリは N1 (report/n1.md): 小さな Rack の層 picoruby-fmrb-rack と待たない HTTP サーバ、`rack = "config.ru"` の .app.toml
- アプリの VM はページで伸びる (doc/vm_mem_pages、1 本 6 MB まで)。P4-Nano の PSRAM の内訳は doc/reference/psram_budget.md
- ユーザの決定 (plan.md の「N3 の決定」):
  1. **picoruby-cruby-compat は fmruby-core の lib/gems を正にする**。fmruby-web の lib/gems から移し (履歴は git mv できないので、
     移した元のコミットを本文に書く)、fmruby-web の build_config/gems.rb は隣の fmruby-core (`FMRB_CORE_DIR`、既定は隣) から取る。
     fmruby-web の `rake test:rack` が通ることを確かめる
  2. **rack・Sinatra ほかの gem 本体は SD に任意で入れる**。storage の像には入れない。入れ方 (道具) と置き場所 (例 `/mnt/sd/lib/ruby/`) を決め、
     その場所があれば require の探す先に入る形にする。入れる中身は fmruby-web の gems.json の版と sha256 で固定したもの
     (取り方は fmruby-web の web/gems.rb を使うか合わせる。gem のソースはリポジトリに入れない)

## やること

1. 端末の VM (linux・native・esp32p4 の build config) に、本物の rack・Sinatra に要る gem を足す。名前を呼んだときだけ用意する遅延の gem
   (FMRB_LAZY_GEMS) にできるものはそうする。足す前に、Regexp を持ってくることで既存のアプリや Spinel のカーネルに効く所が無いか確かめる
2. picoruby-cruby-compat を移す (上の 1)
3. SD に gem を入れる道具と、require の探す先 (上の 2)。`require "sinatra"` が SD の gem を読む
4. 見本: fmruby-web の Sinatra の見本 (Wiki など、web/demos) と同じ config.ru を端末用のフォルダにし、sim とネイティブ版で動かす。
   見本のフォルダは flash/ に入れてよいが storage の像からは外す (どこに置くかは report に書く。SD か WiFi で送って使う)
5. fmruby-web の 3 か所の比べ (test/rack) と同じ要求を sim で投げ、CRuby の rackup と同じ答えになるか確かめる (N1 の道具を使う)

## 測ること

- sim (32 ビットでない) とネイティブ版で: `require "sinatra"` までの時間、VM の使用量 (ページ数)。ソースから読むのと .mrb にしたのとの両方
- ファームの大きさの増え (`idf.py size-components` か `rake regress:size`。内蔵 RAM が増えないこと)
- 実機 (P4-Nano) では親が測る。サブは実機を使わない

## 確認

- `rake regress` と、VM に gem を足すので `rake regress:run` (VM プールの比べ) と `rake regress:size` を流し、落ちたものだけ見る
- fmruby-web の `rake test:rack`
- `FMRB_HW_TARGET=NARYAv4 FMRB_IMU=1 rake build:esp32` が通ること (焼かない)

## 止まる条件

- 既存のアプリの動きや、アプリの VM の量が目に見えて変わるとき (regress:run の基準を外れる)
- 内蔵 RAM が増えるとき
- Sinatra の読み込みが 6 ページ (6 MB) に入らない見込みのとき (測った数を持って止まる)
- 利用者から見た動きが変わる直し方を選ぶ必要が出たとき、範囲外の変更が要ると分かったとき
- 止まったら report (report/n3.md) に状況を書いて返す

## 作業の決まり

- fmruby-core と fmruby-web の本体 checkout。コミットはファイル名を指定し、規約どおり (fmruby-core/CLAUDE.md)。push しない
- `rake clean_all` はしない。lib/ を直したら `rake clean`
- 公開リポジトリのコードのコメントは ASCII だけ。PC 固有の値 (IP・ホスト名・手元のパス) を書かない
- report (report/n3.md): 変えたこと、測った数、見立てと違った点、残件
