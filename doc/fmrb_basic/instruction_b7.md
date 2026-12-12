# B7 の指示: Esc を読む、和音の鳴りっぱなしを直す、プログラムの 8 KB の制限を外す

> 対象: サブ (Opus) | 作業場所: worktree /home/kishima/fmrb/wt/basic-b7 (ブランチ basic/b7、y8/patchify から) | 2026-12-10

L4 (doc/archive/launcher_curation/report/l4.md) の BASIC Tour で見つかった 3 点。ユーザの決定 (2026-12-10):

1. **Esc を読む** (副作用が無ければ): 今は Esc の文字がキーの表 (main/drivers/usb/fmrb_keymap.c) にも BASIC の入力の
   割り当てにも無く、INKEY$ で読めない。Family BASIC の流儀 (ESC は CHR$(27) か、ほかの割り当てか) と、Esc を今使っている
   所 (ほかのアプリ・エディタ・デスクトップ・ランチャー・Shell・キーの表を共有するもの) を調べ、**副作用が無い場所で**
   足す (BASIC の入力の割り当てに足すのが安全なら そちら)。副作用が出る (ほかのアプリの Esc の動きが変わる) なら止まる。
   読めたら BASIC Tour (flash/app/basic/basic.app.bas) の終わり方に Esc を足す。
2. **和音の鳴りっぱなし**: 3 声の PLAY が鳴っている間に 1 声の PLAY を出すと 2 声目が鳴ったまま止まらず、アプリを閉じても
   次の 3 声の PLAY まで鳴る。原因を components/basic/core/basic_mml.cpp と音源の側 (APU への送り) で突き止めて直す。
   **アプリを閉じたときに BASIC の鳴らした音が止まる**ことも確かめる (止まらないなら直す)。直ったら BASIC Tour の `:R:R` の
   回避を外す。host の試験で再現できるなら試験を足す。
3. **プログラムの大きさの制限**: basic_config の code_capacity (8192 バイト)・line_capacity (512 行) を外す。案: 固定の大きさを
   やめ、要るだけ伸ばす (アプリの VM のプールから。上限はプールの大きさ) か、十分大きな既定 (例: 64 KB・4096 行) にする。
   変数の領域 (var_data_capacity 8192) も同じ考え方でよいかを見る。FRE など残りの大きさを返す命令・PEEK/POKE の仮想メモリ
   (doc/fmrb_basic/virtual_memory_map.md) との整合を確かめ、Family BASIC のプログラムが今と同じに動くこと。
   メモリ: BASIC のアプリの VM プールの大きさと、Retro (S3) の PSRAM の余裕の中に収まること。内蔵 RAM を増やさない。

## 確かめ

- `rake basic:test` (golden)、`rake test`。足した試験。
- sim での確かめ (音・Esc) は、本体の checkout で別のサブが sim を使っているので、ここではしない。report に「sim で確かめる手順」を
  書けば親が流す。
- worktree の作り方: `git -C /home/kishima/fmrb/family-mruby/fmruby-core worktree add /home/kishima/fmrb/wt/basic-b7 -b basic/b7 y8/patchify`
  (submodule が要るなら init)。終わったら build/ と build-linux/ を消す。

## 止まる条件・範囲

- Esc で副作用が出る。制限を外すと Family BASIC との互換 (FRE の値など) が変わるのを避けられない (案を書いて返す)。
- 触ってよい: components/basic、BASIC の入力の割り当て、(副作用が無いと確かめた場合だけ) キーの表、flash/app/basic/basic.app.bas、
  doc/fmrb_basic (usage・known_differences・reports/b7.md)。
- コミット: 英文 (`fix(basic): ...`・`feat(basic): ...`)、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。push しない。
