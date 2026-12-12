# L2b の報告: ストアの入口を「＋ストア」だけに、ランチャーの削除でも依存を聞く

> 状態: 完了 | 更新: 2026-12-10 | fmruby-core は y8/patchify に 3 コミット (機能・回帰の道具・report。push していない)

## 1. ストアの入口

- ランチャーの一覧 (どのタブも) から組み込みの「App Store」(「アプリの店」) を外した。`builtin_apps` が
  `default/appstore` を飛ばす。ストアへは各一覧の最後の「+ Store」(「＋ストア」) から入る。
- 組み込みの一覧 (`builtin_app_catalog`、desktop_common.rb) は変えていない。キーボードだけのデスクトップ
  (system_desktop_keys.app.rb) は今までどおり App Store を出す。
- デスクトップのアイコン: 既定の組 (/usr/share/desktop/desktop.toml) に App Store は無い。ユーザが置いた
  `default/appstore` のアイコン (「+ Store」の項目で D・Add to desktop を選ぶと置ける) は、ランチャーの一覧に無くても
  組み込みの一覧から名前と絵を引く (`desktop_builtin_entry`、desktop_icons.rb)。sim の Retro で置いて「App Store」の
  アイコンが出ること、外せることを見た。
- 回帰の場面: `test/regress/screens/15_launcher.rb` の launcher_add_desktop が「組み込み 3 つの後の 10 番目」で Kamon を
  選んでいたので、組み込み 2 つの後の 9 番目 (下・下) に付け替えた。

## 2. 削除で依存を聞く

- ランチャーの Delete (メニュー・Delete キー) で /app/usr/<id> を消すとき、ほかの入っているアプリの .app.toml の
  `app_requires` が <id> を挙げていれば、ストアの削除と同じ問いを出す:
  「Remove <名前>?」「Installed app using it:」(2 本以上は「N installed apps use it:」)、使っているアプリの名前。
  日本語の表示では「<名前> を削除しますか?」「これを使うアプリが入っています:」(「これを使うアプリが N 本入っています:」)。
  依存が無いときは L2 のまま「Delete <名前>?」/「<名前> を削除しますか?」を 1 回。
- 名前はランチャーの一覧のもの (日本語なら日本語の名前)。一覧に無ければ id。
- 確認のダイアログ (confirm_dialog.rb) は、文に改行があれば行ごとに 10 px で描くようにした (3 行がボタンの上に入る)。
  1 行の文の描き方は変えていない。

### 2.1 判定のコードは共有

- `main/ruby/kernel/system_desktop/app_deps.rb` の `FmrbAppDeps` (モジュール関数 4 つ):
  `installed_ids(root)`・`requires?(root, other, id)`・`users(root, id)`・`question_lines(name, users, ja)`。
- デスクトップは system_desktop/ の下のファイルとして取り込む (mruby の CMake・Spinel の gen_app_combined.rb・ネイティブ版と
  ブラウザ版の hosted.rake、どれも今のグロブのまま)。ストア (appstore.app.rb) は `# combine:` の行で同じファイルを前に付ける
  (transfer.app.rb と同じ仕組み。CMake と hosted.rake が読む)。写しは無い。
- .app.toml は `FmrbApp.app_meta` (起動の側と同じ読み手、mruby と Spinel の両方にある) で読む。Spinel のデスクトップには
  FmrbToml が無いため、ストアの FmrbToml.parse からこちらに替えた。配列は空白でつないだ文字列で返るので、それを分けて見る。
- 条件の違いは 1 つ: ストアは、読んだ一覧 (registry) がそのアプリの requires に挙げているものも数える (ファイルより一覧が
  多く言うとき)。ランチャーは一覧を持たないので、ファイルだけで決める。ストアの側はこの部分 (`listed_requires?`) だけを
  自分で持つ。
- Spinel の生成 C で 4 つの関数の型が `sp_StrArray *`・`const char *` に絞れていることを見た (最初の形は rescue の `[]` で
  多相の配列になっていたので、rescue でも同じ配列を返す形にした)。

## 3. 回帰の道具

- `tools/regress/run.rb`: アプリの `# combine:` の部品を、ファイルの前に読み込むようにした (ビルドと同じ順)。
- `tools/regress/stand_ins.rb`: `FmrbApp.app_meta` の代わり (.app.toml を MiniToml で読み、配列は空白でつなぐ)。
- `tools/regress/scenes/ui_apps.rb`: appstore の場面 `remove_asks_dependents` (Retro) を足した。deep を消そうとすると
  user が使っていると聞き、Esc で両方残る。基準を足した (`test/regress/baseline/appstore/remove_asks_dependents@retro-320x240.txt`)。

## 4. 確認

| 道具 | 結果 |
|---|---|
| `rake regress` | `host: 45 suites, 45 passed` / `regress: 368 runs (87 scenes on 6 profiles), 368 passed` (場面 1 つ増。ほかの記録は変わらない) |
| `rake regress:spinel` | `6 programs, 6 generated, 0 failed` |
| `rake regress:screens` | `screens: 39 passed / 0 failed (modern 9/9, modern-480 4/4, retro 9/9, web 5/5, native 7/7, native-keys 5/5)` |
| `rake regress:run` | 5 章 |

- sim の Retro (Spinel のデスクトップ) で、stackchan と stackchan_remote (family-mruby-apps の feature/bundled-apps のもの) を
  /app/usr に置いて Reload し、
  - All の一覧が Shell・Editor の次にアプリが並び、「App Store」の項目が無いこと、
  - StackChan の Delete で「Remove StackChan? / Installed app using it: / StackChan Remote」が出ること、Esc で残ること、
    Enter で消えること、
  - StackChan Remote (依存なし) の Delete は「Delete StackChan Remote?」1 行のままで、Enter で消えること
  を見た。置いた 2 本はこの操作で消えた。試しに置いたデスクトップのアイコンの記録 (/home/desktop.toml、この確認で
  できたもの) は消した。sim_down で片付けた。
- 実機は触っていない。

## 5. VM プール (regress:run)

L2 の後の木 (このブランチの HEAD、L3 込み) と、この変更の後を同じ手順で流して比べた。idle の system_desktop:

| 種類 | L2 の後 | L2b の後 | 差 |
|---|---|---|---|
| Retro (デスクトップは Spinel) | 299,504 | 298,144 | -1,360 B |
| Modern (デスクトップは mruby) | 871,144 | 877,200 | **+6,056 B** |

- Retro は減った (一覧の項目が 1 つ減り、Spinel ではコードはプールに乗らない)。regress:run の Retro は基準の中
  (`moved` のみ、FAIL なし)。
- Modern の +6.1 KB の内訳を確かめた:
  - デスクトップのバイトコード (-g) は 241,325 → 243,909 バイト (+2.6 KB)。app_deps.rb だけなら 1.6 KB。
  - 新しいシンボルは 11 個 (FmrbAppDeps・installed_ids・requires?・users・question_lines・desktop_builtin_entry・
    lnc_store_labels・root・reqs・ids・cat)。HEAD (L2 の後) に**このシンボルだけ**を足した版 (それを並べるだけの小さな
    メソッド 1 つ) を同じ手順で測ると 875,080 (+3,936 B) だった。mruby のシンボル表 (symbol.c) は容量を 1.2 倍ずつ
    伸ばす (1 項目 10 B ほど、realloc で丸ごと) ので、ちょうどその段を越えた分と見る。残りの約 2.1 KB がコード
    (バイトコード +2.6 KB から一覧の項目 1 つ分を引いた程度)。
  - シンボル表の段は、ここで越えなくても次にシンボルを足した変更で越える。名前を既存のものに寄せて避けるのは
    意味が無いと見て、そのままにした。
- **基準は更新していない**。Modern の regress:run は L2 の +7.2 KB と合わせ、基準 (12-09) から +13.3 KB で FAIL する
  (L5 で扱う、の指示どおり)。
- 計測の途中で気づいたこと: sim の確認でデスクトップのアイコンを足し外ししたため /home/desktop.toml ができたが、
  消して流し直しても数は同じだった (877,200)。

## 6. 残件

- ランチャーの依存の判定は .app.toml だけを見る (ストアの一覧が .app.toml より多く言う場合は数えない)。今の
  family-mruby-apps では一覧は .app.toml から作られるので食い違いは無い。
- Modern のデスクトップの VM プールは基準のままでは FAIL する (L2 の +7.2 KB と、この段の分)。L5 (Modern のデスクトップを
  Spinel に) で扱う。
- 実機 (S3・Tab5) では見ていない。
