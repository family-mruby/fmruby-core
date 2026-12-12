# 小さな残り A (道具と文書、sim なし) の指示 (目安 45 分)

> 対象: サブ (Opus) | 作業場所: fmruby-core (y8/patchify)・ルート (launcher/curation)・ストアの worktree /home/kishima/fmrb/wt/apps-l1 | 2026-12-12

ユーザの指示「小さな残りをやってからリリース」。sim・build-linux/・build/・実機は別のサブが使うので触らない (試験はホストだけ)。

1. **L6 の名指しの残り**: ルートの tools/fmrb_rd_fs.rb の EXTRAS (walk_scroller)、MCP の tab5_fs の description と tools/mcp/README.md、
   lib/ の注釈 (fmrb-toml.rb の例のパス・fmrb-app.rb)、test/regress/fixtures/launcher_index の 1 行、boot_log_test ほか report/l6.md 5 章のもの。
   ストアへ移したアプリの名前で本体の物を指している所を、今の物に直すか消す (lib/ を直したら `rake clean` は親がまとめてやる。書くだけでよい)。
2. **keep_home の控えを軽く**: /app/usr の控えで、焼く像 (build/storage_root か merged_root) に同じ app_id・同じ版の物があるアプリは取らない
   (書き戻しの決まりでどうせ像の物が勝つため)。シリアル・WiFi・read_flash の 3 経路 (FmrbAppUsr に寄せてある)。ホストの試験を足す。
3. **MCP の flash に busid**: tools/mcp の flash に `busid` (USB ホスト PC の端末を名指し) を足し、rake の BUSID= と同じに渡す。
   description・README・selftest。
4. **KEY_KP_ENTER を公開済みの 2 本へ**: ストアの worktree の area512_runner・lottery で Enter を見ている所にテンキーの Enter を足し、
   版を上げ、app_min_os を 3.5.2 に (定数が 3.5.2 から)。`rake registry`・`rake`。

確かめ: ホストの試験 (test/serial_fs、rd_fs の試験、tools/mcp/selftest のうち sim を使わないもの)、`rake test`。push しない。
コミットは英文、件名 `<種類>(<場所>): <要約>`、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。report は report/s9a.md (常体、短く)。
