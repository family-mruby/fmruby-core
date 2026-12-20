# スモウルビーとつなぐ道の調べ

> 状態: 調査 | 更新: 2026-12-20 | 子供は何も入れず、スモウルビーのメッシュ (Mesh v2) に端末が 1 つのノードとして入る道をすすめる。運営元の了承が前提で、断られたときの控えは micro:bit More のふりをする BLE

## 結論

**おすすめは「端末がスモウルビーのメッシュ (Mesh v2) に入る」道** (下の 5 章の A1)。理由:

1. 子供の側で新しく入れるもの・覚える操作がない。メッシュは拡張機能の一覧に最初から出ていて、学校が導入する一番の理由になっているほどよく使われている (確かめた事実、2・3 章)。「メッセージを送る」「受け取ったとき」「センサーの値」というすでに知っているブロックのまま、相手が Family mruby の端末になる。
2. メッシュの「ドメイン」は、指定しなければ送り元のグローバル IP から作られる (API リファレンスの createDomain)。家の WiFi では、子供のブラウザと端末が何も設定せずに同じドメインに入る見込みが高い (推測。家の回線の作りで変わる)。
3. 中身が Family mruby の得意な所と合う。スモウルビーのメッシュは「名前つきのイベント」と「グローバル変数の共有」で、Asterism の pub/sub と同じ形。端末の側は、受けたイベントで APU の曲を鳴らす・MIDI を出す・画面に出す・GPIO を動かす、変数としてセンサーの値を返す、を作るだけでよい。
4. スモウルビーのコードに手を入れない。上流の取り込みは要らない。要るのは運営 (NPO 法人 Ruby プログラミング少年団) の **了承** だけで、これは避けられない (API キーと AWS の費用は運営が持つ)。
5. 断られたときは、**micro:bit More の BLE のふり** (5 章の A2) で同じ「端末が子供の作品の相手になる」ことが、了承なしにできる (ブロックの名前が micro:bit のままになるのが欠点)。子供の作品を端末で動かす道 (B・C) は価値が大きいが作る量も大きく、次の段に回すのがよい。

## 1. スモウルビーの今

### 版と動く場所 (確かめた事実)

- 今の本流は **スモウルビー 3** (Scratch 3 のフォーク)。2018 年 10 月に公開、2020 年 4 月から `https://smalruby.app` で配っている (公式サイト smalruby.jp)。ブラウザだけで無料で動き、Chromebook でも動く。
- ソースは GitHub の **smalruby/smalruby3-editor** (モノレポ、scratch-editor のフォーク)。前の smalruby3-gui はアーカイブ済み。
  - `packages/` に scratch-gui・scratch-vm・scratch-render ほか (Web の本体)
  - `infra/` に AWS CDK の 4 つ (メッシュ v2・AI 相談の中継・クラス管理・API の中継)
  - `ruby/smalruby3/` に **smalruby3 gem** (Ruby + SDL2 でデスクトップで動かす実行環境。生成した Ruby をそのまま動かす)
- さらに古い **smalruby-editor** (Rails 製、ブロックで Ruby を組み立てる) と **smalruby** (子供向け 2D ゲームライブラリの gem) も組織に残っている (2026-12 に更新の印があるが中身は未確認)。
- デスクトップ版の配布物 (インストーラ) は見つからなかった。デスクトップで動かす道は smalruby3 gem で、README は `gem install smalruby3` と書くが、**rubygems.org にある smalruby3 は 2019 年の 0.0.1 だけ**で、リポジトリの中の版 (`26.31.291`) は公開されていない (2026-12-20 に rubygems の API で確認)。今の gem はリポジトリから作る前提とみる。

### 保守の状況 (確かめた事実)

- smalruby3-editor の develop は 35,000 コミット超。最後のコミットは調べた当日 (2026-12-20、PR #4431 のマージ)。issue 117・PR 32 が開いている。スター 53。
- 機能は今も足されている: ふりがなモード・DNCL (大学入試の共通テストの手順の書き方) モード・AI 相談 (Rubytee、Claude API)・クラス管理 (Google Classroom と連携)・メッシュ v2・Google ドライブ保存・パソコンのファイルへの上書き保存 (File System Access)。
- リポジトリの中に `.claude/` と CLAUDE.md の規則があり、作者が AI エージェントで開発している様子が見える。

### ライセンス (確かめた事実)

- smalruby3-editor のルートの LICENSE は **AGPL-3.0** (Scratch 自体は BSD 系。README は「各パッケージの LICENSE を見よ」)。
- **smalruby3 gem は MIT** (Copyright 2024-2026 Kouji Takao)。依存の ruby-sdl2 は LGPL-3.0、resvg は MPL-2.0。
- micro:bit More (Yengawa Lab、横川耕二氏) は MIT。

### 誰がどこで使っているか

- 公式サイトによると、**2026 年度のアクセス解析で約 10 万人の中学生**が使っている。**中学校の技術の教科書で紹介されている** (どの教科書かはサイトに書いていない。検索では見つけられなかった)。
- 運営は **NPO 法人 Ruby プログラミング少年団** (島根県松江市、理事長 高尾宏治氏、2015 年から)。松江市内の中学校の授業、小学校のプログラミングクラブ、中学校の先生の研修、毎月の CoderDojo しまね。費用は会費と寄付。
- 松江市は平成 28 年から全市立中学校でスモウルビーを使った Ruby の授業をしている (総務省の資料)。文部科学省「未来の学び」のページにも教材として載っている。
- 学校向けの作りが厚い: 「学校で導入する」ページ (許可すべき宛先の一覧と管理者へのメール文)、ペルソナの先頭は「公立中学校で技術分野を受け持つ先生」、メッシュはクラスの参加コード・出席番号で自動でつながる。
- 作者は RubyKaigi 2026 で「Smalruby: Visualizing Ruby with Bidirectional Transpilation」を発表 (高尾宏治氏、NaCl)。
- **つまり、子供の多くは学校 (中学校の技術) で、Chromebook のブラウザから使っている**とみてよい (推測。数は公式の値、場所の割合は不明)。

## 2. 子供が作った物の形

### 保存形式 (確かめた事実)

- 作品の正は **.sb3** (Scratch 3 と同じ zip。中に project.json とコスチューム・音のファイル)。パソコンへの保存・Google ドライブへの保存・課題の提出がこれ。
- **Ruby の .rb も書き出せる** (Ruby タブの「その他」のメニュー、`ruby-downloader.jsx`)。中身は `require "smalruby3"` で始まり、ステージ・スプライトごとのクラスか `Sprite.new(...)` の形。ここで書く Ruby は保存のたびにブロックへ変換し直してから書き出す。
- .rb のコスチュームは **asset_id (md5) と名前**で指す。Scratch のライブラリの絵なら Scratch の CDN (`assets.scratch.mit.edu`) から取れるが、**子供が自分で描いた絵は .sb3 の中にしかない**。作品を丸ごと運ぶなら .sb3 が要る。

### 生成される Ruby の形 (確かめた事実)

言語は「Scratch 3 のブロックに 1 対 1 で戻せる Ruby のサブセット」(docs/smalruby-language-spec.ja.md)。例 (smalruby3 gem の examples/02_chase.rb):

```ruby
require "smalruby3"

class Cat < Smalruby3::Sprite
  set_sprite "Shimaraby"
  set_x(-100)

  when_flag_clicked do
    loop.with_screen_refresh do
      point_towards("_mouse_")
      move(3)
      if touching?("Ball")
        say("つかまえた！", 1)
        broadcast("reset")
      end
    end
  end
end
```

- イベントは `when_flag_clicked` `when_key_pressed` `when_receive` などの **ブロック付きのクラスメソッド**、動きは `move` `turn_right` `say` `touching?` などの **スプライトのメソッド**。class なしの「トップレベルに書く」形も書ける (中で class に包まれる)。
- 書けないもの: `require`、例外処理、文字列の式展開、再帰、`for`。`module` と `include` は書ける。
- **計算の結果が Ruby と違う**所がある: 整数の `/` は小数 (`7 / 2` → 3.5)、三角関数は度、文字列の `==` は大文字・小文字を区別しない、範囲外の添字は空文字、0 で割っても例外にならない、など (言語仕様の表)。ブロックの計算に合わせるため。
- 拡張機能は受け手で書く: `mesh.broadcast("chat", "hello")`、`mesh.sensor_value("score")`、`microbit.display_text("Hi")`、`studuino.…` など (docs/smalruby-language-spec-extensions.ja.md)。

### Ruby からブロックへの変換の範囲 (確かめた事実)

- Ruby タブで書いた Ruby は、緑の旗・タブの切りかえ・保存のときにブロックへ変換される。変換できない構文はその行を示すエラーになる (黙って消えない)。
- 範囲は言語仕様の通りで、Scratch のブロックにある物だけ。`class`・`def`・`module`・ローカル変数・ハッシュも、隠れた変数やリストに置き換える「橋渡し」でブロックにしている (docs/ruby-editor/bridging-patterns.md)。

## 3. 拡張の仕組み

### 今ある拡張と外の機器とつなぐ口 (確かめた事実)

| 拡張 | 相手 | 口 |
|---|---|---|
| メッシュ v2 (独自) | ほかのスモウルビー | AWS AppSync の GraphQL (HTTPS と WebSocket。WebSocket が通らない学校では 2 秒ごとのポーリング)。認証は API キー |
| micro:bit More (Yengawa Lab と連携) | micro:bit (専用ファーム) | **BLE (Web Bluetooth)** と **Web Serial** |
| アーテックロボ (Studuino、旧スモウルボット S1) | Studuino 基板 | Web Serial (ファームの書き込みも Web Serial の STK500 で内蔵) |
| micro:bit・EV3・BOOST・WeDo 2 (Scratch の標準) | 各機器 | BLE |
| 甲子園 (独自) | 競技のサーバ (練習用の模擬ゲームを内蔵) | 競技用 |
| 翻訳・音声合成など | Scratch のサービス | `api.smalruby.app` の中継 |

- HTTP を自由に叩くブロック、WebSocket の汎用ブロックは無い。外とつなぐ汎用の口は事実上 **メッシュ**と **micro:bit More のデータ通信** (`microbit.send_data_to_microbit(データ, ラベル)` と `when_data_received_from_microbit(ラベル)`、ラベルつきの文字列) の 2 つ。
- micro:bit More の機器の探し方: BLE は `namePrefix: 'BBC micro:bit'` **または** サービス UUID `0b50f3e4-607f-4151-9091-7d008d6ffc5c` を持つ機器 (filters は「どれか」)。Web Serial は USB の VID:PID `0x0d28:0x0204` (micro:bit の DAPLink) に限る。Web Serial の枠は `0xFF` で始まり、characteristic の番号と長さと和の検査を付けた形 (serial-web.js)。

### 自作の拡張を読み込めるか (確かめた事実)

- **読み込めない**。scratch-vm の拡張の区分のうち「URL で動的に読む非公式の拡張」は「現状未サポート」(docs/scratch-vm/extensions.md)。スモウルビー独自の拡張は `smalruby-extensions.js` の `builtinExtensions` に組み込む形で、ビルドに入っていないと使えない。
- よって **新しいブロックを足すには、上流に取り込んでもらうか、フォークして別の URL で配るか**しかない。フォークは子供に「別のサイトを開く」手間を足し、学校では許可の一覧に入っていないので開けないこともある (「学校で導入する」ページは宛先の許可を前提にしている)。
- 別の Scratch のフォーク (Xcratch、TurboWarp) は URL で拡張を読めるが、スモウルビーの子供の作品・Ruby のモードとは別物になる。

## 4. 生成された Ruby が Scratch の実行環境なしで動くか

### 事実

- **動く**。smalruby3 gem が「Scratch VM と同じふるまいの Ruby の実行環境」で、書き出した .rb を `smalruby3 your_script.rb` で SDL2 の窓に描く。
- 作り (docs/smalruby3-gem/architecture.md、lib の実測 約 3,700 行):
  - `Smalruby3::Sprite` を継承すると `inherited` で登録、クラス本体の `when_*` は表に貯め、終わりに `at_exit` で `Smalruby3.start`。
  - 実行は **1 本のメインループ + スクリプトごとの Fiber**。`loop.with_screen_refresh` が毎回 `Fiber.yield`、`wait` は時計を見て yield。30 FPS。
  - 描画は 480x360 のステージ、コスチュームは SVG を Rust の拡張 (resvg) で PNG にしてから SDL2 で回転・拡大、7 種の効果、ペン、吹き出し、変数の表示。当たり判定は画素を読む。
  - 絵と音は名前の表 (asset_catalog.json) から引き、無ければ HTTPS でダウンロードしてキャッシュ。
  - 拡張は **ペンと音楽だけ**。メッシュ・micro:bit・Studuino などのブラウザの API に頼る拡張は未対応。

### mruby (Family mruby) で動かすのに要るもの (推測を含む)

- **言語の機能は足りる見込み**: Family mruby には Fiber があり (sig/fiber.rbs、Task の中の Fiber)、`instance_eval`・`instance_exec`・`define_method`・`send` もある (sig/object.rbs・class.rbs)。`inherited` と `at_exit` は未確認。`require "singleton"`・`json`・`fileutils` は置き換えが要る。
- **数の決まりを Scratch に合わせる層が要る**: 整数の割り算が小数、三角関数が度、文字列の比較など (2 章)。smalruby3 gem がどこまでこれを再現しているかは読み切れていない (未確認)。
- **描画は作り直し**: 端末の画面は 426x240 (Modern) / 320x240 (Retro) の RGB332 で、Family mruby の SpriteImage には回転・拡大の API が見当たらない (sig/fmrb_sprite.rbs)。480x360 のステージを縮め、コスチュームを RGB332 に直し、回転は前もって何枚か作るか C の側に足す必要がある。効果・ペン・画素の当たり判定も同じ。
- **絵の持ち込み**: SVG と .sb3 (zip) を端末の上で読む道は無い (Family mruby が読むのは 8 ビット BMP とパレットの PNG)。PC かブラウザの側で .sb3 を開き、絵を変換して渡す道具が要る。
- **音**: Scratch の音 (wav・mp3) と音楽の拡張 (21 楽器) を、APU か既存の再生にどう載せるかは未検討。

## 5. つなぎ方の候補

見積もりの「大・中・小」は Family mruby の側で作る量。目安: 小 = 1 つのアプリか道具 (数日)、中 = アプリと通信の層 (1〜2 週)、大 = 実行環境の移植 (数週以上)。いずれも推測。

### A1. 端末がスモウルビーのメッシュに入る (おすすめ)

- **子供の手間**: いつものスモウルビーで「メッシュ」の拡張を足し、「ホストになる」を押す (またはクラスの流れでつなぐ)。端末の側でそのグループを選ぶ (同じドメインのグループの一覧 `listGroupsByDomain` から選べる)。インストールなし。
- **Family mruby の作る量: 中**。メッシュの GraphQL を話すクライアントを Ruby で書く (createDomain / listGroupsByDomain / joinGroup / reportDataByNode / fireEventsByNode / ハートビート / 受け取りはポーリング `getEventsSince` か WebSocket の購読)。端末には HTTPS がある。ポーリングなら WebSocket の購読より簡単で、学校の網と同じ遅さ (2 秒) で済む。その上に「受けたイベントで何をするか」を書く見本のアプリ。Modern・sim・ネイティブ版は通る見込み、Retro (S3) は TLS のメモリ次第 (未確認)、ブラウザ版は CORS 次第 (未確認)。
- **子供にとって新しくできること**: 自分のブロックの作品から、机の上の本物の機械を動かす (内蔵音源で曲を鳴らす、MIDI で外の音源を鳴らす、端末の画面に絵や文字を出す、GPIO の LED やモーター)。端末のセンサーやボタンの値を「センサーの値」で読む。端末で Ruby を書ける子は、端末の側のアプリを自分で書き換える次の一歩がある。Asterism への中継を置けば、スモウルビーの作品が Asterism の網の一員になる。
- **上流に頼む物**: **運営の了承** (API キーをブラウザ以外から使うこと、AWS の費用、利用の規約)。コードの取り込みは要らない。了承が無いまま使うのは避けるべき。
- **断られたら**: この道は成り立たない。メッシュのサーバは公開されているので自分で建てることはできるが、子供のスモウルビーの宛先は変えられないので意味が無い。A2 に移る。
- 制約: 1 グループの接続は 35 分まで、イベントは 1 秒ごとにまとめて送る (同じ名前は最後の 1 つ)、値は 1,000 文字まで。速い操作 (ゲームのコントローラ) には向かず、合図と値のやりとりに向く。

### A2. 端末が micro:bit More のふりをする (BLE)

- **子供の手間**: 「micro:bit More」の拡張を足し、接続で BLE を選び、端末を選ぶ。Chrome・Edge (Chromebook を含む) で、Web Bluetooth が使えること。iPad では使えない。
- **Family mruby の作る量: 中**。NimBLE の GATT サーバは既にある (main/drivers/ble/ble_task.c、S3 で動作済み、Tab5 は C6 経由で有効化の記録 doc/reference/ble_c6_web_console.md)。micro:bit More のサービスと characteristic (コマンド・状態・動き・ピンのイベント・アクションのイベント・アナログ入力・メッセージ) を実装する。データ通信 (ラベルつきの文字列) をアプリに渡せば汎用の口になる。プロトコルは MIT の公開物から読める。
- **新しくできること**: A1 とほぼ同じ (端末を動かす、端末の値を読む)。遅れが小さく、インターネットが要らない。
- **上流に頼む物**: 無し。機器の名前を `BBC micro:bit` にしなくてもサービス UUID で見つかるので、名前を偽らずに済む。ただし子供が見るブロックは「micro:bit の〜」のままで、ボタン A/B・5x5 の LED などの言葉と端末の実物がずれる。断り無くやると micro:bit More の作者に迷惑がかかるかもしれないので、知らせるのが礼儀 (推測)。
- Web Serial の道は VID:PID が micro:bit の物に限られ、それを名乗ると他社の USB の ID を使うことになるので採らない。

### A3. 「Family mruby」の拡張を上流に足してもらう

- **子供の手間**: 拡張を足して接続を選ぶだけ。ブロックの名前が端末に合う。
- **Family mruby の作る量: 中** (拡張の JS と Ruby の生成器・変換器の両方、試験。上流のやり方 (マーカー、文書、試験) に合わせる)。
- **上流に頼む物**: 取り込み。スモウルビーは学校の需要で拡張を足している所で、端末を持つ子は今はほぼいないので、断られるか待たされる見込みが高い (推測)。断られたらフォークを別の URL で配ることになり、子供の手間 (別のサイト、学校の許可) が増える。A1・A2 で使う子が出てから頼むのが順当。

### B. 端末でスモウルビーのコードを動かす互換の実行環境

- **子供の手間**: 作品を端末に持ってくる (C の道) だけ。端末の上で「旗を押す」。
- **Family mruby の作る量: 大**。smalruby3 gem (MIT、約 3,700 行) を下敷きに移す。Fiber の計画器・イベント・DSL は移しやすいが、描画 (回転・拡大・効果・ペン・吹き出し・画素の当たり判定)・絵の変換・音・数の決まり (Scratch 流の計算) の作り直しが大きい。画面が 480x360 より小さく、VM のメモリ (Modern 1〜2 MB) の中にすべての絵を持つのも厳しい。全部の作品が動くことは目指さず、「描いた絵の少ないゲーム」から始めるのが現実的 (推測)。
- **新しくできること**: **自分の作品が手の中の機械で動く**。持ち歩ける、人に見せられる、Ruby のモードで書いた子は端末の上で同じ Ruby を直して続けられる (端末にエディタがある)。いちばん「次の一歩」らしい。
- **上流に頼む物**: 無し (gem は MIT)。言語の仕様と gem の変化に追いつく手間はこちら持ち。

### C. 子供の作品 (.sb3 か .rb) を端末に持ってくる道

- **子供の手間**: スモウルビーの「コンピューターに保存する」(.sb3) か Ruby の書き出し (.rb) をして、端末に渡す。渡し方は今ある物で: ブラウザ版の Family mruby へは放り込み (doc/wasm/file_transfer.md)、Modern の端末へは WiFi のファイル転送、ほかに SD カード。
- **Family mruby の作る量: 小〜中**。.rb を渡すだけなら小。.sb3 から絵を取り出して RGB332 に直す道具 (PC かブラウザの上) を足すと中。**B が無いと、持ってきても動かない**ので、B とひとまとまり。
- **上流に頼む物**: 無し。

### D. ブラウザ版の Family mruby とスモウルビーを同じブラウザで並べる

- **子供の手間**: 2 つのタブを開く (smalruby.app と Family mruby のブラウザ版)。インストールなし。
- **つなぎ**: 別のオリジンどうしなので、ページの間で直接話す道は無い (BroadcastChannel は同じオリジンだけ。postMessage は片方がもう片方を開いたときだけ)。実際の道は **A1 (メッシュ) を通す**か、**C (ファイルを保存して放り込む)** になる。
- **Family mruby の作る量: 小** (A1 か B・C ができていれば、ブラウザ版はその上に乗るだけ。ブラウザ版から AppSync へ届くかは CORS 次第で未確認)。
- **新しくできること**: 実機を持たない子でも、「スモウルビーの作品から別の Ruby の機械を動かす」を試せる。学校の Chromebook で試せるのが大きい (ただし学校の網が Family mruby のサイトを許可していること)。
- **上流に頼む物**: A1 の了承 (メッシュを通すとき)。

### E. ほかに見つけた物

- **メッシュと Asterism の中継**: PC か端末で、メッシュのグループと Asterism の網をつなぐ。スモウルビーの作品が、Asterism の対戦ゲームやほかの端末と話せる。A1 の上の小さな足し (作る量: 小〜中)。了承の条件は A1 と同じ。
- **甲子園の練習相手**: 甲子園は「AI のプログラムが競技のサーバとやりとりする」形。端末をその相手にする道もあるが、競技の運営の物なので対象外とした。
- **端末からスモウルビーへ**: 端末で書いた Ruby を、スモウルビーの言語仕様の範囲で書けばブロックに戻せる。「端末で Ruby → スモウルビーでブロックとして眺める」逆向きの学びも作れる (推測、作る物はほぼ無い)。

### 比べの表

| 道 | 子供の手間 | 作る量 | 新しくできること | 上流 | 断られても |
|---|---|---|---|---|---|
| A1 メッシュ | なし (いつもの拡張) | 中 | 作品から端末を動かす・値を読む | 了承 | 成り立たない → A2 |
| A2 micro:bit More のふり | BLE でつなぐ | 中 | A1 と同じ、遅れ小・ネット不要 | 不要 (知らせる) | 成り立つ |
| A3 専用の拡張 | 拡張を足す | 中 | ブロックの名前が合う | 取り込み | フォークで弱く成り立つ |
| B 互換の実行環境 | 作品を渡す | 大 | 作品が手の中で動く | 不要 | 成り立つ |
| C 作品の持ち込み | 保存して渡す | 小〜中 | (B とひとまとまり) | 不要 | 成り立つ |
| D 同じブラウザ | タブ 2 つ | 小 | 実機なしで試せる | A1 経由なら了承 | C 経由で成り立つ |

## 6. 似た先例

- **smalruby3 gem 自身**: スモウルビーの Ruby を Scratch の VM なしで動かす、いちばん近い先例 (4 章)。B の下敷きになる。
- **micro:bit More** (Yengawa Lab): Scratch 3 と micro:bit を BLE・Web Serial でつなぐ拡張。スモウルビーに組み込まれている。Xcratch では URL で読み込める (`https://microbit-more.github.io/dist/microbitMore.mjs`)。A2 の相手。
- **スモウルビーのアーテックロボ**: ブラウザから Web Serial で基板のファームを書き込み、操作する。外の基板とつなぐ先例。
- **スモウルビーのメッシュ v1 → v2**: 名前の由来は Scratch 1.4 のメッシュ (遠隔センサーの仕組み) と思われる (推測。v1 は Skyway を使い、v2 で AWS に作り直した、は確かめた事実)。
- **mBlock**: Scratch を元に Arduino・micro:bit などを動かす。Scratch と別のマイコン環境をつなぐ一般的な例 (文部科学省の教材ページ)。
- **PicoRuby・mruby と Scratch をつないだ例は見つからなかった**。松江高専の mruby/c の教育利用はあるが、Scratch とはつないでいない。

## 出典

- スモウルビー公式: https://smalruby.jp/ ・ エディタ: https://smalruby.app/
- smalruby3-editor: https://github.com/smalruby/smalruby3-editor (以下はリポジトリの中の文書。2026-12-20 の develop を読んだ)
  - README.md、LICENSE (AGPL-3.0)
  - docs/smalruby-language-spec.ja.md、docs/smalruby-language-spec-extensions.ja.md
  - docs/smalruby3-gem/README.md、docs/smalruby3-gem/architecture.md、ruby/smalruby3/README.md、ruby/smalruby3/LICENSE (MIT)、ruby/smalruby3/examples/02_chase.rb、ruby/smalruby3/lib/smalruby3/asset_manager/downloader.rb
  - docs/mesh-v2/README.md、docs/mesh-v2/cost.md、docs/extension-mesh-v2/README.md、infra/smalruby-mesh-v2/docs/api-reference.md
  - docs/scratch-vm/extensions.md、docs/device-connection/README.md
  - docs/extension-microbit-more/README.md、packages/scratch-vm/src/extensions/microbitMore/index.js・serial-web.js
  - docs/extension-smalrubot-s1/README.md、docs/extension-koshien/README.md
  - docs/computer-file/README.md、docs/ruby-editor/README.md、packages/scratch-gui/src/containers/ruby-downloader.jsx、packages/scratch-gui/src/lib/ruby-script-preview.js、packages/scratch-gui/src/lib/ruby-generator/sprite-new.js
  - docs/school-setup/README.md、docs/personas/README.md
- smalruby3-gui (アーカイブ済み): https://github.com/smalruby/smalruby3-gui
- smalruby 組織: https://github.com/smalruby
- rubygems の smalruby3: https://rubygems.org/api/v1/versions/smalruby3.json
- RubyKaigi 2026 の発表: https://rubykaigi.org/2026/presentations/takaokouji.html
- micro:bit More v2: https://github.com/microbit-more/mbit-more-v2
- 文部科学省 未来の学び (Smalruby): https://www.mext.go.jp/miraino_manabi/content/287.html
- 総務省の資料 (松江市の取り組み): https://www.soumu.go.jp/programming/data/017/017_01_01.pdf
- 兵庫教育大学の論文 (中学校技術科で Smalruby): https://hyogo-u.repo.nii.ac.jp/record/16701/files/gakkokyoiku_vol35_29_ver2.pdf.pdf
- 文部科学省 未来の学び (mBlock): https://www.mext.go.jp/miraino_manabi/content/482.html
- Family mruby の側: fmruby-core/sig/fiber.rbs・object.rbs・class.rbs・fmrb_sprite.rbs・fmrb_picture.rbs、doc/rack_server/plan.md、doc/reference/ble_c6_web_console.md、doc/wasm/file_transfer.md

## 確かめられなかったこと

- **運営がメッシュを第三者の機器から使うことを認めるか**、メッシュの利用の規約があるか (A1 の前提。運営に聞くのはユーザの判断)。
- 家の回線で、子供のブラウザと端末の `createDomain` が本当に同じ値になるか (IPv6 や回線の作りで変わりうる)。
- 端末 (特に Retro の S3) の TLS と HTTPS で AppSync に届くか、メモリが足りるか。ブラウザ版から AppSync へ CORS で届くか。
- 子供の利用の場所の割合 (学校・家・地域)。家でスモウルビーを使う子がどれだけいるか。教科書の名前。
- smalruby3 gem が Scratch 流の計算 (割り算・三角関数・文字列の比較) をどこまで再現しているか、`inherited`・`at_exit` が Family mruby の VM で同じに動くか。
- micro:bit More の BLE の手順を端末で実装したとき、スモウルビーの接続の画面が名前の違う機器を選ばせるか (実機での確認が要る)。
- Tab5 以外の Modern (P4-Nano・CoreP4X) で BLE が使えるか。
- 古い smalruby-editor・smalruby gem の今の状態 (更新の印の中身)。
