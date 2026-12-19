# D2 の指示書: launcher.rb を、LauncherMixin を開き直す形で分ける

> 計画: plan.md。前の段: report/d1.md (同じ考え方。system_desktop はクラスを開き直した)

## やること (ユーザ決定、2026-12-19)

- launcher.rb (2,227 行、module LauncherMixin) を、d1 の見立てどおり 4〜5 ファイル (各 300〜450 行) に分ける。
  分けたファイルは `module LauncherMixin ... end` を開き直す。新しい module は作らない
- ファイル名は launcher_*.rb にして launcher.rb の後に読まれるようにし、定数は launcher.rb に置いたまま使う
  (読み込みの順は d1 と同じくビルドの決まりのまま。変えない)
- 各ファイルの頭に受け持ちを英語の 1〜2 行で書く。launcher.rb の頭に、分けた形と理由を書く
- 動きは変えない。コードの行は前と後で並べ替えると一致すること (d1 と同じ確かめ)

## 確認

- Spinel の生成物で、前と後の `struct` (デスクトップ) と .o の `size` (text・data・bss) と civ の数を比べる (d1 と同じ手順)
- `rake regress`、最後に `rake regress:run` と `rake regress:screens` を 1 回ずつ

## 触ってよい範囲・止まる条件・決まり

- d1 と同じ (本体の checkout、`rake clean_all` しない、実機なし (ボードは電源を落としてある)、push しない)
- 止まる条件: 大きさが KB 単位で増えるとき、動きが変わる直しが要るとき、2 時間を超えるとき
- 報告は report/d2.md、コミットは `refactor(desktop): ...`
