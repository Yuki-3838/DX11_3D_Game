//----------------------------------------------------------------------------
//! @file  SphereDrawer.h
//! @brief 半径1の球メッシュを1つ共有し、行列で拡大と配置をして単色の球と丸影を描く関数群
//----------------------------------------------------------------------------
#pragma once

#include    "CommonTypes.h"
#include    "transform.h"

//  共有する球メッシュとマテリアルとシェーダーを作る。描画の関数より前に呼ぶ必要がある
void SphereDrawerInit();

//  半径と中心の位置を指定して球を描く
//! @param [in] radius 球の半径
//! @param [in] col    拡散色。a は出力のアルファ値
//! @param [in] ex     中心のワールド X 座標
//! @param [in] ey     中心のワールド Y 座標
//! @param [in] ez     中心のワールド Z 座標
void SphereDrawerDraw(float radius, Color col, float ex, float ey, float ez);

//  拡大・回転・平行移動から作ったワールド行列で球を描く
//! @param [in] rts 半径1の球に掛ける拡大・回転・平行移動
//! @param [in] col 拡散色。a は出力のアルファ値
void SphereDrawerDraw(SRT rts, Color col);

//  呼び出し側で組んだワールド行列で球を描く
//! @param [in] mtx 半径1の球に掛けるワールド行列
//! @param [in] col 拡散色。a は出力のアルファ値
void SphereDrawerDraw(Matrix4x4 mtx, Color col);

//  Y 方向を薄くつぶした球を地面の上に置き、真上から見て円形の影 (ブロブシャドウ) を描く
//! @param  [in] radius      影の半径。影を落とす球の半径に合わせる
//! @param  [in] groundY     地面のワールド Y 座標
//! @param  [in] ex          影の中心のワールド X 座標。影を落とす球の位置に合わせる
//! @param  [in] ez          影の中心のワールド Z 座標。影を落とす球の位置に合わせる
//! @param  [in] shadowColor 減算ブレンドで描く前提の影の色 [例] Color(0.3f, 0.3f, 0.3f, 1)
//! @detail ブレンドステートはこの関数では設定しないため、減算ブレンドへの切り替えは呼び出し側で行います。
void SphereDrawerDrawShadow(
    float radius,
    float groundY,
    float ex, float ez,
    Color shadowColor
);

