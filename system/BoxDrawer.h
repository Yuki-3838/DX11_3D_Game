//----------------------------------------------------------------------------
//! @file  BoxDrawer.h
//! @brief 原点を中心とした1辺 1 の箱のメッシュを拡大して、指定した色と姿勢の箱を描く関数群
//----------------------------------------------------------------------------
#pragma once

#include "CommonTypes.h"

//  箱のメッシュ、シェーダー、マテリアルを作成する。他の BoxDrawer 関数より先に呼ぶ
void BoxDrawerInit();

//  照明付きのシェーダーで、回転のない箱を描く
//! @param [in] width  X 方向の大きさ
//! @param [in] height Y 方向の大きさ
//! @param [in] depth  Z 方向の大きさ
//! @param [in] col    マテリアルの拡散色
//! @param [in] posx   箱の中心の X 座標
//! @param [in] posy   箱の中心の Y 座標
//! @param [in] posz   箱の中心の Z 座標
void BoxDrawerDraw(
    float width, float height, float depth,
    Color col, float posx, float posy, float posz);

//  照明付きのシェーダーで、SRT の拡大率を箱の大きさとして描く
//! @param [in] rts 箱の拡大率、回転、中心位置
//! @param [in] col マテリアルの拡散色
void BoxDrawerDraw(SRT rts, Color col);

//  照明付きのシェーダーで、ワールド行列で変換した箱を描く
//! @param [in] mtx 1辺 1 の箱に掛けるワールド行列。拡大率を含める
//! @param [in] col マテリアルの拡散色
void BoxDrawerDraw(Matrix4x4 mtx, Color col);

//  照明による面ごとの明暗を付けず、指定色のまま箱を描く
//! @param [in] rts 箱の拡大率、回転、中心位置
//! @param [in] col 全ての面に使う色
void BoxDrawerDrawUnlit(SRT rts, Color col);

