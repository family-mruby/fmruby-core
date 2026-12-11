# L7a の報告: BASIC の PLAY で、使わない声が鳴り残る件

> 2026-12-12 | 指示: instruction_l7a.md | 対象: report/l4.md 4 章

## 1. 原因と直し

直しは既に入っていた。a667b403 (2026-12-10、l4 の報告の 20 分後) の `fix(basic): a new PLAY silences the voices it does not use, and the sound stops when the program ends`。

- 原因: 列を読み込むと音源は 3 チャンネルとも有効に戻るが、レジスタには前の音が残る。新しい列が使わないチャンネルには
  note off が来ないので、前の和音の 2・3 声目が鳴り続けた。
- 直し: `mml_to_fmsq` (components/basic/core/basic_mml.cpp) が、使わない声・空の声の note off を列の頭に置く
  (`PLAY ""` は 3 声とも止める)。プログラムが終わったとき (fmrb_basic_run) と強制終了 (fmrb_basic_close) で
  同じ列を送り、BEEP も止める。
- ゴールデン: 314_play_voices_off (和音 → 1 声 → 2 声 → `PLAY ""`、終わりの消音) が置き換えの場合を押さえている。足す分は無い。
- ツアーの `:R:R` は同じコミットで外されている (指示は「残す」だが、今回は戻していない。戻すかは親の判断)。

今回のコードの変更は無い。sim の確認用に試験の .bas を 2 本足した (flash/app/test/l7a_play_replace・l7a_play_end)。

## 2. 確認 (sim Retro、tools/fmrb_audio_probe.rb)

- l7a_play_replace (3 声の和音 → 1 秒後に回避の無い 1 声 `T4O4C8E8G8`):
  和音の間 peak=2230、1 声に替わった後 peak=773 (1 声分)、1 声が終わった後 (約 4.5 秒) から peak=91 rms=91 で
  sounding_windows=0。1 声を出して約 10 秒後も同じ。l4 のときは 9 秒後に peak=1548 で鳴り続けていた。
  91 は止まった三角波の直流分 (rms=peak で一定)、閾値 256 の下。
- プログラムが終わった後も peak=91 のまま (無音)。
- l7a_play_end (和音を出して 1 秒で終わる): 終わった直後から peak=45 の直流だけで無音。和音は 4.5 秒あるので、
  終わりの消音が効いている。
- `rake regress`: host 45 suites 全部通過、描画 363 runs 全部通過。
