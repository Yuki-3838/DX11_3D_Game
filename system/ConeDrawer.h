//----------------------------------------------------------------------------
//! @file   ConeDrawer.h
//! @brief  半径 1、高さ 1 の円錐のメッシュを1つ共有し、拡大と配置を変えて単色で描く関数群
//----------------------------------------------------------------------------
#pragma once

#include    "CommonTypes.h"
#include    "transform.h"

//  円錐のメッシュ、マテリアル、シェーダーを作る。描画の関数より前に1回呼ぶ
//! @param [in] topdownflag true は底面の中心を原点に置いた上向きの円錐、false は先端を原点に置いて +Y 側に底面がある円錐。引数名と意味が逆である点に注意
void ConeDrawerInit(bool);

//  半径と高さで拡大し、回転させずに指定の位置へ置いた円錐を描く
//! @param [in] radius 底面の半径
//! @param [in] height 円錐の高さ
//! @param [in] col    円錐の色
//! @param [in] posx   円錐の原点を置くワールド座標の X
//! @param [in] posy   円錐の原点を置くワールド座標の Y
//! @param [in] posz   円錐の原点を置くワールド座標の Z
void ConeDrawerDraw(float radius,
    float height,
    Color col,
    float posx, float posy, float posz);

//  半径と高さで拡大し、rmtx で回転させてから指定の位置へ置いた円錐を描く
//! @param [in] radius 底面の半径
//! @param [in] height 円錐の高さ
//! @param [in] col    円錐の色
//! @param [in] posx   円錐の原点を置くワールド座標の X
//! @param [in] posy   円錐の原点を置くワールド座標の Y
//! @param [in] posz   円錐の原点を置くワールド座標の Z
//! @param [in] rmtx   回転の行列。平行移動の成分は posx、posy、posz で上書きされる
void ConeDrawerDraw(
    float radius,
    float height,
    Color col,
    float posx, float posy, float posz,
    Matrix4x4 rmtx);

//  SRT から作ったワールド行列で円錐を描く
//! @param [in] rts 円錐のワールド変換。scale は半径 1、高さ 1 の円錐に対する倍率
//! @param [in] col 円錐の色
void ConeDrawerDraw(
    SRT rts,
    Color col);

//  ワールド行列をそのまま使って円錐を描く
//! @param [in] mtx 半径 1、高さ 1 の円錐に掛けるワールド行列
//! @param [in] col 円錐の色
void ConeDrawerDraw(
    Matrix4x4 mtx,
    Color col);


