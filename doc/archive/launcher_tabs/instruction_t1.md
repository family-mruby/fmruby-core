# T1〜T3 の指示: タブを app_category で決め、◀▶ で切り替え、ストアの値を合わせる (目安 75 分)

> 対象: サブ (Opus) | 作業場所: fmruby-core (y8/patchify)、ストアの worktree /home/kishima/fmrb/wt/apps-l1 (feature/bundled-apps) | 2026-12-12

plan.md (この dir) の方針・表・決定どおり。ユーザの手直しの元は doc/archive/launcher_curation/category_draft.md。

1. **T1**: flash/app の本体のアプリの .app.toml に表の app_category を入れる (無いファイルは作らない。.app.toml の無いアプリは
   ディレクトリの規則で決まるので、表と合うかだけ見る)。launcher.rb の lnc_tab_of を、エントリの app_category (スキャンで
   .app.toml から読む。launcher_index のキャッシュに載せるなら版を上げる) で決めるように変え、無ければ今のディレクトリの規則。
   education は demo、stamp は出さない。ストアで入れた物 (/app/usr) は種類のタブと Store の両方に出す。アプリが無いタブは出さない。
   タブの名前と並びは表 (i18n に Develop・Media・Devices・Langs を足す)。数字キー 1〜9。
2. **T2**: タブの行に ◀▶ を足す。◀▶ は前・次のタブへ (PageUp/PageDown と同じ、端で一周)。行に収まらないときは、選んだタブが
   見えるように行を自動で送る。Retro 320・Modern 426・640・480x480 で収まり方を見る。
3. **T3**: ストアの worktree で、表と違うアプリの .app.toml の app_category を直し、版を上げる (education → demo、AREA512 Launcher
   → tool、Talk Board・Talk Client・Weather → tool など。stamp は stamp のまま)。`rake registry`・`rake`。push しない。

## 決まり

- デスクトップの VM プール・内蔵 RAM を増やさない: タブの表・category の対応はリテラル (定数の Array・Hash をプールに置かない。
  今の lnc_tab_of のコメントの理由)。デスクトップは Spinel でも動く (regress:spinel)。
- 確認 (これだけ。ルートの CLAUDE.md「時間も資源」): `rake regress` (ランチャーの描画の記録の変化は意図したものだけ見て、基準は別
  コミット)、`regress:spinel`、`regress:run` を 1 回 (デスクトップのプールの比較)。sim の Retro と Modern で、タブが表どおりに並び、
  ◀▶ で全部に行け、ストアで入れたアプリ (sim でストアから 1 本) が種類のタブと Store の両方に出ることを 1 回ずつ画面で。
- 止まる条件: 既存のアプリやユーザが書いたアプリが、ランチャーから見つからなくなる変更が要るとき。表と食い違うアプリが見つかり
  どこに入れるか決められないとき (report に書いて返す)。
- push しない。コミットは英文、件名 `<種類>(<場所>): <要約>`、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。
  report は report/t1.md (常体、短く)。終わったら sim を止め、build-linux は既定 (Retro) に戻す。
