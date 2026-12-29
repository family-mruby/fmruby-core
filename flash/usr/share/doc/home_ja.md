# /home について

/home はあなたのものです。書いたプログラム、スライド、自分のサービス一覧、
端末が覚えている設定は、すべてここに置かれます。ファームウェアを更新しても
/home の中身は書き換わりません。最初は空です。

端末に同梱されているものは /home の外にあり、更新のたびにまるごと
入れ替わります:

- /usr/share/samples/ruby/       小さな Ruby プログラムのサンプル
- /usr/share/samples/slides/     PicoRabbit のスライド見本
- /usr/share/samples/services/   写して使うサービス一覧と本体 2 つ
- /usr/share/services/           この端末が動かしているサービスの本体
- /usr/share/doc/                この文書と kanji_ja.md (漢字変換: SD に置く
                                 辞書とキー)、wifi_ja.md (Wi-Fi: 画面と
                                 wifi.toml)、editor_ja.md (エディタで
                                 複数のファイルを開く)、display_ja.md
                                 (Modern: 画面の解像度と戻し方)、
                                 remote_shell_ja.md (リモートシェル:
                                 入れる人・見られること・切り方)、
                                 uart_ja.md (シリアル: つなぎ方・番号と
                                 端子・アプリの書き方)
- /app/                          インストール済みアプリ (試験用は /app/test)

サンプルを書き換えて試すときは、/home へ写してから自分の写しを編集してください。
元のサンプルはそのまま残るのでやり直せますし、写した方は次の更新でも消えません。
