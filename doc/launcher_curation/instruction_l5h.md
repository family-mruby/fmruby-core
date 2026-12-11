# L5h の指示: Spinel のデスクトップのプールの上がりを sim で確かめる

> 対象: サブ (Opus) | 作業場所: fmruby-core の本体 checkout、ブランチ y8/patchify | 2026-12-11

L5g (report/l5g.md) で、P4-Nano の Spinel のデスクトップは読み直し 30 回でプールが約 0.75 KB/回上がり、何もしない間も
10 秒で約 0.8 KB 増えた。ゴミ (自動の回収で戻る) か、溜まる物 (戻らない) かを、実機を使わず sim で見分ける。

## やること

1. sim を Modern で、Spinel のデスクトップにして作る (tmp/l5g/l5g_switch_B.patch のうち、デスクトップのエンジンの
   選択と -Os の所。区画の変更は sim に効かないので要らなければ外してよい)。プールの大きさは実機と同じ 1,024 KB。
2. 読み直し (Reload) を **200 回** 自動で回す (tmp/l5g/reload30.py を下敷きに sim_input か fmrb_input.rb で)。
   1 回ごとに system_desktop の VM プールの Used を取る (読み直しのログの rescan done の %、周期ダンプ、または
   sim の ps)。何もしない時間 (10 分) の増え方も見る。
3. 判定: 自動の回収 (L5f の閾値) が走った後に Used が下がるか。200 回の後の Used が、最初の 10 回の後とほぼ同じ
   (目安: +5% 以内) ならゴミ。右上がりが続くなら、何が溜まっているかを調べる (Spinel のヒープの内訳、文字列か
   オブジェクトか、デスクトップの Ruby が持ち続けている物か)。直すのはデスクトップの Ruby だけにし、Spinel の
   ランタイムや fork を直す必要が出たら止まって返す。
4. 比べとして、mruby のデスクトップ (今の既定) でも 200 回の Used の推移を取る (同じ道具で)。

## 止まる条件・範囲

- 既定を切り替えるコミットはしない。Spinel の fork を直さない・push しない。実機を使わない。
- 直しを入れたら `rake regress`。report は report/l5h.md (常体): 200 回の推移の表かグラフの数、判定、溜まる物の正体。
  コミットは英文、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>、push しない。
- 終わったら木の差分を戻し、build-linux を既定 (Retro) で作り直し、sim を止める。用語: callback は「コールバック」。
