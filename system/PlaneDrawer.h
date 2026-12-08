//----------------------------------------------------------------------------
//! @file   PlaneDrawer.h
//! @brief  大きさ、向き、位置を指定した平面を単色で描画する関数群
//----------------------------------------------------------------------------
#pragma once
#include <simplemath.h>

//  描画に使う平面のメッシュ、マテリアル、シェーダーを作る。描画の前に1回呼ぶ
void PlaneDrawerInit();

//  平面を描画する
//! @param [in] rot    回転角(ラジアン)。x がピッチ、y がヨー、z がロール
//! @param [in] width  平面の幅
//! @param [in] height 平面の高さ
//! @param [in] col    平面の色
//! @param [in] posx   中心のワールド座標の x
//! @param [in] posy   中心のワールド座標の y
//! @param [in] posz   中心のワールド座標の z
void PlaneDrawerDraw(DirectX::SimpleMath::Vector3 rot,
    float width, float height,
    DirectX::SimpleMath::Color col,
    float posx, float posy, float posz);

