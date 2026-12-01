#pragma once
#include <simplemath.h>

// 平面描画の初期化
void PlaneDrawerInit();

// 平面描画
void PlaneDrawerDraw(DirectX::SimpleMath::Vector3 rot,
    float width, float height,
    DirectX::SimpleMath::Color col,
    float posx, float posy, float posz);

