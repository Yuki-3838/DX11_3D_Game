//----------------------------------------------------------------------------
//! @file   CapsuleDrawer.h
//! @brief  円柱と上下2つの球を組み合わせてカプセルを描画する関数群
//----------------------------------------------------------------------------
#pragma once

#include    "CommonTypes.h"
#include    "renderer.h"
#include    "transform.h"

//  カプセルを構成する球と円柱の描画を初期化する。描画の前に呼び出す
void CapsuleDrawerInit();

//  半径と円柱部分の高さを指定し、指定した位置を中心にカプセルを描画する
//! @param [in] radius 球と円柱の半径。0 以下の場合は 1 として扱う
//! @param [in] height 中央の円柱部分の高さ。両端の半球を含まない。負の場合は 0 として扱う
//! @param [in] col    描画色
//! @param [in] posx   カプセルの中心の X 座標
//! @param [in] posy   カプセルの中心の Y 座標
//! @param [in] posz   カプセルの中心の Z 座標
void CapsuleDrawerDraw(
    float radius,
    float height,
    Color col,
    float posx,
    float posy,
    float posz);

//  半径 1、円柱部分の高さ 1 のカプセルを SRT の行列で変形して描画する
//! @param [in] srt 拡大縮小・回転・平行移動
//! @param [in] col 描画色
void CapsuleDrawerDraw(SRT srt, Color col);

//  半径 1、円柱部分の高さ 1 のカプセルを指定の行列で変形して描画する
//! @param [in] mtx カプセルの中心を原点とした形状に掛けるワールド行列
//! @param [in] col 描画色
void CapsuleDrawerDraw(Matrix4x4 mtx, Color col);
