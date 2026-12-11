#!/bin/bash
# 使い方: summarize.sh <all.csv>
# 列: 腕前,試合番号,結果,秒数,体力,最低体力,敵の体力,被弾,敵の攻撃,気付いた,回避,攻撃,怒り
awk -F, '
{
  n[$1]++; t[$1]+=$4; hits[$1]+=$8; rage[$1]+=$13
  if ($3=="win") { w[$1]++; wt[$1]+=$4; whp[$1]+=$5 }
  else { l[$1]++; lt[$1]+=$4; lhp[$1]+=$7 }
}
END {
  order[0]="first"; order[1]="second"; order[2]="third"; order[3]="skilled"
  printf "%-8s %4s %6s %9s %9s %11s %8s %6s\n", "skill","n","win%","win_sec","win_hp","lose_enemyhp","lose_sec","hits"
  for (k=0;k<4;k++) { s=order[k]; if (!n[s]) continue
    printf "%-8s %4d %5.0f%% %9.0f %9.0f %11.0f %8.0f %6.1f\n", s, n[s], 100*w[s]/n[s],
      w[s]?wt[s]/w[s]:0, w[s]?whp[s]/w[s]:0, l[s]?lhp[s]/l[s]:0, l[s]?lt[s]/l[s]:0, hits[s]/n[s] }
}' "$1"
# 攻撃の種類ごとの被弾率 (被弾 / 敵が出した数)
awk -F, '
{ split($14,h,";"); split($15,s,";"); for(i=1;i<=6;i++){H[$1,i]+=h[i]; S[$1,i]+=s[i]} seen[$1]=1 }
END {
  name[1]="slam";name[2]="bite";name[3]="sweep";name[4]="spin";name[5]="fire";name[6]="charge"
  order[0]="first"; order[1]="second"; order[2]="third"; order[3]="skilled"
  printf "hit/seen "; for(i=1;i<=6;i++) printf "%12s", name[i]; printf "\n"
  for(k=0;k<4;k++){ s0=order[k]; if(!seen[s0]) continue; printf "%-8s ", s0
    for(i=1;i<=6;i++) printf "%5d/%-4d%2s", H[s0,i], S[s0,i], ""; printf "\n" }
}' "$1"
