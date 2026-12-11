# DragonHunt

騎士1人でワイバーン1体に挑む、1対1の3Dハンティングアクションです。
敵の予兆を読んで避け、攻撃の後の隙に斬り込む読み合いを、DirectX11 と C++20 で一から組み立てています。

| 項目 | 内容 |
|---|---|
| ジャンル | 1対1の3Dハンティングアクション |
| 制作 | 個人制作(描画・アニメーション・当たり判定・敵AI・カメラ・UI・ツール) |
| 期間 | 2026年5月〜 |
| 言語 | C++20 / HLSL / C#(モーションエディター) / Python(Blender 用スクリプト) |
| API | DirectX11 / Win32 / DirectWrite / XInput / DirectInput |
| ライブラリ | Assimp(モデルとアニメーションの読み込み)、Dear ImGui(調整画面)、DirectXTK(SimpleMath のヘッダーだけ)、stb_image、stb_perlin |

技術の選び方と理由は [docs/技術解説.md](docs/技術解説.md) と [docs/スキニング技術解説.md](docs/スキニング技術解説.md) にまとめています。

## 操作方法

キーボード・マウスとゲームパッド(Xbox 配列の XInput 対応パッド)のどちらでも遊べます。
ゲームパッドがつながっている間は、戦闘中の画面右下とタイトル・リザルトの操作説明がパッドの表記になります。

| 操作 | キーボード・マウス | ゲームパッド |
|---|---|---|
| 移動 | WASD | 左スティック |
| 視点 | マウス | 右スティック |
| 弱攻撃(連打でコンボ) | 左クリック | RB |
| 強攻撃 | 右クリック | RT |
| 回避 | Space | A |
| ダッシュ | Shift(押し続ける) | LB(押し続ける) |
| ロックオン | Tab | 右スティック押し込み |
| 決定(タイトル・リザルト) | Enter / Space | A / Start |
| タイトルへ戻る(リザルト) | Esc | B |

ダッシュ中に弱攻撃を押すとダッシュ攻撃になります。

### 開発用のキー

開発用のキーとデバッグ表示は Debug ビルドだけで使えます。Release ビルドは提出用の実行ファイルのため、起動引数や `dev_settings.ini` に何を指定しても、必ずタイトル画面から始まり、ImGui のデバッグ用の画面は開きません。

| キー | 内容 |
|---|---|
| F1 | 戦闘をはじめからやり直す |
| F4 | デバッグ表示(当たり判定・調整画面)の表示を切り替える |
| F5 | タイトル → 戦闘 → リザルトの流れと、戦闘だけを繰り返す流れを切り替える |
| F6 | 攻撃のタイムラインエディターを開く・閉じる |
| 左Alt | マウスカーソルの表示を切り替える(デバッグ表示を操作するとき) |

## 開発用ツール: 攻撃のタイムラインエディター(F6)

Debug ビルドの戦闘中に F6 を押すと、ゲームを止めてプレイヤーの技(弱1〜3・強1〜3・ダッシュ攻撃)を調整する画面が開きます。

- 再生位置を動かすと、キャラクターがその瞬間の姿勢で止まり、剣先の通り道が3Dで表示されます(予兆=青・判定=赤・硬直=灰)。
- 「予兆・判定・硬直」の帯の端をドラッグして、攻撃判定が出る時間を決めます。剣の速さのグラフと、敵に当たる区間を見ながら合わせられます。
- 効果音・カメラの揺れ・火花を、好きな瞬間に置けます(行をダブルクリック、または 1 2 3 キー)。
- Ctrl+S で `assets/data/attack_timeline.txt` に保存します。ゲームは起動時にこのファイルを読みます。
- 操作の一覧は、エディターの右上の (?) にマウスを乗せると表示されます。

Visual Studio では、構成のプルダウンで「攻撃タイムライン」を選び、スタートアッププロジェクトを `Run` にして実行すると、この画面を開いた状態で起動します。

## ビルド方法

### 必要なもの

- Windows 10 / 11(64bit)
- Visual Studio 2022 または 2026 の「C++ によるデスクトップ開発」
- Windows 10 SDK
- モーションエディター(`tools/MotionEditor.Wpf`)もビルドする場合だけ .NET 8 SDK

プラットフォームツールセットは、開いた Visual Studio の既定のもの(2022 なら v143、2026 なら v145)が使われます。

### 手順

1. `DX11_3D_Game.sln` を Visual Studio で開く
2. 構成を `Release`(または `Debug`)、プラットフォームを `x64` にする
3. ソリューションエクスプローラーで `DX11_3D_Game` を右クリックし、「ビルド」を選ぶ
4. `DX11_3D_Game` をスタートアッププロジェクトにして実行する

外部ライブラリは `third_party` に、実行時に必要な Assimp の DLL はこのフォルダの直下に入っています。追加のセットアップは要りません。
.NET 8 SDK が無い環境でソリューション全体をビルドすると、モーションエディターだけがエラーになります。ゲーム本体のビルドには影響しません。

### 起動時の注意

ゲームは `assets` と `shader` を、実行時の作業フォルダから読み込みます(シェーダーは起動時にコンパイルします)。
Visual Studio から実行する場合は、プロジェクト設定でこのフォルダが作業フォルダになっています。
実行ファイルだけを別のフォルダへ移すと起動できません。

### Visual Studio が無いPCで動かす

「Developer Command Prompt for VS」から `MakeDistribution.bat` を実行すると、`dist` フォルダに実行ファイル・Assimp のリリース版 DLL・Visual C++ のランタイムの DLL・`shader`・`assets` がまとまります。
Release 構成は C/C++ のランタイムを実行ファイルへ静的にリンクしています(`/MT`)。Assimp の DLL が使うランタイムの DLL(`msvcp140.dll` など)は `dist` に同梱するため、動かすPCに再頒布可能パッケージを入れる必要はありません。DirectX11 が動く GPU は必要です。

Debug 構成のビルドは配布できません。Debug 構成はデバッグ版の CRT(`ucrtbased.dll` / `MSVCP140D.dll`)を必要とし、これは Visual Studio が入っているPCにしかなく、再頒布も許可されていないためです。Release 構成はリリース版の Assimp をリンクしており、同梱したランタイムの DLL だけで動きます。

## フォルダ構成

| フォルダ・ファイル | 内容 |
|---|---|
| `DX11_3D_Game.sln` | ソリューション |
| `DX11_3D_Game/` | ゲーム本体のプロジェクトファイル、開始点(`Main.cpp`)、戦闘データの型(`CombatDesign.h`) |
| `Application.*` `game.*` | ウィンドウの作成とゲームループ |
| `scene/` | タイトル・戦闘・リザルトのシーン |
| `gameobject/` | プレイヤー・敵・地面・壁 |
| `system/` | 描画・アニメーション・当たり判定・カメラ・サウンド・エフェクト・デバッグ用の画面 |
| `shader/` | HLSL シェーダー(起動時にコンパイル) |
| `assets/` | モデル・モーション・テクスチャ・サウンド・フォント |
| `third_party/` | Assimp と DirectXTK のヘッダー・ライブラリ |
| `tools/` | モーションエディター(C# / WPF)と Blender 用のスクリプト |
| `launch/` | Visual Studio から引数を変えて起動するための構成(`Run` プロジェクト) |
| `docs/` | 技術解説の資料 |

ソースコードのコメントは Doxygen 形式で書いています。`Doxyfile` で HTML のリファレンスを生成できます。

## 使用アセットとライセンス

| アセット | 出典・ライセンス |
|---|---|
| 騎士(`assets/model/Knight`)・ワイバーン(`assets/model/Wyvern`) | 購入アセット。このプロジェクトの閲覧・動作確認のためだけに同梱しています。再配布はできません |
| ドラゴン(`assets/model/CethielDragon`) | Cethiel's Dragon 3D(Drummyfish, Cethiel)/ CC0 |
| 予備のプレイヤー(`assets/model/FallenPaladin`) | Fallen Paladin in Corrupted Black Plate Armor(Pigcraft)/ CC BY 4.0。ゲーム用に軽量化・リギングして使用 |
| タイトル画面の小物(`assets/model/KayKitGuild`) | KayKit Dungeon Remastered(Kay Lousberg)/ CC0 |
| タイトル画面の家具・壁と床の画像(`assets/model/PolyHaven`・`assets/texture/PolyHaven`) | Poly Haven / CC0 |
| タイトル画面の曲・紙と判の音 | 自作(プログラムで波形を合成) |
| エフェクトの画像(`assets/texture/effect`) | Kenney Particle Pack / CC0 |
| 効果音・BGM(`assets/audio`) | 出典とライセンスは `assets/audio/SOURCES.txt` |
| フォント(`assets/font`) | Noto Sans JP(SIL Open Font License)、MelodyLine |

各フォルダの `CREDITS.txt` `LICENSE.txt` `SOURCES.txt` に詳しい出典を記載しています。
