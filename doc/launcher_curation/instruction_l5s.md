# L5s の指示: ストアの「開発中」の印と、参照先の設定 (複数の参照先まで) (目安 90 分)

> 対象: サブ (Opus) | 作業場所: fmruby-core の本体 checkout (y8/patchify)。ストアのリポジトリは worktree
> /home/kishima/fmrb/wt/apps-l1 (family-mruby-apps、feature/bundled-apps) | 2026-12-11

plan.md の L5s の項 (決めたこと込み) を実装する。ユーザの決定: 印は `.app.toml`、古いファームでは開発中のアプリが見えてよい
(一覧のファイルは分けない)、今回は**複数の参照先まで**やる。

## やること

1. **印**: `.app.toml` に `stage = "dev"` (無ければ一般)。family-mruby-apps の tools/registry.rb が registry.json・registry.tsv に
   載せる (tsv は列を末尾に足し、古いファームの読み方 (appstore.app.rb の tsv の split) が壊れないこと)。
   validate (manifest.rb) が `stage` の値を検査する。
2. **ストア (main/ruby/default_app/appstore.app.rb)**: 既定では stage=dev を一覧に出さない。設定「開発中のアプリも出す」が
   on なら出し、行に開発中の印 (文字か色) を付ける。入れ済みの開発中のアプリは設定に関わらず「入れたもの」に出る。
3. **参照先を複数**: 公式 (DEFAULT_BASE) + 利用者が足した一覧。
   - 保存: 今の `/home/appstore_base.txt` (1 行) は読み続ける (あればその 1 つを足した参照先として扱うか、公式の差し替えとして
     扱うかは、今の意味 (公式の代わり) を保つ方で)。複数は新しいファイル (例: `/home/appstore_sources.txt`、1 行 1 URL) に。
   - 一覧はそれぞれから読み、合わせて出す。**同じ app_id は公式を優先**し、他方は出し元を添えて別の行に出す (ユーザ決定の
     案どおり)。行に出し元 (公式以外なら短い名前か host) を出す。入れるとき、入れたアプリがどの参照先から来たかを記録し、
     更新の確認はその参照先で行う。
   - 改ざん検査 (digest) の今の決まりは参照先ごとに同じく効くこと。
4. **設定の画面**: Config (main/ruby/kernel/system_desktop/config_dialog.rb) に「開発中のアプリも出す」の切り替えを足す。
   参照先の一覧の編集 (足す・消す・既定へ戻す) は、URL の文字入力が要るので、Config に文字入力の部品が無ければ
   **ストアのアプリの中の設定の画面**に置いてよい (どちらにしたかと理由を report に)。デスクトップは Retro・Modern とも
   Spinel、ネイティブ版・ブラウザ版は mruby なので、両方で動くこと (Spinel の制約: fmrb-app-new の skill と
   doc/reference の Spinel の注を読む)。i18n (ja/en) も。
5. ブラウザ版でも同じ設定で動くこと (保存先が IndexedDB の /home で残る)。

## 確かめ (これだけ)

- `rake regress`。sim (Retro) で: 開発中の印の付いた試験の一覧 (手元の HTTP の口、CORS つき。asterism_chat の report/c3p.md の
  やり方) を参照先に足し、既定で出ない・設定で出る・同じ app_id の公式優先・入れて更新の確認、を画面で 1 回ずつ。
  Modern とブラウザ版は起動して設定の画面が開くところまで。`rake regress:screens` は最後に 1 回 (エディタの 1 打鍵を含む)。
- 後片付け: 試験で置いた参照先・入れたアプリ・ファイルを消す。

## 止まる条件・範囲

- 既存のアプリ・古いファームのストアが動かなくなる変更 (registry の形を壊す) が要るとき。内蔵 RAM が増えるとき。
  デスクトップの VM プール・Spinel の像が大きく増える (+16 KB を超える) とき。
- 公開の registry (family-mruby-apps の main) は変えない。worktree のブランチにコミットするだけ。ユーザの checkout
  /home/kishima/fmrb/family-mruby-apps は触らない。実機・build/ は触らない。
- コミットは英文、件名 `<種類>(<場所>): <要約>`、Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>。push しない。
  report は report/l5s.md (常体、短く)。終わったら build-linux を既定 (Retro) で作り直し、sim を止める。用語: callback は「コールバック」。
