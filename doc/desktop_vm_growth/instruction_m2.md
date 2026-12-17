# M2 の指示書: 案 A (使い回すのは小さい配列だけ) を入れ、速さを確かめる

> 計画: plan.md。前の段: report/m1.md

## 決まったこと (ユーザ、2026-12-17)

**速さに問題がなければ案 A**: fork の sp_alloc.c で `SP_POLYARR_POOL_KEEP_CAP` を 64 から 8 にし、伸びた配列は payload ごと
返す。速さに問題があれば入れずに、数を添えて返す (ユーザが決め直す)。

## やること

1. **fork を変える**: fmruby-core/vendor/spinel (kishima/spinel、ブランチ fmrb-ext-gc。今 18d9e992) で KEEP_CAP を 8 に。
   fork の試験があれば流す。fork にコミット (push しない)
2. **取り込む**: `ruby components/fmrb_spinel_rt/import_from_fork.rb vendor/spinel` (rakelib/spinel.rake の案内どおり)。
   spinel_rt の写しと IMPORT_INFO が変わる
3. **速さ**: 9 要素以上の配列を作るたびに確保と解放が 1 回ずつ増える。前後を比べる (比較は同じコミットのビルド同士、
   違いは KEEP_CAP だけ):
   - ホストで、配列を多く作る Spinel のコード (デスクトップ・エディタの描き直しに近いもの) の時間か命令数
   - sim かネイティブ版で、デスクトップのアプリの起動・終了と、エディタの 1 画面の描き直し、scroll_lab の仕事の時間
   - 判定の目安: どれも差が揺れの幅の中、または 3% 以内なら「問題なし」。超えるものがあれば入れずに返す
   - 実機 (P4-Nano) で測るのは、上で差が見えたときだけ。使うなら board_power で on、終わったら必ず off
     (`FMRB_HW_TARGET=NARYAv4 FMRB_IMU=1 BUSID=<busid> HOST=<tab5_ip の答え> rake flash:app_sync`、busid は
     `ruby tools/fmrb_remote_usb.rb status` の P4-Nano (1a86:55d3))
4. **メモリ**: M1 と同じ繰り返し (ランチャーから star_well 12 回) で、GC の後の値が一定に収まること。起動直後の値
5. **回帰**: `rake regress`、`rake regress:run` (VM プールの基準が下がるはず。変化を報告に書き、基準の更新は別のコミット。
   更新してよい)、`rake regress:size` (S3・P4、内蔵 RAM が増えないこと)

## 触ってよい範囲

- fmruby-core/vendor/spinel (fork の checkout、fmrb-ext-gc) と fmruby-core の spinel_rt の写し・基準。develop の本体の
  checkout、`git status` でユーザの変更を避ける。`rake clean_all` しない (ESP32 の build/ は NARYAv4 で作ってある)
- push しない (fork も)

## 止まる条件

- 速さに 3% を超える差が出たとき (数を添えて返す)
- 内蔵 RAM が増えるとき
- fork の試験が落ちるとき
- 2 時間を超えるとき

## 決まり

- 報告は日本語の常体で doc/desktop_vm_growth/report/m2.md。plan.md には触らない
- コミット: core は `perf(spinel): ...`・`test(regress): ...`、fork は fork の流儀に合わせる。トレーラは
  `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>` と `Claude-Session: https://claude.ai/code/session_01Ay4JVQtvCrK2E7qBG9KRWK`
- 文書・コミットに busid・IP・ホスト名など実在の値を書かない
- 起こしたプロセスは自分の PID だけで止める (`pgrep -x 名前 -a`。`pgrep -f`・`ps | grep` は使わない)
