# L1b の報告: 本体からストアへ写す道具と、RoboExplorer の手引き

> 状態: 完了 (残件あり、7 章) | 更新: 2026-12-10 | family-mruby-apps は worktree `/home/kishima/fmrb/wt/apps-l1` の feature/bundled-apps に 1 コミット (3d37ae3)、fmruby-core は y8/patchify に 2 コミット (4e82fc98 コメントだけ、とこの report)。push していない

## 1. 道具

`family-mruby-apps/tools/from_core.rb` (Ruby、標準ライブラリだけ)。rake から流す。本体の場所は `FMRB_CORE`
(か `--core DIR`) で渡す。

```
FMRB_CORE=<fmruby-core> rake from_core:check   # 違うファイルを並べる。何も書かない (違えば終了コード 1)
FMRB_CORE=<fmruby-core> rake from_core         # apps/<id>/ を書き直す
rake registry                                  # 縮小の絵と一覧 (いつもどおり)
ruby tools/from_core.rb [--check] [--core DIR] [id ...]   # 一部のアプリだけ
```

- **表** (ファイルの先頭の `APPS`): アプリごとに、本体での場所 (`script:` 1 ファイルのアプリ、`dir:` フォルダのアプリ)、
  持ち込む共有の素材 (`files:`、フォルダごとも可)、写さない物 (`skip:`)、ランチャーのアイコン (`icon:`)、
  そのアプリだけの置き換え (`subst:`)、ストアにしか無い物 (`keep:`)。
- **共通の変換**:
  - 主のスクリプトと .app.toml を `<id>.app.<ext>` に改名 (sample_11_shoot → basic_shoot など)。
  - 本文 (.rb .py .toml .json .md .bas ...) の中で、表の全アプリの本体での場所 (`/app/game/rpg_demo`、
    `/app/demo/piano.app.rb`、部品のフォルダ `/app/modern/chat` など) を `/app/usr/<id>/...` に置き換える。
    アプリごとの `subst` (共有の素材の場所) を先に当てる。長いものから当てる。
  - アイコンは `<id>_icon.icon`・`.png` にし、.app.toml の `icon =` を書き換える (ストアは `<id>.png` を店の絵に使う)。
  - スクリプトの先頭の `#---fmrb` の塊 (talk_board・talk_client) は .app.toml へ移し、スクリプトからは消す
    (ストアの validate は塊と .app.toml の二重持ちを止める)。
  - **.app.toml の `# Keys the store reads.` の行から後ろはストアの物**として今の apps/<id>/ のものを残す
    (版・説明・app_files・app_requires はストアで直す)。この塊が無い新しいアプリは止まって、手で 1 度書くよう言う。
  - 店の絵 `<id>.png`・縮小 `<id>.thumb.png`・表の `keep` (robo_explorer の README.md・README.ja.md、MIDI の
    CREDITS.md 2 つ) は触らない。道具が作らず表にも無いファイルは「left alone」と出すだけで消さない。
- **コメントの ASCII**: 書く前に、出来上がる .rb・.py・.toml のコメント (行頭の # と行末の #。文字列の中の #、
  `#{}` の中は数えない) に ASCII でない字があれば、全部を並べて何も書かずに止まる。翻訳はしない。直すのは本体。
- README (英語) に「Apps that come from the firmware」の節を足した。

## 2. 作り直した結果と L1 の手の写し

27 本 (L1 の 24 本 + 後から足した 3 本) を道具で作り直し、L1 の手の写しと比べた。違いは次の 3 ファイル (2 種類) だけで、
どれも道具の方を正とし、手の写しを作り直した (コミット済み)。

| ファイル | 違い | 正とした方 |
|---|---|---|
| midi_apu.app.rb の冒頭のコメント | 手: 「play a .mid from this app's folder」、道具: 「from /app/usr/midi_apu」 | 道具 (場所がそのまま書いてある方が正確。本体の書き方に揃う) |
| robo_explorer の my_pilot.rb・.py の 1 行目 | 手引きの場所の案内を足した (3 章) | 道具 (本体を直した) |

ほかの手の変換は表で再現した。

- 再現のために表へ書いたもの: midi_apu のコメントの「(/app/tool/smf_player)」→「(smf_player in the store)」
  (別のアプリの場所なので /app/usr/ にすると入っていないときに嘘になる。手の写しの言い方を残した)。
- MIDI の CREDITS.md (smf_player/midi/・midi_apu/) は本体に無く L1 でストアに書いた物なので `keep` にした。
- 道具の側の直し: 部品のフォルダを持つ 1 ファイルのアプリ (ai_helper・chat) の require の場所を置き換えて
  いなかったので、`files` の部品のフォルダも共通の置き換えに入れた。

確認: `rake from_core:check` が「27 apps, the same as the firmware's tree」。`rake` (selftest 49・runtime_test 6・
validate 34 apps・check_registry) が通る。

## 3. コメントの日本語の扱い

決めたこと: **本体のコメントを英語にする**。道具は訳さず、ASCII でなければ止める。本体を直したもの
(y8/patchify 4e82fc98、コメントだけ。コメントの行を除いた中身が前と同じことを見た) は L1 で手で直した英文を本体へ戻したもの:

- game/mahjong の mahjong.app.rb (5 行)・mahjong_panels.rb (14)・mahjong_replay.rb (2)・mahjong_title.rb (1)・mahjong_xl.rb (1)
- game/othello/othello.app.rb (1)
- game/robo_explorer の robo_pilot.app.rb (1)・my_pilot.rb・my_pilot.py (日本語の手引きを英語に)

コードの文字列の日本語 (画面の言葉) はそのまま (決まりはコメントだけ)。

## 4. RoboExplorer の手引き

- README.md・README.ja.md は L1 から app_files に入っていて、`/app/usr/robo_explorer/` に配られる。.md は
  associations.toml で PicoRabbit+ に関連付いているので、ファイルマネージャーで開けば読める。
- my_pilot.rb・.py の先頭で案内する (本体で直し、道具が場所を写す):
  `# The robot's brain: the only file you write. The guide is README.ja.md`
  `# (Japanese) or README.md in /app/usr/robo_explorer/ (open it from the File Manager).`
- README.ja.md・README.md の冒頭に、端末での置き場所と開き方を書いた。
- アプリの画面は変えていない (動きを変えない範囲)。

## 5. 範囲の追加 (Kamon・Talk Board・Talk)

親からの指示で、像から外した 3 本 (fmruby-core 285cb078) も表に入れた。

| id | 元 | app_category | 説明 |
|---|---|---|---|
| kamon | demo/kamon.app.rb (.app.toml あり) | education | 家紋を描く |
| talk_board | demo/talk_board.app.rb (塊だけ) | demo | 伝言板。**もう 1 台の端末が要る**と説明に書いた |
| talk_client | demo/talk_client.app.rb (塊だけ) | demo | 伝言。同上 |

app_env は 3 本とも `["retro", "modern"]`、app_min_os は他と同じ "3.5.2"。店の絵は 3.5.1 の runtime (別の名前・ポート。
ユーザの fmrb-apps-runtime には触っていない。後で止めた) で撮った。Kamon は Window そのまま、Talk Board・Talk は
**つながっていない状態の画面** (ルータが無い) で、仮。hello の wasm アプリはストアに入れていない。

## 6. release.md に足す行の案 (直していない)

「1. 準備」の終わりに:

> 7. **ストアの写しを本体に合わせる** (family-mruby-apps): `FMRB_CORE=<fmruby-core> rake from_core:check` で、
>    像から外したアプリ (tools/from_core.rb の表) が本体と同じかを見る。違えば `rake from_core` で写し、変わったアプリの
>    `app_version` を上げ (要れば `app_min_os` も新しい版に)、`rake` を通して PR にする。merge はファームのタグの後。

## 7. 残件

1. **本体に README が無い**: my_pilot は「README.ja.md・README.md がこのフォルダにある」と案内するが、本体
   (flash/app/game/robo_explorer) には無い (ストアだけの物)。ブラウザ版・sim では案内先が無く、日本語の手引きも
   見られない (コメントが英語になったため)。README.md・README.ja.md を本体に置けば道具が写す形にできる
   (表の `keep` から外すだけ)。今回はコメントだけの範囲なので置いていない。置くかはユーザが決める。
2. **店の絵の仮**: talk_board・talk_client はつながっていない画面 (L1 の weather などと同じ)。
3. Kamon は ksbmyk さんの p5.js のスケッチの移植 (コードの冒頭と画面に出典)。ライセンスは他と同じ MIT と書いた。
   元のスケッチの扱いとして問題ないかはユーザが見る。
4. 直下の tools の fmrb_rd_* の例は Kamon を起こす (e374845) が、Kamon も像から外れた。例の付け替えが要る (上のリポジトリ、
   範囲外)。
5. 本体の 4e82fc98 の後で `rake regress` は流していない (本体の checkout では別のサブが sim を使っているため。
   コメントだけの変更で、ruby -c と py_compile は通した)。
