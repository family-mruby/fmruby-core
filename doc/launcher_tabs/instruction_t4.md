# T4・T5 の指示: ランチャーの大きさを画面に合わせる・入れたら自動で読み直す・Reload をアイコンに (目安 75 分)

> 対象: サブ (Opus) | 作業場所: fmruby-core (y8/patchify) | 2026-12-12

plan.md (この dir) の T4・T5 の節どおり。T1〜T3 の結果は report/t1.md (タブの行は今 300 px の固定の幅で、英語約 354 px・
日本語約 280 px なので送りが要る。T4 で幅が広がれば送らずに収まる画面が増える)。

1. **T4**: LAUNCHER_W・LAUNCHER_H・LAUNCHER_ICON_COLS と、そこから計算している定数 (LNC_TABS_W など) をインスタンス変数にし、
   メニューバー・タスクバーを除いた領域の 8 割ほどを目安に、アイコンの升の倍数で決める。Retro 320x240 は今とほぼ同じ。
   画面の大きさが変わったとき (画面のモードの切り替え・resize) に作り直す。
2. **T5 自動の読み直し**: ストアで入れた・消した後に、ランチャーが 1 回だけ読み直す。知らせ方は既にある仕組みを読んで選ぶ
   (desktop と app の間の既存の知らせ、またはランチャーを開く・前に出すときに launcher_index が消えていれば読み直す)。
   ストアの「Right-click the launcher to rescan」の文言を直す。
3. **T5 Reload のアイコン**: タイトルバーの「Reload (F5)」の文字のボタンをやめ、閉じるボタンの左にアイコンで置く。
   **閉じるボタン (塗った丸) と形で区別が付くこと** (ユーザ): 丸い矢印 (開いた輪と矢じり) を線で描く。F5・右クリックは残す。

## 決まり

- デスクトップの VM プール・内蔵 RAM を増やさない (定数の Array・Hash をプールに置かない)。デスクトップは Spinel でも動く。
- 確認 (これだけ。ルートの CLAUDE.md「時間も資源」): `rake regress`、`regress:spinel`、`regress:run` を 1 回。sim で Retro・
  Modern 426x240・Modern 640x360 (fmruby-core/flash/etc/system_conf.toml の display_width/height を一時的に書き換え、終わったら戻す)
  を 1 枚ずつ、ランチャーの大きさとタブの行とアイコンを見る。ストアで 1 本入れて消し、ランチャーが自動で読み直すことを 1 回。
  入れるのは公式の一覧の小さいアプリ (hello_store など) にし、終わったら消して /app/usr を元に戻す。
- 止まる条件: 利用者から見た動きが表の決定から外れる選択が要るとき (report に書いて返す)。
- push しない。コミットは英文、件名 `<種類>(<場所>): <要約>`、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。
  report は report/t4.md (常体、短く)。終わったら sim を止め、build-linux は既定 (Retro) に戻す。
