//----------------------------------------------------------------------------
//! @file  C3DShape.cpp
//! @brief 球・円錐・箱・円柱・線分・カプセルの図形クラス群の描画の実装
//----------------------------------------------------------------------------
#include <iostream>
#include "C3DShape.h"
#include "commontypes.h"
#include "SphereDrawer.h"
#include "BoxDrawer.h"
#include "CylinderDrawer.h"
#include "ConeDrawer.h"
#include "LineDrawer.h"
#include "CapsuleDrawer.h"

bool C3DShape::m_first = true;

//----------------------------------------------------------------------------
//! 最初の1回だけ、全図形の描画リソースを作成する
//----------------------------------------------------------------------------
C3DShape::C3DShape() {

    if (m_first) {
          SphereDrawerInit();
          BoxDrawerInit();
          CylinderDrawerInit();
          ConeDrawerInit(true);
          LineDrawerInit();
          CapsuleDrawerInit();
          m_first = false;
    }
}

//----------------------------------------------------------------------------
//! SRT の拡大率を半径に置き換えて描く
//----------------------------------------------------------------------------
void Sphere::Draw(SRT srt, Color col) {
     srt.scale = Vector3(m_radius, m_radius, m_radius);
     SphereDrawerDraw(srt, col);
}

//----------------------------------------------------------------------------
//! ワールド行列で変換した球を描く
//----------------------------------------------------------------------------
void Sphere::Draw(Matrix4x4 mtx, Color col) {
     Matrix4x4 scale = Matrix4x4::CreateScale(m_radius, m_radius, m_radius);
     mtx = scale * mtx;
     SphereDrawerDraw(mtx, col);
}


//----------------------------------------------------------------------------
//! SRT の拡大率を半径と高さに置き換えて描く
//----------------------------------------------------------------------------
void Cone::Draw(SRT srt,Color col) {
      srt.scale = Vector3(m_radius, m_height, m_radius);
      ConeDrawerDraw(srt, col);
}

//----------------------------------------------------------------------------
//! ワールド行列で変換した円錐を描く
//----------------------------------------------------------------------------
void Cone::Draw(Matrix4x4 mtx, Color col) {
     Matrix4x4 scale = Matrix4x4::CreateScale(m_radius, m_height, m_radius);
     mtx = scale * mtx;
     ConeDrawerDraw(mtx, col);
}

//----------------------------------------------------------------------------
//! SRT の拡大率を幅・高さ・奥行きに置き換えて描く
//----------------------------------------------------------------------------
void Box::Draw(SRT srt,Color col) {
     srt.scale = Vector3(m_width, m_height, m_depth);
     BoxDrawerDraw(srt, col);
}

//----------------------------------------------------------------------------
//! ワールド行列で変換した箱を描く
//----------------------------------------------------------------------------
void Box::Draw(Matrix4x4 mtx, Color col) {
     Matrix4x4 scale = Matrix4x4::CreateScale(m_width, m_height, m_depth);
     mtx = scale * mtx;
     BoxDrawerDraw(mtx, col);
}

//----------------------------------------------------------------------------
//! 照明による面ごとの明暗を付けず、指定色のまま描く
//----------------------------------------------------------------------------
void Box::DrawUnlit(SRT srt, Color col) {
     srt.scale = Vector3(m_width, m_height, m_depth);
     BoxDrawerDrawUnlit(srt, col);
}

//----------------------------------------------------------------------------
//! SRT の拡大率を半径と高さに置き換えて描く
//----------------------------------------------------------------------------
void Cylinder::Draw(SRT srt, Color col) {
     srt.scale = Vector3(m_radius, m_height, m_radius);
     CylinderDrawerDraw(srt, col);
}

//----------------------------------------------------------------------------
//! ワールド行列で変換した円柱を描く
//----------------------------------------------------------------------------
void Cylinder::Draw(Matrix4x4 mtx, Color col) {
     Matrix4x4 scale = Matrix4x4::CreateScale(m_radius, m_height, m_radius);
     mtx = scale * mtx;
     CylinderDrawerDraw(mtx, col);
}

//----------------------------------------------------------------------------
//! 始点と終点を行列で変換して描く。長さは生成のときの値を使う
//----------------------------------------------------------------------------
void Segment::Draw(Matrix4x4 mtx, Color col)
{
    Vector3 start = Vector3::Transform(m_start, mtx);
    Vector3 end = Vector3::Transform(m_end, mtx);

    Vector3 dir = end-start;
    SetLineWidth(m_width);
    LineDrawerDraw(m_length,start,dir,col);
}

//----------------------------------------------------------------------------
//! SRT は使わず、生成のときの始点と方向のまま描く
//----------------------------------------------------------------------------
void Segment::Draw(SRT srt, Color col)
{
    SetLineWidth(m_width);
    LineDrawerDraw(m_length, m_start, m_direction, col);
}

//----------------------------------------------------------------------------
//! SRT の拡大率を半径と高さに置き換えて、円柱だけを描く。両端の球は描かない
//----------------------------------------------------------------------------
void Capsule::Draw(SRT srt, Color col) {
    srt.scale = Vector3(m_radius, m_height, m_radius);
    CylinderDrawerDraw(srt, col);
}

//----------------------------------------------------------------------------
//! 円柱と両端の球を描く
//----------------------------------------------------------------------------
void Capsule::Draw(Matrix4x4 mtx, Color col)
{
    Matrix4x4 scale = Matrix4x4::CreateScale(m_radius, m_height, m_radius);
    Matrix4x4 cmtx = scale * mtx;
    CylinderDrawerDraw(cmtx, col);

    // 球は半径だけで拡大する。高さの拡大を掛けると縦に伸びた楕円体になる
    scale = Matrix4x4::CreateScale(m_radius, m_radius, m_radius);
    Matrix4x4 smtx = scale * mtx;
    SphereDrawerDraw(smtx, col);

    // 拡大を移動より先に掛け、移動量 m_height が半径の拡大を受けないようにする
    smtx = scale * Matrix4x4::CreateTranslation(0, m_height, 0) * mtx;
    SphereDrawerDraw(smtx, col);
}
