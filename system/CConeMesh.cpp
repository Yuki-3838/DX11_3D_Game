//----------------------------------------------------------------------------
//! @file   CConeMesh.cpp
//! @brief  円錐のメッシュの頂点とインデックスの生成
//----------------------------------------------------------------------------
#include    <iostream>
#include    "CConeMesh.h"

//----------------------------------------------------------------------------
//! 形状の値を保存し、bottomup の指定に従って頂点とインデックスを作り直す
//----------------------------------------------------------------------------
void CConeMesh::Init(
    int     divx,
    float   radius,
    float   height,
    Color color,
    bool bottomup)
{
    m_height = height;
    m_width = 2.0f * PI * radius;       // 底面の円周の長さ
    m_radius = radius;

    m_division_x = divx;

    m_color = color;

    if (bottomup) {
        CreateVertex();
    }
    else {
        CreateVertexTopDown();
    }
}

//----------------------------------------------------------------------------
//! 底面の中心を原点、先端を +Y 側の高さ m_height に置いた上向きの円錐を生成する
//----------------------------------------------------------------------------
void CConeMesh::CreateVertex()
{
    m_vertices.clear();
    m_indices.clear();

    // 三角形を作れない分割数と、大きさのない形状にならないよう、最小の値に直す
    if (m_division_x < 3) {
        m_division_x = 3;
    }

    if (m_radius <= 0.0f) {
        m_radius = 1.0f;
    }

    if (m_height <= 0.0f) {
        m_height = 1.0f;
    }

    auto AddVertex = [&](const Vector3& pos, const Vector3& normal)
        {
            VERTEX_3D v{};

            v.Position = pos;
            v.Normal = normal;
            v.Normal.Normalize();
            v.Diffuse = m_color;

            m_vertices.emplace_back(v);
        };

    // 母線に垂直な側面の法線。側面の傾きから、水平成分 1 に対して上向きの成分は 半径 / 高さ になる
    auto MakeSideNormal = [&](float azimuth)
        {
            float c = cosf(azimuth);
            float s = sinf(azimuth);

            Vector3 n(
                c,
                m_radius / m_height,
                s
            );

            n.Normalize();
            return n;
        };

    //--------------------------------------------------------------
    // 先端の法線を三角形ごとに変えるため、側面は分割ごとに頂点を独立させる
    //--------------------------------------------------------------
    for (unsigned int i = 0; i < m_division_x; i++) {
        float azimuth0 = (2.0f * PI * static_cast<float>(i)) / static_cast<float>(m_division_x);
        float azimuth1 = (2.0f * PI * static_cast<float>(i + 1)) / static_cast<float>(m_division_x);

        Vector3 topPos(0.0f, m_height, 0.0f);

        Vector3 p0(
            m_radius * cosf(azimuth0),
            0.0f,
            m_radius * sinf(azimuth0)
        );

        Vector3 p1(
            m_radius * cosf(azimuth1),
            0.0f,
            m_radius * sinf(azimuth1)
        );

        Vector3 n0 = MakeSideNormal(azimuth0);
        Vector3 n1 = MakeSideNormal(azimuth1);

        // 先端は全ての母線が集まる点で法線が1つに決まらないため、この三角形の両端の母線の法線の中間にする
        Vector3 topNormal = n0 + n1;
        topNormal.Normalize();

        unsigned int start = static_cast<unsigned int>(m_vertices.size());

        AddVertex(topPos, topNormal);
        AddVertex(p1, n1);
        AddVertex(p0, n0);

        m_indices.emplace_back(start + 0);
        m_indices.emplace_back(start + 1);
        m_indices.emplace_back(start + 2);
    }

    //--------------------------------------------------------------
    // 底面は平面のため、中心と外周の頂点を共有して扇状に三角形を並べる
    //--------------------------------------------------------------
    unsigned int bottomCenterIndex = static_cast<unsigned int>(m_vertices.size());

    AddVertex(
        Vector3(0.0f, 0.0f, 0.0f),
        Vector3(0.0f, -1.0f, 0.0f)
    );

    unsigned int bottomRingStart = static_cast<unsigned int>(m_vertices.size());

    // 外周の最後に最初と同じ位置の頂点をもう1つ置き、最後の三角形も添字 i + 1 で閉じられるようにする
    for (unsigned int i = 0; i <= m_division_x; i++) {
        float azimuth = (2.0f * PI * static_cast<float>(i)) / static_cast<float>(m_division_x);

        Vector3 p(
            m_radius * cosf(azimuth),
            0.0f,
            m_radius * sinf(azimuth)
        );

        AddVertex(
            p,
            Vector3(0.0f, -1.0f, 0.0f)
        );
    }

    for (unsigned int i = 0; i < m_division_x; i++) {
        m_indices.emplace_back(bottomCenterIndex);
        m_indices.emplace_back(bottomRingStart + i);
        m_indices.emplace_back(bottomRingStart + i + 1);
    }
}

//----------------------------------------------------------------------------
//! 先端を原点、底面を +Y 側の高さ m_height に置いた下向きの円錐を生成する
//----------------------------------------------------------------------------
void CConeMesh::CreateVertexTopDown()
{
    m_vertices.clear();
    m_indices.clear();

    // 三角形を作れない分割数と、大きさのない形状にならないよう、最小の値に直す
    if (m_division_x < 3) {
        m_division_x = 3;
    }

    if (m_radius <= 0.0f) {
        m_radius = 1.0f;
    }

    if (m_height <= 0.0f) {
        m_height = 1.0f;
    }

    auto AddVertex = [&](const Vector3& pos, const Vector3& normal)
        {
            VERTEX_3D v{};

            v.Position = pos;
            v.Normal = normal;
            v.Normal.Normalize();
            v.Diffuse = m_color;

            m_vertices.emplace_back(v);
        };

    auto MakeSideNormal = [&](float azimuth)
        {
            float c = cosf(azimuth);
            float s = sinf(azimuth);

            // 先端が Y=0、底面が Y=m_height にあるため、側面の法線の Y 成分は負になる
            Vector3 n(
                c,
                -(m_radius / m_height),
                s
            );

            n.Normalize();
            return n;
        };

    //--------------------------------------------------------------
    // 先端の法線を三角形ごとに変えるため、側面は分割ごとに頂点を独立させる
    //--------------------------------------------------------------
    for (unsigned int i = 0; i < static_cast<unsigned int>(m_division_x); i++)
    {
        float azimuth0 =
            (2.0f * PI * static_cast<float>(i)) /
            static_cast<float>(m_division_x);

        float azimuth1 =
            (2.0f * PI * static_cast<float>(i + 1)) /
            static_cast<float>(m_division_x);

        Vector3 topPos(
            0.0f,
            0.0f,
            0.0f
        );

        Vector3 p0(
            m_radius * cosf(azimuth0),
            m_height,
            m_radius * sinf(azimuth0)
        );

        Vector3 p1(
            m_radius * cosf(azimuth1),
            m_height,
            m_radius * sinf(azimuth1)
        );

        Vector3 n0 = MakeSideNormal(azimuth0);
        Vector3 n1 = MakeSideNormal(azimuth1);

        // 先端は全ての母線が集まる点で法線が1つに決まらないため、この三角形の両端の母線の法線の中間にする
        Vector3 topNormal = n0 + n1;
        topNormal.Normalize();

        unsigned int start =
            static_cast<unsigned int>(m_vertices.size());

        AddVertex(topPos, topNormal);
        AddVertex(p0, n0);
        AddVertex(p1, n1);

        m_indices.emplace_back(start + 0);  // 先端
        m_indices.emplace_back(start + 1);  // 底面の外周のうち、この分割の始まりの点
        m_indices.emplace_back(start + 2);  // 底面の外周のうち、次の分割の始まりの点
    }

    //--------------------------------------------------------------
    // 底面は平面のため、中心と外周の頂点を共有して扇状に三角形を並べる
    //--------------------------------------------------------------
    unsigned int bottomCenterIndex =
        static_cast<unsigned int>(m_vertices.size());

    // 底面が Y=m_height 側にあるため、外向きの法線は +Y
    AddVertex(
        Vector3(0.0f, m_height, 0.0f),
        Vector3(0.0f, 1.0f, 0.0f)
    );

    unsigned int bottomRingStart =
        static_cast<unsigned int>(m_vertices.size());

    // 外周の最後に最初と同じ位置の頂点をもう1つ置き、最後の三角形も添字 i + 1 で閉じられるようにする
    for (unsigned int i = 0; i <= static_cast<unsigned int>(m_division_x); i++)
    {
        float azimuth =
            (2.0f * PI * static_cast<float>(i)) /
            static_cast<float>(m_division_x);

        Vector3 p(
            m_radius * cosf(azimuth),
            m_height,
            m_radius * sinf(azimuth)
        );

        // 底面は平面のため、外周の頂点の法線も全て外向きの +Y
        AddVertex(
            p,
            Vector3(0.0f, 1.0f, 0.0f)
        );
    }

    // 底面の外向きが CreateVertex と逆になるため、表の面が外を向くよう添字の並びを CreateVertex と逆にする
    for (unsigned int i = 0; i < static_cast<unsigned int>(m_division_x); i++)
    {
        m_indices.emplace_back(bottomCenterIndex);
        m_indices.emplace_back(bottomRingStart + i + 1);
        m_indices.emplace_back(bottomRingStart + i);
    }
}