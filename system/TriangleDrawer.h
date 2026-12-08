//----------------------------------------------------------------------------
//! @file   TriangleDrawer.h
//! @brief  3つの頂点を結ぶ線を、ワールド座標で単色描画するデバッグ用の関数群
//----------------------------------------------------------------------------
#pragma once

#include    "CommonTypes.h"

//  描画に使う頂点バッファ、マテリアル、シェーダーを作る。描画の前に1回呼ぶ
void TriangleDrawerInit();

//  3つの頂点を順に結ぶ線を描画する
//! @param  [in] verices 頂点のワールド座標
//! @param  [in] col     線の色
//! @detail 線の帯で描くため、頂点 2 から頂点 0 への辺は描かれません。
void TriangleDrawerDraw(
    std::array<Vector3,3> verices,
    Color col);

