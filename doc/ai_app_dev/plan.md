# AI で Family mruby のアプリを作る環境

> 状態: 進行中 | 更新: 2026-12-07 | D0〜D4 済 (D5 は先行の確認のみ) (公開の .deb を Ubuntu 26.04 のコンテナで動かし、family-mruby-apps の MCP サーバ fmrb-apps と skill fmrb-app でアプリを作って画面で確かめられる。ブランチ ai-app-dev、未 push)。family-mruby-apps を clone して 1 つのコマンドで準備すれば、Claude Code がアプリを書き・公開済みの Family mruby で動かして確かめ・端末へ送るまでを回せる。ファームのビルドは要らない。スマホからは Remote Control で同じことができる

## 目的

アプリを作る人が、リポジトリを clone するだけで、AI (Claude Code) と一緒に Family mruby の
アプリを作れるようにする。作者だけでなく、環境を自分で用意できる開発者を利用者に想定する。
教育用 (AI ホスト asterism-tutor) ではなく、開発者が本格的に作るための環境。

## 方針

- **土台は family-mruby-apps** (2026-12-07 ユーザ決定)。アプリを作る場所と App Store に出す場所が同じ。
  skill・MCP の設定・手順書・準備の台本を全部このリポジトリに入れ、clone すれば使える。
- **人ごとの値は git の外**: 端末の IP・登録のトークン・機器の名前は `.env` (gitignore) や各自の設定へ。
  リポジトリと手順書に作者の環境を焼き込まない。
- **ファームのビルドは要らない**: アプリを動かすのは公開済みのリリース。主はネイティブ版 (Linux の 1 プロセス、
  リリースの .deb を root なしで展開して使う)。ブラウザ版・実機 (Wi-Fi の遠隔操作) も使える。
  fmruby-core のビルドの道具 (ESP-IDF・Spinel・docker の sim) には頼らない。
- **作る対象**: Family mruby のアプリだけ。
- **スマホから**: 利用者が自分の PC で `claude remote-control` を動かし、スマホの Claude アプリから操作する。
  作者は WSL の PC で動かす (USB ホスト PC は遅いので使わない、2026-12-07 ユーザ)。
- 手本: AREA512 の area512-app-maker (AI が書く → エミュレータで遊んで確かめる → 端末への入れ方を伝える)。

- **公開は 3.3.0 と同時** (2026-12-07 ユーザ決定): ブランチ ai-app-dev は、runtime/release.env を 3.3.0 にし、
  runtime_up に画面の大きさの引数を足してから family-mruby-apps の main に入れる。README は英語だけ (README.ja.md は作らない)。
- **device_push は店から入れたアプリを上書きしない** (2026-12-07 ユーザ決定): 同じ id が店から入っていれば断って知らせ、
  `overwrite` を付けたときだけ送る。

## 段

- **D0 調べる**: 公開の .deb (amd64・arm64) のネイティブ版で、次ができるか。
  - root なしで展開して動くか。
  - 画面なしで動くか。
  - デバッグサーバ (アプリの起動・一覧・停止)・入力の注入・画面の取得が、リリースのビルドで使えるか。
    配布用の設定で止まっているなら、どう開けるか。
  - 外のフォルダのアプリを起動できるか。
  - 版の確かめ方。

  WSL と素の Ubuntu (コンテナ) で試す。足りない物があれば、本体側で足す物を洗い出す
  (次のリリースに入れる)。
- **D1 道具 (MCP サーバ)** (完了 2026-12-07、report/d1.md): family-mruby-apps に、標準ライブラリだけの Ruby の MCP サーバを置く。
  - 置き場は `.mcp.json` と `tools/`。
  - 道具: ネイティブ版の起動と停止、アプリの起動、画面、入力、ログ、App Store の検査 (`rake validate`)。
  - 中身は family-mruby の fmrb-mcp (tools/mcp) の物を土台にする。写すか共有するかは D1 で決める。
- **D2 作る流れの skill** (完了 2026-12-07、report/d2.md。skill は fmrb-app、sig は `rake setup` で公開のタグから `.work/sig/` に取る): `.claude/skills/` に、頼む → 書く → 動かして画面で確かめる → 直す → 出す、の手順。
  - アプリの書き方の要点を入れる (fmruby-core の .claude/skills/fmrb-app-new の中身と sig から)。
  - 論理は試験で確かめ、画面は撮って見る。VM プールの予算も見る。
  - 型の情報 (sig) をどう渡すかも決める。
- **D3 端末へ送る** (完了 2026-12-07、report/d3.md。P4-Nano で確認、リリースのビルドの pair は 3.3.0 の端末で): Wi-Fi の遠隔操作で端末へ送って起動する。
  - 端末の登録 (pair) とトークンは利用者の手元に置く。
  - App Store への出し方 (PR の下書き) も扱う。
- **D4 スマホから** (完了 2026-12-07、report/d4.md。許可の設定は README の例を各自が足す): WSL で Remote Control を動かし、スマホから一通り回す。
  道具が出した画面がスマホに見えるかを確かめる。
- **D5 他の人の環境で**: 素の Ubuntu (コンテナか VM) で、README の手順だけで clone から最初のアプリの画面まで行けるか。
  時間を測る。

## 受け入れ条件

- 素の環境で、family-mruby-apps を clone して 1 つのコマンドで準備すると、Claude Code に頼んだアプリが
  ネイティブ版で動き、画面で確かめられる。ファームのビルドをしない。sudo は要らないか、要る所が README に書いてある。
- 作者の実在の値 (IP・機器の名前・鍵) がリポジトリに入っていない。
- スマホ (Remote Control) から、頼む → 画面を見る → 端末で起動する、まで回せる。

## 未確定事項

- 公開のリリースで道具が使えない場合の対処 (配布用の設定を変えるか、開発用の版を別に出すか)。
- Windows (WSL 以外)・macOS を対象にするか。
