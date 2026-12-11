# L5g の指示: P4-Nano の実機で mruby と Spinel のデスクトップを比べ直す

> 対象: サブ (Opus) | 作業場所: fmruby-core の本体 checkout、ブランチ y8/patchify | 2026-12-11

L5d (report/l5d.md) で止まった比べを、L5f (Spinel の回収の直し・readdir の stat なし) と R1・R2 (読み直しの刻み・
メモリマップ・.app.toml だけ読む) の後のファームでやり直す。ユーザの決定 (2026-12-11): W2 の後すぐ比べる。
**内蔵 RAM は Spinel のデスクトップの分として 100 B 以内の増えを許す** (L5b の Tab5 +80 B・CoreP4X +88 B は相殺不要)。

## やること

1. 比べる 2 つのファーム (NARYAv4 = P4-Nano、同じコミット):
   - A: 今の既定 (mruby のデスクトップ)。
   - B: Spinel のデスクトップ。L5b の差分 tmp/l5b/l5b_switch.patch (Modern の既定を Spinel・デスクトップの TU だけ -Os・
     P4 の区画 app +1 MB / storage −1 MB) を今の木に当てる (当たらない所は L5b の report 6 章を読んで同じ意味に直す)。
     Spinel は SPINEL_PIN (L5f の fork の手元のコミット 18d9e992b5、push していない) のまま。
2. 焼く: MCP の flash (board の P4-Nano、busid とチップを先に確かめる。USB ホスト PC の上の端末)。区画が変わるので
   **/home を残す焼き方 (keep_home)**。焼いた後も A に戻すときも同じ。シリアルは serial_start を開きっぱなし。
3. 測る: L5d と同じ操作 (L5b の 9 つを 1 巡) で **読み直し (Reload) 30 回**。tab5_* (board: naryav4) で操作する。
   - 読み直しの時間 (デスクトップのログの rescan start → rescan done)、中央値と最大。
   - 10 秒周期のダンプの system_desktop の VM プール (Used・Peak) の推移。30 回で右上がりにならないこと、
     使い切り (out of memory・abort・再起動) が 0 回。
   - ランチャーを開く・タブの切り替え・ファイルマネージャー (L5d と同じ)。
   - stack の high-water、`Guru|abort` 0 件。
4. regress:size で B の DIRAM の増え (100 B 以内か) と、app の区画の空き。

## 受け入れ条件 (B を既定にしてよいかの判断の材料)

- 30 回で使い切り 0、プールが右上がりにならない。読み直しが A の 1.2 倍以内 (目安。超えたら数と理由を書いて返す)。
- DIRAM の増えが 100 B 以内。

## 止まる条件・範囲

- 既定を切り替えるコミットはしない (B は差分のまま残す。切り替えはユーザに聞いてから親が決める)。
- Spinel の fork を push しない。fork の中を直す必要が出たら止まる。
- 端末は終わったら **A (今の既定) に keep_home で戻す**。ユーザのアプリは指示の範囲で止めてよい。
- report は report/l5g.md (常体): A・B の表、プールの推移、見立てと違った点。コミットは report だけ
  (英文、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>、push しない)。build/ は S3 の既定に戻す
  (`ruby tools/regress/size.rb --restore` など L5b の後始末と同じ)。用語: callback は「コールバック」。
