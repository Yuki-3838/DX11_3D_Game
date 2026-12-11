#!/bin/bash
# 使い方: run_batch.sh <出力フォルダ> <1本あたりの試合数> <腕前ごとの本数> [腕前の並び]
# 腕前ごとに、シードを変えたゲームを並列で起動し、結果の CSV を出力フォルダへ書かせる
# 設定はすべて環境変数 (DX11_SETTING_<キー>) で渡し、dev_settings.ini は書き換えない
# 1本目が起動し終わるのを待ってから残りを起動する (新しい exe の初回の検査中に同時起動しないため)
OUT="$(mkdir -p "$1" && cd "$1" && pwd)"; FIGHTS="$2"; PER="$3"; LEVELS="${4:-0 1 2 3}"
GAME="$(cd "$(dirname "$0")/../.." && pwd)"
mkdir -p "$OUT"
cd "$GAME"
export DX11_SETTING_devmode=0 DX11_SETTING_gameloop=0 DX11_SETTING_auto_start=1
export DX11_SETTING_fixed_step=1 DX11_SETTING_fps_limit=0 DX11_SETTING_mute=1
pids=()
first=1
for L in $LEVELS; do
  for i in $(seq 1 "$PER"); do
    seed=$(( L * 100 + i + ${SEED_OFFSET:-0} ))
    log="$OUT/L${L}_s${seed}.log"
    DX11_SETTING_auto_play=$L DX11_SETTING_auto_play_seed=$seed \
    DX11_SETTING_auto_play_fights=$FIGHTS \
    DX11_SETTING_auto_play_out="$(cygpath -w "$OUT")\\L${L}_s${seed}.csv" \
      timeout 3600 ./x64/Debug/DX11_3D_Game.exe > "$log" 2>&1 &
    pids+=($!)
    if [ $first = 1 ]; then
      first=0
      for t in $(seq 1 300); do grep -q "first frame drawn" "$log" 2>/dev/null && break; sleep 1; done
      if ! grep -q "first frame drawn" "$log" 2>/dev/null; then echo "first instance did not start"; exit 1; fi
    else
      sleep 8
    fi
  done
done
for p in "${pids[@]}"; do wait "$p"; done
cat "$OUT"/L*_s*.csv > "$OUT/all.csv" 2>/dev/null
echo done
