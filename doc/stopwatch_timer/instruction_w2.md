# W2 の指示書: 設定のファイル・音・起動の画面・Console の Map の取り外し

## 前提

- 計画は plan.md、W0〜W3 の記録は report/w1.md。アプリは flash/app/tool/stopwatch_timer.app.rb、
  画面の部品は main/drivers/display_local/board/stopwatch/
- 実機は M5Stack StopWatch (家の USB ホスト PC に local で挿してある。busid は親が渡し、毎回明示する。
  ほかの busid の端末には触らない)。焼くのは worktree の rake の CLI、ログは `fmrb_remote_usb.rb capture|log`、
  ファイルはシリアルのファイル転送 (`fmrb_serial_fs.rb`)
- 本体の fmruby-core の checkout は別の作業が使っている。ビルド・コミットは worktree (wt/stopwatch) だけで行う。
  4 (Console) も fmruby-core の中なので worktree で行う

## やること (2026-12-21 ユーザの決定)

1. **説明つきの設定のファイル**: /home/stopwatch.toml が無いとき、アプリが最初の起動で全部のキーを既定の値で
   書き、キーごとに 1 行の説明 (意味・単位・範囲) を付ける。その後はユーザのファイルで、上書きしない
   (壊れていればキーごとに既定で動き、ログに出す。今と同じ)。/home は空で出荷する (書くのは起動の後)。
   足す設定:
   - 知らせる時刻を複数 (`warn = [{min = 5, color = "yellow"}, {min = 1, color = "orange"}]` の形。
     古い `warn_min` も効くままにする)
   - 振動の回数と長さ (知らせごとと 0 のとき)
   - 色 (動いている・知らせ・超過・止めている)
   - 0 を過ぎても数え続けるか
   - 起動したときに選ばれている時間
   - 音: 鳴らす・鳴らさない (既定は鳴らさない)。知らせと 0 で短く鳴らす。音量
   Family mruby Console の Files で、設定のモードのときに /home/stopwatch.toml を開いて直して保存できるかを
   Console のコード (tools/web) と BLE のファイルの決まりを読んで確かめ、ユーザがすることを report に書く
2. **音**: ES8311 (I2C 0x18)・I2S (MCLK G18・BCLK G17・LRCK G15・データの向きは M5 の資料で確かめる)・
   アンプ AW8737A (M5IOE1 PYG10)・codec の電源 (M5IOE1 PYG3)。アプリが鳴らせる一番小さい道 (高さ・長さ・音量)。
   既存の Ruby の API に合うものがあればそれを通す。鳴らしていないときはアンプと codec の電源を切る。
   StopWatch だけ。大きな仕組み (APU の道、大きな gem) が要るなら止まって、選択肢と費用を返す
3. **起動の文字の画面**: 丸い画面の端で切れている。何が描いているかを見つけ、StopWatch では出さないか、
   丸の中に収まる短い文にする (設定のモードの画面の内側の四角と 2 倍の文字に倣う)。小さい変更を選ぶ。StopWatch だけ
4. **Console の Map のタブを外す** (tools/web の index.html・js・css・README・試験)。先にリポジトリを grep して、
   Console の地図の形 (JSON・BIN) やタブに頼っているもの (読むアプリ、案内する文書) を一覧にして report に載せる。
   古いコードは残さない。ほかのタブが動くこと (tools/web/test の試験を流す)。公開サイトの写し
   (tmp/family-mruby.github.io) には触らない (リリースのときに直す)

## 確認

- 実機: 設定のファイルが無い状態で起動するとファイルができ、中身が説明つきの既定であること (シリアルのファイル
  転送で読む)。書き換えて起動し直すと反映されること。音を鳴らす設定で知らせ・0 のログが出て、codec と
  アンプが入って切れること (ログ)。耳と目で見る所はユーザに頼む (何を頼むかを report に)
- `rake regress` (最後に 1 回)。Console は tools/web/test の試験

## 止まる条件

- 音に大きな仕組みが要るとき (選択肢と費用を返す)
- ほかの端末の動きを変える必要が出たとき
- 既存のアプリが動かなくなる土台の変更が要るとき

## 作業の決まり

- コミットは話題ごとに分け、ファイルを名前で指定し、規約どおり。push・マージはしない
- コメントは ASCII。IP・ホスト名・busid・手元のパスをコミットと文書に書かない
- 端末に置いた試験のファイルは消す。/home/stopwatch.toml は最後に 1 回消し、ユーザの次の起動で
  最初の起動の作成が見えるようにする
- 終わったら report/w2.md。worktree の build/ は `rake clean_all` で消す。capture を止め、裏の仕事を残さない
