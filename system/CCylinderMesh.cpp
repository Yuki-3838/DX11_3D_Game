//----------------------------------------------------------------------------
//! @file   CCylinderMesh.cpp
//! @brief  Y 軸に沿って立つ円柱の頂点とインデックスを生成するメッシュクラス
//! @detail 側面・底面・上面では法線の向きが違うため、同じ座標の頂点でも面ごとに別の頂点として作ります。
//----------------------------------------------------------------------------
#include    <iostream>
#include    "CCylinderMesh.h"

//----------------------------------------------------------------------------
//! 形状の値を保存し、頂点とインデックスを生成し直す
//----------------------------------------------------------------------------
void CCylinderMesh::Init(
    int     divx,
    float   radius,
    float   height,
    Color color)
{
    m_height = height;
    m_width = 2.0f * PI * radius;       // 円周の長さ
    m_radius = radius;

    m_division_x = divx;

    m_color = color;

    CreateVertex();
}

//----------------------------------------------------------------------------
//! 保存済みの分割数・半径・高さ・色から、側面・底面・上面の頂点とインデックスを生成する
//----------------------------------------------------------------------------
void CCylinderMesh::CreateVertex()
{
    // Init を繰り返し呼んだ場合に、前の形状の頂点が残らないようにする
    m_vertices.clear();
    m_indices.clear();

    // 2 分割以下では側面が閉じた筒にならないため、最小の分割数を 3 にする
    if (m_division_x < 3) {
        m_division_x = 3;
    }

    // 0 以下の大きさでは形状が潰れるか裏返るため、既定の 1 に置き換える
    if (m_radius <= 0.0f) {
        m_radius = 1.0f;
    }

    if (m_height <= 0.0f) {
        m_height = 1.0f;
    }

    const unsigned int div = static_cast<unsigned int>(m_division_x);

    auto AddVertex = [&](const Vector3& position, const Vector3& normal)
        {
            VERTEX_3D v{};

            v.Position = position;

            v.Normal = normal;
            v.Normal.Normalize();

            v.Diffuse = m_color;

            m_vertices.emplace_back(v);
        };

    //--------------------------------------------------------------
    // 側面は光の当たり方を滑らかにするため、法線を中心軸から外側へ向ける
    //--------------------------------------------------------------
    // 各リングは始点と同じ位置に終点の頂点を重ねて div + 1 個とし、
    // 最後の四角形も隣の頂点の添字を i + 1 で求められるようにする
    const unsigned int sideBottomStart =
        static_cast<unsigned int>(m_vertices.size());

    // 側面の下端 (Y = 0) の輪
    for (unsigned int i = 0; i <= div; ++i)
    {
        const float azimuth =
            (2.0f * PI * static_cast<float>(i)) /
            static_cast<float>(div);

        const float c = cosf(azimuth);
        const float s = sinf(azimuth);

        Vector3 position(
            m_radius * c,
            0.0f,
            m_radius * s
        );

        // 側面は高さ方向へまっすぐ伸びるため、法線の Y 成分は 0
        Vector3 normal(
            c,
            0.0f,
            s
        );

        AddVertex(position, normal);
    }

    const unsigned int sideTopStart =
        static_cast<unsigned int>(m_vertices.size());

    // 側面の上端 (Y = 高さ) の輪
    for (unsigned int i = 0; i <= div; ++i)
    {
        const float azimuth =
            (2.0f * PI * static_cast<float>(i)) /
            static_cast<float>(div);

        const float c = cosf(azimuth);
        const float s = sinf(azimuth);

        Vector3 position(
            m_radius * c,
            m_height,
            m_radius * s
        );

        Vector3 normal(
            c,
            0.0f,
            s
        );

        AddVertex(position, normal);
    }

    // 上下の輪の隣り合う4頂点を、2つの三角形として三角形リストへ並べる
    for (unsigned int i = 0; i < div; ++i)
    {
        const unsigned int bottom0 = sideBottomStart + i;
        const unsigned int bottom1 = sideBottomStart + i + 1;
        const unsigned int top0 = sideTopStart + i;
        const unsigned int top1 = sideTopStart + i + 1;

        m_indices.emplace_back(bottom0);
        m_indices.emplace_back(top1);
        m_indices.emplace_back(bottom1);

        m_indices.emplace_back(bottom0);
        m_indices.emplace_back(top0);
        m_indices.emplace_back(top1);
    }

    //--------------------------------------------------------------
    // 底面は平らな面として光が当たるように、全頂点の法線を真下へ向ける
    //--------------------------------------------------------------
    const unsigned int bottomCenterIndex =
        static_cast<unsigned int>(m_vertices.size());

    AddVertex(
        Vector3(0.0f, 0.0f, 0.0f),
        Vector3(0.0f, -1.0f, 0.0f)
    );

    const unsigned int bottomRingStart =
        static_cast<unsigned int>(m_vertices.size());

    for (unsigned int i = 0; i <= div; ++i)
    {
        const float azimuth =
            (2.0f * PI * static_cast<float>(i)) /
            static_cast<float>(div);

        const float c = cosf(azimuth);
        const float s = sinf(azimuth);

        Vector3 position(
            m_radius * c,
            0.0f,
            m_radius * s
        );

        Vector3 normal(
            0.0f,
            -1.0f,
            0.0f
        );

        AddVertex(position, normal);
    }

    // 中心と外周の隣り合う2頂点で扇形の三角形を作る。上面とは頂点の巡回の向きが逆になる
    for (unsigned int i = 0; i < div; ++i)
    {
        m_indices.emplace_back(bottomCenterIndex);
        m_indices.emplace_back(bottomRingStart + i);
        m_indices.emplace_back(bottomRingStart + i + 1);
    }

    //--------------------------------------------------------------
    // 上面は平らな面として光が当たるように、全頂点の法線を真上へ向ける
    //--------------------------------------------------------------
    const unsigned int topCenterIndex =
        static_cast<unsigned int>(m_vertices.size());

    AddVertex(
        Vector3(0.0f, m_height, 0.0f),
        Vector3(0.0f, 1.0f, 0.0f)
    );

    const unsigned int topRingStart =
        static_cast<unsigned int>(m_vertices.size());

    for (unsigned int i = 0; i <= div; ++i)
    {
        const float azimuth =
            (2.0f * PI * static_cast<float>(i)) /
            static_cast<float>(div);

        const float c = cosf(azimuth);
        const float s = sinf(azimuth);

        Vector3 position(
            m_radius * c,
            m_height,
            m_radius * s
        );

        Vector3 normal(
            0.0f,
            1.0f,
            0.0f
        );

        AddVertex(position, normal);
    }

    // 法線の向きが底面と逆のため、頂点も底面と逆の巡回で並べ、底面と同じく円柱の外側を表面にする
    for (unsigned int i = 0; i < div; ++i)
    {
        m_indices.emplace_back(topCenterIndex);
        m_indices.emplace_back(topRingStart + i + 1);
        m_indices.emplace_back(topRingStart + i);
    }
}
