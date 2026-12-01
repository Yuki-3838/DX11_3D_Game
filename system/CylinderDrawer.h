//----------------------------------------------------------------------------
//! @file  CylinderDrawer.h
//! @brief 半径1・高さ1の円柱メッシュを1つ共有し、行列で拡大と配置をして単色の円柱を描く関数群
//----------------------------------------------------------------------------
#pragma once

#include    "CommonTypes.h"

//  共有する円柱メッシュとマテリアルとシェーダーを作る。描画の関数より前に呼ぶ必要がある
void CylinderDrawerInit();

//  軸をワールドの Y 軸に合わせた円柱を、拡大と平行移動だけで描く
//! @param [in] radius 円柱の半径
//! @param [in] hieght 円柱の高さ。底面から上へ伸びる
//! @param [in] col    拡散色。a は出力のアルファ値
//! @param [in] posx   底面の中心のワールド X 座標
//! @param [in] posy   底面の中心のワールド Y 座標
//! @param [in] posz   底面の中心のワールド Z 座標
void CylinderDrawerDraw(float radius, float hieght, Color col, float posx, float posy, float posz);

//  拡大・回転・平行移動から作ったワールド行列で円柱を描く
//! @param [in] rts 半径1・高さ1の円柱に掛ける拡大・回転・平行移動
//! @param [in] col 拡散色。a は出力のアルファ値
void CylinderDrawerDraw(SRT rts, Color col);

//  呼び出し側で組んだワールド行列で円柱を描く
//! @param [in] mtx 半径1・高さ1の円柱に掛けるワールド行列
//! @param [in] col 拡散色。a は出力のアルファ値
void CylinderDrawerDraw(Matrix4x4 mtx, Color col);
