# N9c の指示書: 見つかった不具合 2 つの直し

## 前提

- ユーザ (2026-12-21): 作業の途中で見つけた不具合は直す (plan.md)
- 不具合 1 (report/n7.md 5 章): sim とネイティブ版で、相手が切った socket へ書くと core のプロセスが SIGPIPE (exit 141) で落ちる。
  picoruby-socket の posix の port の send に MSG_NOSIGNAL が無い。posix の SSLSocket (OpenSSL の SSL_write) も同じ道
- 不具合 2 (report/n9.md 6 章の残件): family-mruby-apps の tools/from_core.rb は運ぶときに `/app/usr/<id>` へ書き換えるので、
  運び直すと N9b の置き場の API の書き直しが戻り、sd_ok の印も外れる

## やること

1. **SIGPIPE**: 送るところで SIGPIPE を出さない。TCP は lib/upstream/patch/picoruby-socket で posix の send に MSG_NOSIGNAL
   (無い OS ではそのまま)。SSL は書く前後で SIGPIPE を塞ぐ (pthread_sigmask で pending を捨てる、native/wlr/wl_clip.c の書き方を手本に)
   か、OpenSSL の BIO を MSG_NOSIGNAL で送る形に。**プロセス全体の signal(SIGPIPE, SIG_IGN) は使わない** (ネイティブ版が起こす
   プログラムに受け継がれる、wl_clip.c の注)。Rack の Web アプリの答えを書く道 (N1) も同じ道を通るかを確かめる
2. **from_core.rb**: 運ぶときに置き場を `/app/usr/<id>` へ書き換えるのをやめ、N9b の API の形 (`FmrbApp.respond_to?(:app_dir)` で
   聞き、無ければ今のパス) にする。運び直しても apps の書き直しと sd_ok が保たれることを、1 本運んで確かめる

## 確認

- `rake regress` (lib を直したら `rake clean`、build:linux は `FMRB_HW_TARGET=TAB5`)
- sim: mqtt の試しのアプリ (flash/app/test/gem_mqtt_probe、要る gem は report/n7.md の手順で SD に) か、小さな TCP の試しで、
  相手が切った後に書いても core が落ちず、Ruby の例外 (EPIPE 系) になる。Web アプリで curl を答えの途中で切っても落ちない
- ネイティブ版: 同じ試しを 1 回 (native_up)
- `rake` (apps。ruby:3.2 のコンテナでもコミットの後に 1 回)

## 止まる条件

- 上流の socket の形を大きく変える必要が出たとき、利用者から見た動きの選び方が要るとき。report/n9c.md に書いて返す

## 作業の決まり

- fmruby-core の本体 checkout (develop) と family-mruby-apps の作業木 (親が依頼文で場所を渡す)。push しない。`rake clean_all` はしない
- 実機は使わない。コメントは ASCII、PC 固有の値 (手元のパス・IP) を文書にもコミットにも書かない。コミットはファイル名を指定し、規約どおり
- 見つけた不具合は直し、別のコミットにして report に書く
- report: report/n9c.md
