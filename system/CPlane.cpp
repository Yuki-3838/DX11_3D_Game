//----------------------------------------------------------------------------
//! @file  CPlane.cpp
//! @brief 三角形の3頂点から平面の方程式を求めるクラスの実装
//----------------------------------------------------------------------------
#include    "commontypes.h"
#include    "CPlane.h"

//----------------------------------------------------------------------------
//! 3頂点を通る平面の方程式を求めて保持する
//----------------------------------------------------------------------------
void CPlane::MakeEquatation(
    Vector3 p0,
    Vector3 p1,
    Vector3 p2)
{
    Plane p;
    Vector3     p0p1;
    Vector3     p1p2;
    Vector3     normal;

    p0p1 = p1 - p0;
    p1p2 = p2 - p1;

    // 2辺の外積は面に垂直になる。係数 (a, b, c) を単位法線にしておくと、平面の式に点を代入した値がそのまま平面からの符号付きの距離になる
    normal = p0p1.Cross(p1p2);
    normal.Normalize();

    // 平面上の点 p0 を代入した式が 0 になるように d を決める
    p.a = normal.x;
    p.b = normal.y;
    p.c = normal.z;
    p.d = -(p.a * p0.x + p.b * p0.y + p.c * p0.z);

    m_planeinfo.plane = p;

    m_planeinfo.p0 = p0;
    m_planeinfo.p1 = p1;
    m_planeinfo.p2 = p2;
}