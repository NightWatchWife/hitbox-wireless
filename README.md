# Hit Boxを無線化する材料セット

<img src="docs/pair.jpg" width="800" alt="左は欲しい商品で、コントローラーの丸い端子に短い筒の形の送信機をじかに挿した、AIで作ったイメージ。右は出来上がったもので、小さい基板と電池が赤と黒と黄色の線でつながっている">

**[zipをダウンロード](https://github.com/NightWatchWife/hitbox-wireless/releases/download/v1/hitbox-wireless-kit.zip)**（プログラムと手順書が全部入っています）

SHA-256：`3ea21bee01fe58d0eb09bba3e873a739cfc42a77e41cb33692e80745c804377b`

有線のHit Boxを、自作の送信機と受信機でPCに無線でつなぐための材料です。完成品のキットではなく、**あなたのClaude（Claude Codeなど）に読ませて、自分の環境に合わせて作ってもらうための資料**です。

作ったときの話は、[ブログの記事](https://arigassama.com/articles/dev/hitbox-wireless)に書きました。動画もあります。

版：1（2026年12月26日）

## 使い方

1. 上のzipをダウンロードして展開し、フォルダーごとClaude Codeで開く。
2. 「CLAUDE.mdとdocsを全部読んで。Hit Boxを無線にしたい。先に、注意することを教えて。そのあと、手順1から1つずつ、docsの図を見せながら教えて」と頼む。
3. 部品がそろっていなければ、`docs/procedure.md`の部品表を先に見る。

ClaudeのチャットにファイルをアップロードしてもOKです。その場合、基板への書き込みは自分でします。

## 中身

| 場所 | 内容 |
|---|---|
| `CLAUDE.md` | Claudeへの説明（構成、設計で決めたこと、触ってはいけない所） |
| `docs/procedure.md` | 作る手順（図つき） |
| `docs/troubles.md` | つまずいた所と直し方、測った結果、試していないこと |
| `docs/fig/` | 手順の図（SVG） |
| `docs/steps/` | 主な作業の図（PNG） |
| `firmware/` | 送信機と受信機のプログラム、検査用のプログラム、書き込み用のスクリプト（Windows） |

## 先に読む注意

- **無保証です。** 試したのは作者の1台だけです。壊れたり、けがをしたりしても、作者は責任を負えません。自分で判断できる範囲で使ってください。
- **リポ電池は、ショートや逆接続で発火することがあります。** 赤と黒を触れ合わせない、傷を付けない、使い終わったら抜く、の3つは必ず守ってください。はんだ付けの間は、電池を離しておきます。
- **充電は、そばで見ながらにしてください。** 満充電で正しく止まるかは、まだ確かめていません。電池をつないだら、送信機のUSB-Cは充電のときだけ挿してください。やり方は`docs/procedure.md`の手順9にあります。
- **電源スイッチとケースも、まだ付けていません。** 使うたびに電池を抜き差ししています。
- **電波の設定は変えないでください。** 作者は`HitLink.h`の今の値（周波数2478MHz、GFSK 2Mbps、出力の設定値1mW）で動かしました。アンテナも、基板に付いている物のままです。
- 大会で使えるかどうかは調べていません。
- 自分で使う分には、自由に直してかまいません。

## 作業の様子

主な作業だけを並べた図です。プログラムの書き込みと検査は入っていないので、作るときは`docs/procedure.md`の順番で進めてください。先に、上の「先に読む注意」を読んでください。

<img src="docs/steps/bat-wire.png" width="480" alt="XIAOの裏に、電池用の線を付ける">

<img src="docs/steps/stack.png" width="480" alt="XIAOとBFFを、ピンで重ねる">

<img src="docs/steps/temp-wire.png" width="480" alt="電池の前に、仮の赤い線を外す">

<img src="docs/steps/battery.png" width="480" alt="電池の向きを、テスターで測る">

<img src="docs/steps/miniboost.png" width="480" alt="MiniBoostに、線を3本付ける">

<img src="docs/steps/socket.png" width="480" alt="ソケットに、赤と黒をまとめて付ける">

<img src="docs/steps/connect.png" width="480" alt="電池を差して、Hit Boxをつなぐ">

---

Hit Boxは各権利者の商標です。この資料は、Hit Box社ともAnthropic社とも関係のない、個人の記録です。
