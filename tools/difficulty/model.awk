# 実測の被弾頻度と与ダメージ速度から、敵の体力 E と攻撃力の倍率 M ごとの勝率を見積もる
# 使い方: awk -v E=1500 -v M=0.65 -f model.awk
function poisson_next(rate) { return -log(1 - rand()) / rate }
function gauss() { return sqrt(-2*log(1-rand())) * cos(6.2831853*rand()) }
BEGIN {
  srand(12345)
  if (!N) N = 4000
  if (!REGEN) REGEN = 0.6667
  if (!RATIO) RATIO = 0.5
  if (!HP) HP = 100
  # 腕前ごとの実測 (調整前): 被弾/秒, 与ダメージ/秒, そのばらつき
  name[0]="first";  rate[0]=0.1365; dps[0]=12.93; sd[0]=2.26
  name[1]="second"; rate[1]=0.0990; dps[1]=13.00; sd[1]=2.18
  name[2]="third";  rate[2]=0.0646; dps[2]=12.98; sd[2]=1.18
  name[3]="skilled";rate[3]=0.0258; dps[3]=13.15; sd[3]=1.08
  # 被弾した攻撃の割合 (実測) と調整前のダメージ
  nk=5
  w[1]=0.40; dmg[1]=15   # 叩き付け
  w[2]=0.30; dmg[2]=22   # 薙ぎ払い
  w[3]=0.20; dmg[3]=18   # 尾回転
  w[4]=0.08; dmg[4]=14   # 火球
  w[5]=0.02; dmg[5]=20   # 突進
  for (k=1;k<=nk;k++) {
    d = (D[k] != "" ? D[k] : dmg[k] * M)
    dm[k] = int(d + 0.5)
  }
  if (D1!="") dm[1]=D1; if (D2!="") dm[2]=D2; if (D3!="") dm[3]=D3; if (D4!="") dm[4]=D4; if (D5!="") dm[5]=D5
  printf "E=%d M=%.2f dmg=%d/%d/%d/%d/%d regen=%.2f ratio=%.2f\n", E, M, dm[1],dm[2],dm[3],dm[4],dm[5], REGEN, RATIO
  for (s=0;s<4;s++) {
    wins=0; dealtSum=0; winTime=0; loseTime=0; losses=0
    for (i=0;i<N;i++) {
      kd = dps[s] + sd[s]*gauss(); if (kd < 4) kd = 4
      tkill = E / kd
      hp = HP; red = 0; t = 0; lastHit = -100; dead = 0
      while (1) {
        dt = poisson_next(rate[s])
        tn = t + dt
        if (tn > tkill) { tn = tkill }
        # 前の被弾から1.5秒たった後だけ、赤い部分が戻る
        regenStart = lastHit + 1.5
        if (regenStart < t) regenStart = t
        if (tn > regenStart && red > 0) { amt = (tn - regenStart) * REGEN; if (amt > red) amt = red; hp += amt; red -= amt }
        t = tn
        if (t >= tkill) break
        r = rand(); acc = 0; kk = nk
        for (k=1;k<=nk;k++) { acc += w[k]; if (r < acc) { kk = k; break } }
        before = hp; hp -= dm[kk]; lastHit = t
        if (hp <= 0) { dead = 1; break }
        red += (before - hp) * RATIO; if (red > HP - hp) red = HP - hp
      }
      if (dead) { losses++; dealtSum += (t*kd)/E; loseTime += t } else { wins++; winTime += tkill }
    }
    printf "  %-8s win=%5.1f%%  win_sec=%4.0f  lose_dealt=%3.0f%%  lose_sec=%4.0f\n", name[s], 100*wins/N, wins?winTime/wins:0, losses?100*dealtSum/losses:0, losses?loseTime/losses:0
  }
}
