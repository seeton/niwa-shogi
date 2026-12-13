# 棋譜の庭の将棋探索エンジン

このブランチでは [1手詰みの見落としと対局成績](research/king-safety/README.md) を調べています。ビルド11との比較、新しい100局の棋譜、再検証の手順を掲載しました。

[shogiAI](https://github.com/koduma/shogiAI/tree/53efd2c9ad64065270b3d3310ea5284c87a4964a) をベースにした C++17 のエンジンです。[USI 実行ファイル](src/main.cpp) と [C API](src/NiwaEngine.h) が同じ探索・局面評価処理を使います。ビルド10と11の差分は `git diff build-10 build-11 -- src tests` で確認できます。

## ビルド11の変更点

- 王手回避直後の局面でも、主要な読み筋上では静止探索中に1手詰みを調べます。連続する手順を最大128手まで保持し、詰みの手数と最終局面を検証します。
- 駒交換の損得を調べる際、最も安い駒で取り返して失敗した場合に、別の駒による取り返しも試します。交換全体で追加の分岐は最大6回です。複雑な交換をすべて網羅する保証はありません。
- 玉の位置から王手の候補を絞り、駒の移動で開く飛車や角などの利きも調べます。千日手用の局面履歴の二重保存を省きました。
- 初回の探索で付けた指し手の優先度を保持します。枝刈りが決まった後の並べ替えを減らし、王手や優先度の高い手を残します。置換表の更新は1回の走査で行います。

再現局面と期待結果は [盤面テスト](tests/niwa_board.cpp) と [探索テスト](tests/niwa_search.cpp) にあります。

## ビルドとテスト

CMake、C++17 コンパイラ、スレッド対応の標準ライブラリが必要です。計測の集計には Python 3.8 以降を使います。以下は macOS のシングル構成ビルドで、リポジトリのルートから実行します。

[つようら王11miniの配布案内](https://yaneurao.fanbox.cc/posts/12761272) から取得した評価ファイルをリポジトリ外の同じフォルダに置きます。評価ファイル、アプリ本体、署名情報は含まれません。

| ファイル | バイト数 | SHA-256 |
| --- | ---: | --- |
| nn.bin | 7,711,372 | `45323c65135da65d6c2c364eea93a5af6a285c27ebfb07eab4afbe737ef74508` |
| progress.bin | 1,003,104 | `a2d18f0564639c945b5d6469e9b437cd64a526ad4fbcef02ab1d8f547d08e5f1` |

```sh
EVAL=/absolute/path/to/eval
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DSHOGIAI_EVAL_DIR="$EVAL"
cmake --build build --parallel 1
(cd build && ctest -j1 --output-on-failure)
```

評価ファイルを指定した場合は USI 起動、盤面、記録の再生、評価関数、探索、C API、2組の静止探索検査の計8テストが実行されます。指定を省略した新規ビルドでは USI 起動、盤面、記録の再生の3テストを実行します。

USI の場合は `./build/shogi_engine` に次のコマンドを順に送り、`isready` の応答で両ファイルの読み込みを確認します。最終行の送信後、`bestmove` を受け取ってから `quit` で終了します。

```text
usi
setoption name EvalDir value /absolute/path/to/eval
setoption name Threads value 1
setoption name USI_Hash value 16
setoption name FV_SCALE value 24
isready
usinewgame
position startpos moves 7g7f 3c3d
go movetime 1400
```

## 48局面の比較

Apple M4、Apple clang 21、最適化 `-O3 -DNDEBUG`、1スレッド、置換表16 MiB、同じ11miniで計測しました。各局面の持ち時間は1.4秒です。局面ごとにプロセスを起動し、どちらを先に測るか交互に入れ替えました。評価ファイルの読み込みと初期化の時間は含みません。

| 版 | 平均探索局面数／秒 | 平均深さ | 最大時間 | やねうら王と同じ初手 |
| --- | ---: | ---: | ---: | ---: |
| [ビルド10](bench/results/build-10.txt) | 902,796 | 13.88 | 1,400.390 ms | 36/48 |
| [ビルド11](bench/results/build-11.txt) | 976,823 | 14.15 | 1,400.322 ms | 31/48 |

同一局面での再計測では平均探索速度が8.2%上がりました。[比較用の初手](bench/reference.txt) はやねうら王で以前に各1.4秒調べた結果です。初手の一致数だけでは勝率や棋力差を判定できません。局面は同じ棋譜から複数採用しており、計測値は実行環境や負荷でも変動します。

### 結果を再集計する

```sh
python3 bench/report.py
```

[入力](bench/48.usi) は収録棋譜の16局面とエンジン対局16局から2局面ずつの計48行です。先頭16行は SFEN、残りは着手履歴を含みます。結果の各行は、経過時間（µs）、最後に完了した反復の時刻（ms）、深さ、選択深さ、評価値、符号付き詰み手数、通常ノード数、静止探索ノード数、置換表ヒット数、置換表による打ち切り数、特異延長数、読み筋の順です。探索速度は両ノード数の和を実経過秒数で割り、48局面で算術平均します。

### 再計測する

```sh
mkdir -p build/old-src
git archive build-10 | tar -x -C build/old-src
cmake -S build/old-src -B build/old -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build build/old --target niwa_timed --parallel 1
python3 bench/pair.py build/old/niwa_timed build/niwa_timed "$EVAL" build/run-01
```

計測中に停止した場合は、同じコマンドで完了した局面の次から再開できます。実行ファイル、評価ファイル、局面、持ち時間を変えた場合は新しい出力先を指定します。

## やねうら王との追加100局

2026年12月13日に、[先に固定した50局面](bench/openings-50.usi) から先後を交換して各2局を対戦しました。下の結果はこの100局だけの集計です。最初の32局は別表にしています。

| ビルド11の手番 | 局数 | 勝ち | 負け | 千日手 | 200手打ち切り | 得点率 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 先手 | 50 | 23 | 26 | 0 | 1 | 47% |
| 後手 | 50 | 21 | 25 | 0 | 4 | 46% |
| 合計 | 100 | 44 | 51 | 0 | 5 | 46.5% |

同じ開始局面の2局を1組とすると、ビルド11が勝ち越したのは13組、互角が20組、負け越したのは17組でした。勝ち1点、負け0点、千日手と打ち切り各0.5点を用いています。先後2局を常に1組として復元抽出した得点率の95%区間は36.50%〜56.50%でした。乱数シードは20261213、反復は5,000回です。

### 試験条件

- 以前のビルド10とやねうら王の対局32局から、勝敗や評価値を参照せずに16〜32手目の局面を抽出しました。盤面・手番・持ち駒の同じ局面と王手のかかった局面を除外しました。元の棋譜が同じ組もあるため、上の区間は今回の出だしにおける目安です。
- Apple M4 で両者とも同じつようら王11mini、1スレッド、置換表16 MiB、定跡なし、FV_SCALE 24 を使用しました。比較相手は [やねうら王 SFNN 10.00beta](https://github.com/yaneurao/YaneuraOu/tree/b5756a56ba2412f22ef3792c7e5618f875bea6f4) です。4組のプロセスで26、26、24、24局を分担しました。各プロセス組内では片方ずつ思考します。
- 毎局 `isready` と `usinewgame` を送り、各手で `go infinite` の100ミリ秒後に `stop` を送って応答を待ちました。超過による時間切れ負けはありません。手順送信から応答までの実測値は以下の通りです。固定手順の後に200手進んだ時点で未決着なら打ち切ります。

| エンジン | 応答回数 | 中央値 | 95パーセンタイル | 最大 |
| --- | ---: | ---: | ---: | ---: |
| ビルド11 | 5,894 | 101 ms | 102 ms | 134 ms |
| やねうら王 | 5,890 | 101 ms | 102 ms | 203 ms |

[全100局の棋譜](bench/results/games-100.usi) と [条件・応答時間を含む元記録](bench/results/series100) を保存しました。C++ の再生テストと tsshogi を使い、開始手順、手番、全着手、勝敗と終局の理由を照合しました。短い持ち時間の結果から、1手1.4秒の対局での棋力差や同等性までは分かりません。

### 再集計する

```sh
python3 bench/match_stats.py bench/results/games-100.usi --expected-pairs 50
python3 bench/merge.py bench/results/series100 | cmp - bench/results/games-100.usi
```

### 新しく100局試す

上のビルド手順に加え、macOS、Node.js 22 以降、tsshogi 2.3.4、別途用意したやねうら王 SFNN の実行ファイルを使います。評価フォルダには2つの評価ファイルと、`FV_SCALE 24` の1行を記載した `eval_options.txt` を用意します。次の例では4グループを順次実行します。

```sh
set -e
Y=/absolute/path/to/yaneuraou
npm install --prefix build/js --no-save --ignore-scripts --no-audit --no-fund tsshogi@2.3.4
export NODE_PATH="$PWD/build/js/node_modules"
for i in 0 1 2 3
do
  node bench/match.cjs "$Y" build/shogi_engine "$EVAL" build/match-01 "$i"
done
python3 bench/merge.py build/match-01 > build/match-01.usi
python3 bench/match_stats.py build/match-01.usi --expected-pairs 50
```

各対局終了時に進捗を保存します。同じ条件と出力先で再実行すると完了済みの局をスキップします。条件や実行ファイルを変える場合は出力先も変えてください。実時間で制御するため、同じ条件でも手順や勝敗は変動します。

## やねうら王との最初の32局

2026年12月13日、Apple M4 上で16種類の出だしを先後交代して対局しました。両者とも1スレッド、置換表16 MiB、つようら王11mini、FV_SCALE 24、定跡なしです。各局の前に `isready` と `usinewgame` を送り、各手で `go infinite` の100ミリ秒後に `stop` を送って応答を待ちました。勝敗はビルド11から見た結果です。

| 出だし | 局数 | 勝ち | 負け | 千日手 | 200手打ち切り | 得点率 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 通常 | 16 | 9 | 4 | 2 | 1 | 65.63% |
| 追加 | 16 | 6 | 10 | 0 | 0 | 37.50% |
| 計 | 32 | 15 | 14 | 2 | 1 | 51.56% |

勝ち1点、負け0点、千日手と打ち切り各0.5点で集計しました。32局かつ短時間の結果です。1手1.4秒での勝率や棋力の同等性は確認できていません。

[対局の記録](bench/results/games.usi) は各行が先手、勝者、終局理由、開始手順の手数、初手からの USI 指し手列の順です。K がビルド11、Y がやねうら王、ハイフンは勝敗なしです。各組の2局では同じ開始手順を使います。その後の着手は最大200手です。[再生テスト](tests/replay.cpp) は全着手、先後の組、終局理由、勝敗、48局面の新旧の読み筋を検証します。

## ライセンス

上流と変更箇所の表示は [NOTICE.txt](NOTICE.txt) と [LICENSE](LICENSE) を参照してください。
