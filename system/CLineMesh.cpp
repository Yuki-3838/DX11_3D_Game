//----------------------------------------------------------------------------
//! @file  CLineMesh.cpp
//! @brief 線分のメッシュの頂点とインデックスの作成
//----------------------------------------------------------------------------
#include    "CLineMesh.h"

//----------------------------------------------------------------------------
//! 始点から指定の向きへ指定の長さだけ伸びた線分の2頂点とインデックスを作る
//----------------------------------------------------------------------------
void CLineMesh::Init(
    Vector3 p1,
    Vector3 direction,
    float length)
{
    m_p1 = p1;
    m_direction = direction;
    m_length = length;

    VERTEX_3D v1{};
    v1.Position = p1;
    v1.Diffuse = m_color;
    m_vertices.emplace_back(v1);

    VERTEX_3D v2{};

    // 終点までの長さを length に一致させるため、向きを単位長さにしてから掛ける
    direction.Normalize();

    v2.Position = p1 + direction * length;
    v2.Diffuse = m_color;
    m_vertices.emplace_back(v2);

    m_indices.emplace_back(0);
    m_indices.emplace_back(1);
}

//----------------------------------------------------------------------------
//! 作成済みの2頂点の位置を書き換える。Init を呼んだ後に限り使える
//----------------------------------------------------------------------------
void CLineMesh::SetPoints(Vector3 p1, Vector3 p2)
{
    m_vertices[0].Position = p1;
    m_vertices[1].Position = p2;
}
