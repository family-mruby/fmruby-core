# L7a の指示: BASIC の PLAY で、使わない声が鳴り残るのを直す (目安 45 分)

> 対象: サブ (Opus) | 作業場所: fmruby-core の本体 checkout (y8/patchify) | 2026-12-12

report/l4.md 4 章の不具合。和音 (3 声の PLAY) が鳴っている間に 1 声の PLAY を出すと、2・3 声目が止まらず、アプリを終えても残る。
B0 #23 は「再生中の PLAY は置き換える」。

## やること

1. 原因を読む (BASIC の MML (basic_mml.cpp 周り) と、PLAY が音源へ渡す所。アプリを終えたときに声を止める所も)。
2. 直す: 新しい PLAY は、使わない声も止めて置き換える。アプリを終えたら、そのアプリの PLAY の声を全部止める (両方が別の原因なら両方)。
   ツアーの `:R:R` の回避は残す (古いファームでも鳴り残らないため)。
3. 試験: BASIC のゴールデン (rake basic:test) に置き換えの場合があれば足す。

## 確かめ (これだけ)

- `rake regress`。sim (Retro) で report/l4.md の再現 (2 のあと 3。回避の無い 1 声の文字列を小さな試験の .bas で) を
  `ruby tools/fmrb_audio_probe.rb` で 1 回: 3 を出した 2 秒後に鳴り残りが無い (peak が 1 声分だけで、9 秒後に 0)。
  アプリを終えた後に音が無いこと。

## 範囲

- 実機・build/ は触らない。試験の .bas は flash/app/test に置いてよい。push しない。
- コミットは英文、件名 `<種類>(<場所>): <要約>`、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。report は report/l7a.md (常体、短く)。
  終わったら sim を止める。
