# N7 の指示書 (調べるだけ): midilib と mqtt は端末で動くか

## 前提

- ユーザ (2026-12-20): 「midi と mqtt は価値がありそうなので調べて」。Family mruby の今の機能とつながる gem として選んだ
  - **midilib**: MIDI ファイル (.mid) の読み書き。SD の .mid を内蔵音源 (APU) や外部 MIDI 出力で鳴らす、端末で作った曲を .mid に書き出す
  - **mqtt** (Ruby だけのクライアント): Home Assistant などの MQTT ブローカにつなぐ。センサの値の表示・家電の操作
- gem を端末に入れる形・道具は report/n3.md〜n6.md (tools/fmrb_sd_gems.rb、picoruby-cruby-compat、gem.json の lib_files)
- 端末の音の口 (MIDI の出力・APU) と網 (TCPSocket ほか) の今ある API は、fmruby-core の sig/ と flash/app/demo (midi_apu ほか) を読む

## やること (調べるだけ。公式の一覧・ファームの既定は変えない)

1. それぞれの gem の最新版を取り、Ruby だけで書かれているか、要る標準ライブラリ・C 拡張・Regexp ほかの機能を洗う
2. sim (Modern) に入れ、次が通るかを見る。足りない所は picoruby-cruby-compat の小さな足しで済むか、済まないなら何が要るかを書く
   (compat への足しは試しまでならしてよいが、コミットは小さな物だけ。大きな物は案として書く)
   - midilib: flash/ にある、または小さく作った .mid を読み、トラック・音符の数が CRuby と同じ。読んだ音符を端末の MIDI 出力 (APU) へ流して
     鳴る (tools/fmrb_audio_probe.rb で音を数値で確かめる)。音符を作って .mid を書き、CRuby で読み直して同じ
   - mqtt: sim の中から届く MQTT ブローカ (docker の mosquitto を手元で起こす。終わったら止める) に、publish と subscribe が通る。
     TLS は要るかどうか・今の端末の TLS で足りるかだけ見る
3. それぞれ: require の時間、VM の使用 (ピーク)、requireの道筋で踏んだ足りない物、アプリにするときの形の案 (例: .mid プレーヤ、
   MQTT のダッシュボード)、ライセンス

## 確認

- 結果は report/n7.md に表で。CRuby と比べた所はその手順も。`rake regress` は compat を直したときだけ

## 止まる条件

- 範囲外の大きな変更 (VM・ファームの網の層) が要ると分かったとき。そこで書いて返す

## 作業の決まり

- fmruby-core の本体 checkout (develop)。push しない。`rake clean_all` はしない。lib/ を直したら `rake clean`
- 実機は使わない。自分で起こしたコンテナ・プロセスは止める。コメントは ASCII、PC 固有の値を書かない。コミットはファイル名を指定して規約どおり
- family-mruby-apps は触らない
