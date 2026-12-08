//----------------------------------------------------------------------------
//! @file   CapsuleDrawer.cpp
//! @brief  円柱と上下2つの球を組み合わせてカプセルを描画する関数群
//! @detail カプセル専用のメッシュは持たず、半径 1・高さ 1 の円柱メッシュと半径 1 の球メッシュを
//!         拡大縮小と平行移動で配置して描画します。
//----------------------------------------------------------------------------
#include "CapsuleDrawer.h"

#include "SphereDrawer.h"
#include "CylinderDrawer.h"
#include "CommonTypes.h"
#include "transform.h"

//----------------------------------------------------------------------------
//! カプセルの中心を原点として円柱と上下の球を描画し、world で変形する
//! @param [in] radius         球と円柱の半径。0 以下の場合は 1 として扱う
//! @param [in] cylinderHeight 中央の円柱部分の高さ。負の場合は 0 として扱う
//! @param [in] col            描画色
//! @param [in] world          カプセル全体に掛けるワールド行列
//----------------------------------------------------------------------------
static void DrawCapsuleParts(
    float radius,
    float cylinderHeight,
    Color col,
    const Matrix4x4& world)
{
    if (radius <= 0.0f) {
        radius = 1.0f;
    }

    if (cylinderHeight < 0.0f) {
        cylinderHeight = 0.0f;
    }

    // 円柱メッシュは底面が Y=0、上面が Y=1 の形状のため、高さの半分だけ下げてカプセルの中心を原点に合わせる
    Matrix4x4 cylinderMtx =
        Matrix4x4::CreateScale(radius, cylinderHeight, radius);

    cylinderMtx._41 = 0.0f;
    cylinderMtx._42 = -cylinderHeight * 0.5f;
    cylinderMtx._43 = 0.0f;

    CylinderDrawerDraw(cylinderMtx * world, col);

    // 上の半球にあたる球。円柱の上面の中心に置く
    Matrix4x4 topSphereMtx =
        Matrix4x4::CreateScale(radius);

    topSphereMtx._41 = 0.0f;
    topSphereMtx._42 = cylinderHeight * 0.5f;
    topSphereMtx._43 = 0.0f;

    SphereDrawerDraw(topSphereMtx * world, col);

    // 下の半球にあたる球。円柱の底面の中心に置く
    Matrix4x4 bottomSphereMtx =
        Matrix4x4::CreateScale(radius);

    bottomSphereMtx._41 = 0.0f;
    bottomSphereMtx._42 = -cylinderHeight * 0.5f;
    bottomSphereMtx._43 = 0.0f;

    SphereDrawerDraw(bottomSphereMtx * world, col);
}

//----------------------------------------------------------------------------
//! カプセルを構成する球と円柱の描画を初期化する。描画の前に呼び出す
//----------------------------------------------------------------------------
void CapsuleDrawerInit()
{
    SphereDrawerInit();
    CylinderDrawerInit();
}

//----------------------------------------------------------------------------
//! 半径と円柱部分の高さを指定し、指定した位置を中心にカプセルを描画する
//----------------------------------------------------------------------------
void CapsuleDrawerDraw(
    float radius,
    float height,
    Color col,
    float posx,
    float posy,
    float posz)
{
    Matrix4x4 world = Matrix4x4::CreateTranslation(posx, posy, posz);

    DrawCapsuleParts(
        radius,
        height,
        col,
        world);
}

//----------------------------------------------------------------------------
//! 半径 1、円柱部分の高さ 1 のカプセルを SRT の行列で変形して描画する
//----------------------------------------------------------------------------
void CapsuleDrawerDraw(SRT srt, Color col)
{
    Matrix4x4 world = srt.GetMatrix();

    DrawCapsuleParts(
        1.0f,   // 半径。大きさは srt の拡大縮小で指定する
        1.0f,   // 中央の円柱部分の高さ
        col,
        world);
}

//----------------------------------------------------------------------------
//! 半径 1、円柱部分の高さ 1 のカプセルを指定の行列で変形して描画する
//----------------------------------------------------------------------------
void CapsuleDrawerDraw(Matrix4x4 mtx, Color col)
{
    DrawCapsuleParts(
        1.0f,   // 半径。大きさは mtx の拡大縮小で指定する
        1.0f,   // 中央の円柱部分の高さ
        col,
        mtx);
}
