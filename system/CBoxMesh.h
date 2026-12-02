//----------------------------------------------------------------------------
//! @file  CBoxMesh.h
//! @brief 原点を中心とした直方体のメッシュ
//----------------------------------------------------------------------------
#pragma once

#include    "CommonTypes.h"
#include    "CMesh.h"

//============================================================================
//! 原点を中心とした直方体のメッシュ
//! @detail 8つの角の頂点を面の間で共有し、法線は中心から各頂点への向きにします。
//!         面ごとに法線を分けないため、陰影は角を丸めたようになめらかにつながります。
//============================================================================
class CBoxMesh : public CMesh {
    //  頂点の位置を正規化して法線にする。原点が中心のため、中心から頂点への向きになる
    //! @param [in]  vec    頂点の位置
    //! @param [out] Normal 求めた法線
    void Normalize(
        Vector3 vec, 
        Vector3& Normal) {

        vec.Normalize();
        Normal = vec;

    }

public:
    //  大きさと色を保存し、頂点とインデックスを作る
    //! @param [in] width  X 方向の長さ
    //! @param [in] height Y 方向の長さ
    //! @param [in] depth  Z 方向の長さ
    //! @param [in] color  全頂点の色
    void Init(float width,
        float height,
        float depth,
        Color color)
    {
        m_lengthx = width;
        m_lengthy = height;
        m_lengthz = depth;


        m_color = color;

        CreateIndex();

        CreateVertex();
    }

    //  直方体の8つの角の頂点を作る
    void CreateVertex() {
        m_vertices.clear();

        // 要素は12個確保するが、インデックスから参照されるのは角の8個 (0〜7) だけ
        m_vertices.resize(12);
        m_vertices[0].Position.x = -(m_lengthx / 2.0f);
        m_vertices[0].Position.y = (m_lengthy / 2.0f);
        m_vertices[0].Position.z = -(m_lengthz / 2.0f);

        m_vertices[1].Position.x = (m_lengthx / 2.0f);
        m_vertices[1].Position.y = (m_lengthy / 2.0f);
        m_vertices[1].Position.z = -(m_lengthz / 2.0f);

        m_vertices[2].Position.x = (m_lengthx / 2.0f);
        m_vertices[2].Position.y = -(m_lengthy / 2.0f);
        m_vertices[2].Position.z = -(m_lengthz / 2.0f);

        m_vertices[3].Position.x = -(m_lengthx / 2.0f);
        m_vertices[3].Position.y = -(m_lengthy / 2.0f);
        m_vertices[3].Position.z = -(m_lengthz / 2.0f);

        m_vertices[4].Position.x = -(m_lengthx / 2.0f);
        m_vertices[4].Position.y = (m_lengthy / 2.0f);
        m_vertices[4].Position.z = (m_lengthz / 2.0f);

        m_vertices[5].Position.x = (m_lengthx / 2.0f);
        m_vertices[5].Position.y = (m_lengthy / 2.0f);
        m_vertices[5].Position.z = (m_lengthz / 2.0f);

        m_vertices[6].Position.x = (m_lengthx / 2.0f);
        m_vertices[6].Position.y = -(m_lengthy / 2.0f);
        m_vertices[6].Position.z = (m_lengthz / 2.0f);

        m_vertices[7].Position.x = -(m_lengthx / 2.0f);
        m_vertices[7].Position.y = -(m_lengthy / 2.0f);
        m_vertices[7].Position.z = (m_lengthz / 2.0f);

        for (int i = 0; i < 8; i++) {
            m_vertices[i].Diffuse = m_color;

            Normalize(
                m_vertices[i].Position,
                m_vertices[i].Normal);
        }
    }

    //  6面を2つずつの三角形に分けた、12個の三角形のインデックスを作る
    void CreateIndex() {
        struct FACE {
            unsigned int idx[3];
        };

        m_indices.clear();

        FACE faces[12];

        // 0〜3 は Z が負の面、4〜7 は Z が正の面の頂点。それぞれ左上から時計回りに並ぶ
        faces[0].idx[0] = 0;        // 手前 (Z が負の面)
        faces[0].idx[1] = 1;
        faces[0].idx[2] = 2;

        faces[1].idx[0] = 2;
        faces[1].idx[1] = 3;
        faces[1].idx[2] = 0;

        faces[2].idx[0] = 5;        // 奥 (Z が正の面)
        faces[2].idx[1] = 4;
        faces[2].idx[2] = 7;

        faces[3].idx[0] = 7;
        faces[3].idx[1] = 6;
        faces[3].idx[2] = 5;

        faces[4].idx[0] = 4;        // 左側 (X が負の面)
        faces[4].idx[1] = 0;
        faces[4].idx[2] = 7;

        faces[5].idx[0] = 0;
        faces[5].idx[1] = 3;
        faces[5].idx[2] = 7;

        faces[6].idx[0] = 1;        // 右側 (X が正の面)
        faces[6].idx[1] = 5;
        faces[6].idx[2] = 6;

        faces[7].idx[0] = 1;
        faces[7].idx[1] = 6;
        faces[7].idx[2] = 2;

        faces[8].idx[0] = 0;        // 上側 (Y が正の面)
        faces[8].idx[1] = 4;
        faces[8].idx[2] = 1;

        faces[9].idx[0] = 4;
        faces[9].idx[1] = 5;
        faces[9].idx[2] = 1;

        faces[10].idx[0] = 3;       // 下側 (Y が負の面)
        faces[10].idx[1] = 2;
        faces[10].idx[2] = 7;

        faces[11].idx[0] = 6;
        faces[11].idx[1] = 7;
        faces[11].idx[2] = 2;

        for (int i = 0; i < 12; i++) {
            m_indices.emplace_back(faces[i].idx[0]);
            m_indices.emplace_back(faces[i].idx[1]);
            m_indices.emplace_back(faces[i].idx[2]);
        }

    }


private:
    Color m_color;                //!< 全頂点の色
    float m_lengthx = 0.0f;       //!< X 方向の長さ
    float m_lengthy = 0.0f;       //!< Y 方向の長さ
    float m_lengthz = 0.0f;       //!< Z 方向の長さ
};