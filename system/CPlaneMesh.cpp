//----------------------------------------------------------------------------
//! @file  CPlaneMesh.cpp
//! @brief 格子状に分割した長方形の平面メッシュを作るクラスの実装
//----------------------------------------------------------------------------
#include    "CPlaneMesh.h"
#include    <iostream>

//----------------------------------------------------------------------------
//! 頂点とインデックスを作成する
//----------------------------------------------------------------------------
void CPlaneMesh::Init(
    int divx, int divy,
    float width, float height,
    DirectX::SimpleMath::Color color,
    DirectX::SimpleMath::Vector3 normal,
    bool xzflag,
    bool cwflag)
{
    m_width = width;
    m_height = height;

    m_divY = divy;
    m_divX = divx;

    m_normal = normal;

    m_color = color;

    if (xzflag) {
        CreateVertexXZ();
    }
    else {
        CreateVertex();
    }

    if (cwflag) {
        CreateIndexCW();
    }
    else {
        CreateIndexCCW();
    }
}

//----------------------------------------------------------------------------
//! XY 平面に頂点を並べる
//----------------------------------------------------------------------------
void CPlaneMesh::CreateVertex() {
    m_vertices.clear();

    for (unsigned int y = 0; y <= m_divY; y++) {
        VERTEX_3D   vtx{};

        for (unsigned int x = 0; x <= m_divX; x++) {

            vtx.Position.x = -m_width / 2.0f + x * m_width / m_divX;
            vtx.Position.y = -m_height / 2.0f + y * m_height / m_divY;
            vtx.Position.z = 0.0f;

            vtx.Normal = m_normal;

            vtx.Diffuse = m_color;

            // マス1つにテクスチャを1枚ずつ繰り返して貼るため、u と v の範囲を分割数までにする
            float texu = 1.0f * m_divX;
            float texv = 1.0f * m_divY;
            vtx.TexCoord.x = (texu * x / m_divX);
            // テクスチャの v は画像の下へ向かって増えるため、Y が大きい上側の頂点ほど v を小さくし、画像が上下逆さまに貼られないようにする
            vtx.TexCoord.y = texv-(texv * y / m_divY);

            m_vertices.emplace_back(vtx);
        }
    }
}

//----------------------------------------------------------------------------
//! XZ 平面に頂点を並べる
//----------------------------------------------------------------------------
void CPlaneMesh::CreateVertexXZ() {
    m_vertices.clear();

    for (unsigned int y = 0; y <= m_divY; y++) {
        VERTEX_3D   vtx{};

        for (unsigned int x = 0; x <= m_divX; x++) {

            vtx.Position.x = -m_width / 2.0f + x * m_width / m_divX;
            vtx.Position.y = 0.0f;
            vtx.Position.z = -m_height / 2.0f + y * m_height / m_divY;

            vtx.Normal = m_normal;

            vtx.Diffuse = m_color;

            // マス1つにテクスチャを1枚ずつ繰り返して貼るため、u と v の範囲を分割数までにする
            float texu = 1.0f * m_divX;
            float texv = 1.0f * m_divY;
            vtx.TexCoord.x = (texu * x / m_divX);
            vtx.TexCoord.y = (texv * y / m_divY);

            m_vertices.emplace_back(vtx);
        }
    }
}

//----------------------------------------------------------------------------
//! 時計回りの順にインデックスを作成する
//----------------------------------------------------------------------------
void CPlaneMesh::CreateIndexCW() {
    m_indices.clear();

    // マス1つを、左下と右上を結ぶ対角線で2枚の三角形に分ける
    for (unsigned int y = 0; y < m_divY; y++) {
        for (unsigned int x = 0; x < m_divX; x++) {
            int count = (m_divX + 1) * y + x;       // このマスの左下の頂点の番号。頂点は1行に m_divX + 1 個並ぶ

            // 対角線より右下側の三角形
            {
                FACE face{};

                face.idx[0] = count;                        // 左下
                face.idx[1] = count + 1 + (m_divX + 1);     // 右上
                face.idx[2] = count + 1;                    // 右下

                m_indices.emplace_back(face.idx[0]);
                m_indices.emplace_back(face.idx[1]);
                m_indices.emplace_back(face.idx[2]);

            }

            // 対角線より左上側の三角形
            {
                FACE face{};
                face.idx[0] = count;                        // 左下
                face.idx[1] = count + (m_divX + 1);         // 左上
                face.idx[2] = count + (m_divX + 1) + 1;     // 右上

                m_indices.emplace_back(face.idx[0]);
                m_indices.emplace_back(face.idx[1]);
                m_indices.emplace_back(face.idx[2]);

            }
        }
    }
}

//----------------------------------------------------------------------------
//! CreateIndexCW と同じ三角形を、頂点の並びを逆にして作成する。表と裏が反対になる
//----------------------------------------------------------------------------
void CPlaneMesh::CreateIndexCCW() {
    m_indices.clear();

    // マス1つを、左下と右上を結ぶ対角線で2枚の三角形に分ける
    for (unsigned int y = 0; y < m_divY; y++) {
        for (unsigned int x = 0; x < m_divX; x++) {
            int count = (m_divX + 1) * y + x;       // このマスの左下の頂点の番号。頂点は1行に m_divX + 1 個並ぶ

            // 対角線より右下側の三角形。idx[1] と idx[2] を入れ替えて登録し、CreateIndexCW と逆の回り順にする
            {
                FACE face{};

                face.idx[0] = count;                        // 左下
                face.idx[1] = count + 1 + (m_divX + 1);     // 右上
                face.idx[2] = count + 1;                    // 右下

                m_indices.emplace_back(face.idx[0]);
                m_indices.emplace_back(face.idx[2]);
                m_indices.emplace_back(face.idx[1]);

            }

            // 対角線より左上側の三角形。idx[1] と idx[2] を入れ替えて登録し、CreateIndexCW と逆の回り順にする
            {
                FACE face{};
                face.idx[0] = count;                        // 左下
                face.idx[1] = count + (m_divX + 1);         // 左上
                face.idx[2] = count + (m_divX + 1) + 1;     // 右上

                m_indices.emplace_back(face.idx[0]);
                m_indices.emplace_back(face.idx[2]);
                m_indices.emplace_back(face.idx[1]);

            }
        }
    }
}

//----------------------------------------------------------------------------
//! 横方向の長さを返す
//----------------------------------------------------------------------------
float CPlaneMesh::GetWidth() {
    return m_width;
}

//----------------------------------------------------------------------------
//! 縦方向の長さを返す
//----------------------------------------------------------------------------
float CPlaneMesh::GetHeight() {
    return m_height;
}

//----------------------------------------------------------------------------
//! 横方向のマスの数を返す
//----------------------------------------------------------------------------
int CPlaneMesh::GetDivX() {
    return m_divX;
}

//----------------------------------------------------------------------------
//! 縦方向のマスの数を返す
//----------------------------------------------------------------------------
int CPlaneMesh::GetDivY() {
    return m_divY;
}

//----------------------------------------------------------------------------
//! 指定した番号の三角形を構成する頂点の番号を返す
//----------------------------------------------------------------------------
CPlaneMesh::FACE CPlaneMesh::GetTriangle(int triangleno) {

    FACE face;
    face.idx[0] = m_indices[triangleno * 3];
    face.idx[1] = m_indices[triangleno * 3 + 1];
    face.idx[2] = m_indices[triangleno * 3 + 2];
    return face;

}

//----------------------------------------------------------------------------
//! XZ 平面上の位置が含まれるマスの番号を返す
//----------------------------------------------------------------------------
int CPlaneMesh::GetSquareNo(DirectX::SimpleMath::Vector3 pos)
{
    // XZ 平面に並べたメッシュを前提とし、縦方向は Z で数える
    double x = pos.x;
    double y = pos.z;

    double planewidth = m_width;

    double planeheight = m_height;

    // 負の幅や高さを与えた場合もマスの大きさを正の値で割り算できるように、絶対値にする
    double mapchipwidth = fabs(planewidth / m_divX);
    double mapchipheight = fabs(planeheight / m_divY);

    // 平面の中心が原点のため、左下の角を原点とする座標へずらしてからマスの大きさで割る
    double relativex = x + (planewidth / 2.0);
    double relativey = y + (planeheight / 2.0);

    unsigned int mapchipx = static_cast<unsigned int>(relativex / mapchipwidth);

    unsigned int mapchipy = static_cast<unsigned int>(relativey / mapchipheight);

    // 左下のマスを 0 として、横方向に数えた番号にする
    int squareno;
    squareno = mapchipy * m_divX + mapchipx;

    if (squareno < 0) {
        squareno = 0;
    }
    else {
        if (squareno > static_cast<int>(m_divX) * static_cast<int>(m_divY) - 1) {
            squareno = m_divX * m_divY - 1;
        }
    }

    std::cout << "mapchipx mapchipy: " << mapchipx << "," << mapchipy << "," << squareno << "(" << x << "," << y << ")" << std::endl;

    return squareno;
}
