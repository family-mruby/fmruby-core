# A4c 指示: 残りの互換と、コピーするだけで動く置き場

計画は plan.md (段 A4c と方針)、経過は report/a1〜a4b.md。fmruby-core・graphics-audio はブランチ
`feature/area512-a4a`、family-mruby-apps はブランチ `area512-compat` の上に積む。この段は主に
App Store の側 (AREA512 互換層と AREA512 ランチャー)。本体を変える必要が出たら止まって返す。

## 作るもの

1. **コピーするだけで動く置き場** (2026-12-06 ユーザ決定):
   - AREA512 ランチャーの一覧に、次の 3 か所の AREA512 のアプリ (main.manifest のあるフォルダ) を出す:
     `/app/usr/*/` (App Store から入れた物)、`/home/area512/` の下、SD の `/sd/area512/` の下
     (どちらも 3 段目まで。`/sd/area512/bomb/` も、AREA512 の SD と同じ並びの `/home/area512/home/game/bomb/` も見える)。
     SD が無い・抜かれた端末で止まらないこと。
   - 一覧から選ぶと、ランチャーに出ない受け手のアプリ (例 `apps/area512_runner/area512_host.app.rb`、
     `launcher_visible = false`) を起動してフォルダを渡す。渡し方はカーネルの既存の経路 (spawn の open_path と、
     受け手の `on_control` に来る `file_selected`。例: `main/ruby/default_app/shell/shell_commands.rb` の
     `spawn_app`、`flash/app/tool/picorabbit.app.rb` の `on_control`、doc/user_extension/assoc)。
     App Store のエントリ (各ゲームの数行の .app.rb) は今の形のまま動くこと。
   - File Manager で `main.manifest` を開いても起動する (関連付け。`/etc/associations.toml` は本体なので、
     ユーザの表 `/home/associations.toml` に足すのか、AREA512 ランチャーが初回に足すのか、案を比べて
     利用者から見た動きが変わらない方を選ぶ。決めきれなければ止まって返す)。
   - 本物の AREA512 のフォルダをそのまま写して確かめる: `tmp/area512/storage/home/game/bomb` などを
     sim の `/home/area512/home/game/` へ (sim の `/home` は `fmruby-core/flash/home/`、git の外)。`.mrb` も
     一緒に写っている状態で動くこと (`.rb` を読む)。
2. **文字**: AREA512 の 14 は Family mruby の 12、24 は 12 を `set_text_size(2)` で 2 倍、10 は A4a で足した
   `:ja` の 10 を使う。C の gem (A4b) の側の字も同じにする。
3. **残りの API**: Area512.run_next (今のアプリが終わったら、渡されたアプリ (フォルダか .rb) を起動)、
   Display の brightness=・console・full_screen、IO のクラスメソッド (`IO.open`・`get_cursor_position`・
   `wait_terminal`・`clear_screen`)、Sandbox の差 (AREA512 の sig と picoruby の物を比べる)、
   File・Dir の差、`Machine.get_hwclock` が sim (POSIX) で NotImplementedError になる件を互換層で受ける。
   端末に無い物 (brightness など) は何もしないか近い物にし、どれをどうしたかを表にする。
4. **AREA512 ランチャー**: `large_memory` を外す。表示名を "AREA512 Launcher"・"AREA512 ランチャー" にする
   (id の area512_runner は変えない)。
5. **道具のアプリ**: AREA512 の Writer・Calc・Scheduler・Slide・Theme を、元のソースのまま App Store の
   エントリにし、動かす (A1〜A3 のエントリと同じ形、LICENSE つき)。
6. **デモ** `area512_tour` に、3. の API の場面を足し、移した API を全部 1 回以上使う (grep で確かめる)。

## 確かめること

- sim (Retro と Modern) で: 3 か所に置いたアプリが一覧に出て起動する、File Manager から起動する、
  道具のアプリ 5 本の主な操作 (Writer で書いて保存し開き直す、Calc で計算、Scheduler で予定を足す、
  Slide を送る、Theme を替えて他のアプリの色が変わる)、tour の全場面。
- Bomb・Solitair・Gallery・Paint が前と同じく動く。
- VM プールを、新しいアプリを含めて表にする (A4b と同じ測り方)。
- family-mruby-apps の `rake`。本体を触ったら `rake regress`。

## 範囲・止まる条件・report

instruction_a4b.md と同じ (AREA512 のソースは変えない、push・マージしない、関係ない作業中の変更はコミットしない、
利用者から見た動きの選択・見立てと違う事実・本体の変更が要る所で止まる)。
report は report/a4c.md。画面の写しは scratchpad の a4c_shots/ と NAS
(手元の共有の置き場)。終わったら sim_down し、
build-linux を既定 (Retro) に戻す。
