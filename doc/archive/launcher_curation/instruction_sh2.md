# SH2 の指示: シェルの less を、大きいファイルでも途中から読む形にする

> 対象: サブ (Opus) | 作業場所: fmruby-core の本体 checkout、ブランチ y8/patchify | 2026-12-11

SH1 (report/sh1.md) で cat を直した。less (main/ruby/default_app/shell/shell_commands.rb の cmd_less・read_file_wrapped・
enter_less_mode) はファイル全体を画面幅で折った行の配列にして持つので、452 KB の /help/en.md で VM プールが尽きる見込み。
ユーザの決定 (2026-12-11): **途中から読む形にする** (大きさで断る形にはしない)。

## やること

1. 自作の lib/gems/picoruby-fmrb-filesystem の File に `seek(offset, whence = IO::SEEK_SET)`・`pos`/`tell` を足す。C は
   fmrb_hal_file_seek / fmrb_hal_file_tell を呼ぶだけ。sig/ の rbs に足す (doc 1 行目 111 バイトまで、sig を直したら `rake clean`)。
   picoruby (ESP32・linux・wasm・native) と、Spinel のホストの File があればそちらも同じ名前で (無ければ report に書く)。
2. less は画面に見える分だけ持つ。ページ (または一定の行数) ごとの頭のバイト位置を覚え、見る所を seek して読む。
   前へ戻る・PageUp・先頭・末尾・行への移動・検索があれば、今の操作が全部同じに動くこと (末尾や検索は初回だけ先まで走ってよい)。
   画面幅での折り返し・UTF-8 の途中で切らないこと・CRLF・空のファイル・改行の無い長い行は今と同じ見え方。
3. 位置の表 (覚えるバイト位置) の大きさが、ファイルの大きさに対して小さいこと (目安: 452 KB で数 KB)。

## 確かめ

- sim の Retro と Modern: /help/en.md・ja.md を less で開いて、先頭・末尾・戻る・検索 (あれば) を操作し、終わった後もシェルが応える。
  プールの最大を SH1 と同じ測り方で。小さいファイル数種で、直す前と見え方が同じ。
- `rake regress` (ホストの試験に seek を足せるなら足す)。最後に `rake regress:screens` を 1 回。

## 止まる条件・範囲

- less の操作や見え方が変わる直しが要る。内蔵 RAM が増える。fmrb_hal_file の側 (共有の HAL) の変更が要る。
- 触ってよい: lib/gems/picoruby-fmrb-filesystem (Ruby・C)、sig/、シェルの Ruby。mruby のアプリの土台 (picoruby-fmrb-app) は触らない。
- コミット: 英文 (`feat(filesystem): ...` と `fix(shell): ...` を分ける)、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。
  push しない。report は doc/launcher_curation/report/sh2.md (常体)。終わったら build-linux を既定で作り直し、sim を止める。
