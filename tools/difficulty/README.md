# 難易度の計測

腕前を決めた自動のプレイヤー (`system/AutoPlayer.h`) に何十試合も戦わせて、勝率を測る道具。
腕前は4段階 (0=初見 / 1=2回目 / 2=3回目 / 3=慣れた人)。目安は「初見は負けてよいが、2〜3回目で勝てる」。

## 測り方 (Git Bash)

先に Debug x64 でビルドしておく。

```bash
bash tools/difficulty/run_batch.sh <出力フォルダ> <1本あたりの試合数> <腕前ごとの本数> [腕前の並び]
bash tools/difficulty/summarize.sh <出力フォルダ>/all.csv
```

例: `bash tools/difficulty/run_batch.sh runs/a 6 3` で、腕前ごとに3本ずつ (計12本) 起動し、1本につき6試合する。

- 設定は環境変数 `DX11_SETTING_<キー>` で渡すので、`dev_settings.ini` は書き換えない
- `fixed_step=1` と `fps_limit=0` で、60fps と同じ刻みのまま早回しにする。`mute=1` で音を出さない
- 同じシードなら同じ結果になる。調整の前後を同じシードで比べる

## 見積もり

`model.awk` は、実測の「被弾の頻度」と「与ダメージの速さ」から、敵の体力 E と攻撃力の倍率 M ごとの勝率を見積もる。
中の実測値は調整前 (敵の体力2000、攻撃力1.0倍) のもの。

```bash
awk -v E=1500 -v M=0.7 -f tools/difficulty/model.awk
```

## 敵の攻撃の空振りを確かめる

`auto_play=4` (回避せず体に張り付いて斬り続ける) と `auto_play=5` (その場に立ったまま何もしない) は腕前ではなく、敵の攻撃が当たるかを見るための相手。
`player_invincible=1` と合わせると体力が減らないまま戦い続け、結果の CSV の最後の列に攻撃の種類ごとの当たった数が入る (15列目が出した数)。
`force_enemy_attack=bite` などで攻撃を1種類に固定できる。`auto_play_time_limit` で1試合の長さ (秒) を区切る。
`combat_log` を指定すると、試合ごとに `<名前>.<試合の番号>.csv` へ戦闘記録を書く。
`auto_play=6` は回避も攻撃もせず、敵の近くを横へ歩いて回り続ける (動いている相手に当たるかを見る)。

## 人が遊んだ戦闘を記録する

`dev_settings.ini` に `combat_log_dir=play_logs` を書くと、戦闘ごとに `play_logs/combat_月日_時分秒.csv` へ戦闘記録を残す (上書きしない)。
どの攻撃が何回出て、当たったか・外れたかを後から数えられる。
