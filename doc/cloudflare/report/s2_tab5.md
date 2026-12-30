# S2 の続き: Tab5 の実機での留守番 (2026-12-31)

Tab5 で動かした Long Diary を edge のマシンに預け、Tab5 の電源を切っている間に続きを書かせ、Tab5 に戻した。
Tab5 には `FMRB_LONG_SLEEP=1` の試験用のファームを、アプリの区画にだけ書き込んだ。
配布するファームは変えていない。試験の後、元のファームに戻した。

## 結果

| 項目 | 値 |
|---|---|
| Tab5 が書いたイメージ | 13,910 B (書き込み 28 ms) |
| edge が受け取って起動するまで | 135 ms |
| Tab5 の電源が切れている間に書いた行 | 8 行 (15〜16 秒の間隔、1 行目だけ受け取りの直後) |
| 戻ったイメージ | 14,706 B |
| Tab5 での復元 | 111 ms (VM の用意を除く) |
| 戻った後の Long Diary のメモリ | 445 KB (1 MB のプールのうち) |
| Guru・abort | 0 件 |
| ファームの大きさ | 9,253,552 B (+10 KB)。`app` の区画の空きは 1% |

回数は 1 回。

## 確認していないこと

- **Tab5 の Away が自分で HTTP を送り受けする部分。** 試験の環境では、edge への中継のポートがファイアウォールで
  通っていなかった (接続の時間切れまでは確認した)。イメージは PC が Tab5 から取り出し、Away と同じ形の要求で
  届けた。戻すときも PC が引き取り、Tab5 の `/home/away` に置いて Away に起動させた。
- TLS、預けている間に Tab5 側の時計が合っていない場合、100 KB を超えるアプリ。

## 直した不具合 2 件

どちらも Modern の実機で起きる。ネイティブ版・sim・ブラウザ版・edge では起きない。

1. **イメージの書き出しが断られる** (`method close of Sandbox is a C function that has no name in the baseline`)。
   `FMRB_PICO_AOT` の仕組みが、Checkpoint の基準の表を取った後に `Sandbox#close` を差し替えていた。
   移せるアプリでは、表を取る前に差し替えるようにした。
   Modern の既定で `FMRB_PICO_AOT=1` になった 3.8.0 から起きる。
2. **Tab5 のイメージを、ほかの機種が断る** (`that block calls _bmp_rows, which no class of this build defines`)。
   VM の一番下のフレームに、最後に初期化した gem の Proc が残る。アプリの一番外側の Proc がそれを `upper` に持ち、
   gem のコードがイメージに入っていた。Tab5 で最後になるのは、Tab5 だけにあるカメラの gem。
   表を取る前にフレームの Proc を外すようにした。カメラの gem が入った 3.9.0 から起きる。

`rake regress:checkpoint` の既定の場面は実機を含まないので、どちらも見つからなかった。
