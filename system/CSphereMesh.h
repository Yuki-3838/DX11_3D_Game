//----------------------------------------------------------------------------
//! @file   CSphereMesh.h
//! @brief  原点を中心とする球の頂点とインデックスを、経度と緯度の分割で生成するメッシュクラス
//----------------------------------------------------------------------------
#pragma once

#include "CommonTypes.h"
#include "CMesh.h"

//============================================================================
//! 原点を中心とする球の頂点とインデックスを、経度と緯度の分割で生成するメッシュクラス
//! @detail 頂点は北極 (+Y) から南極 (-Y) へ緯度の輪ごとに並び、各輪は経度 0 と 360 度の位置に
//!         同じ座標の頂点を重ねて (経度の分割数 + 1) 個になります。
//!         インデックスは三角形リストとして並びます。
//============================================================================
class CSphereMesh : public CMesh {
public:
    //--------------------------------------------------------------
    //! @name 初期化
    //--------------------------------------------------------------
    //!@{

    //  形状の値を保存し、頂点とインデックスを生成し直す
    //! @param [in] radius              球の半径
    //! @param [in] color               全頂点に設定する頂点カラー
    //! @param [in] division_horizontal 経度方向 (横) の分割数
    //! @param [in] division_vertical   緯度方向 (縦) の分割数
    void Init(float radius,
        Color color,
        int division_horizontal,
        int division_vertical)
    {
        m_divX = division_horizontal;
        m_divY = division_vertical;
        m_radius = radius;
        m_color = color;

        CreateIndex();
        CreateVertex();
    }

    //  保存済みの分割数・半径・色から、北極から南極へ緯度の輪ごとに頂点を生成する
    void CreateVertex() {
        m_vertices.clear();

        float azimuth = 0.0f;   // 方位角 (ラジアン)。経度方向の角度で 0〜2π
        float elevation = 0.0f; // 天頂角 (ラジアン)。+Y 軸からの角度で 0〜π

        Vector3 Normal;

        for (unsigned int y = 0; y <= m_divY; y++) {
            elevation = (PI * (float)y) / (float)m_divY;
            float r = m_radius * sinf(elevation);    // この緯度の輪の半径

            for (unsigned int x = 0; x <= m_divX; x++) {
                azimuth = (2 * PI * (float)x) / (float)m_divX;

                VERTEX_3D v;
                v.Position.x = r * cosf(azimuth);
                v.Position.y = m_radius * cosf(elevation);
                v.Position.z = r * sinf(azimuth);

                // 原点を中心とする球のため、位置の向きがそのまま外向きの法線になる
                Normalize(v.Position, Normal);
                v.Normal = Normal;
                v.Diffuse = m_color;

                m_vertices.emplace_back(v);
            }
        }
    }

    //  隣り合う2つの緯度の輪の間を、四角形1つにつき三角形2つで埋めるインデックスを生成する
    void CreateIndex() {
        // 三角形1つ分の添字の組。この関数の処理では使われない
        struct FACE {
            unsigned int idx[3];
        };

        m_indices.clear();

        for (unsigned int y = 0; y < m_divY; y++) {
            for (unsigned int x = 0; x < m_divX; x++) {
                int count = (m_divX + 1) * y + x;    // 四角形の左上にあたる頂点の添字。1つの輪の頂点数は m_divX + 1

                // 四角形を count と count + m_divX + 2 を結ぶ対角線で分けた片側の三角形
                m_indices.emplace_back(count);
                m_indices.emplace_back(count + 1);
                m_indices.emplace_back(count + 1 + (m_divX + 1));

                // 同じ対角線で分けたもう片側の三角形
                m_indices.emplace_back(count);
                m_indices.emplace_back(count + (m_divX + 1) + 1);
                m_indices.emplace_back(count + (m_divX + 1));
            }
        }
    }

    //!@}

private:
    //  vec を正規化した値を Normal へ書き込む
    //! @param [in]  vec    正規化する前のベクトル
    //! @param [out] Normal 長さ 1 に正規化したベクトル
    void Normalize(Vector3 vec, Vector3& Normal) {
        vec.Normalize();
        Normal = vec;
    }

    //--------------------------------------------------------------
    //! @name 形状
    //--------------------------------------------------------------
    //!@{

    unsigned int m_divX = 1;   //!< 経度方向 (横) の分割数
    unsigned int m_divY = 1;   //!< 緯度方向 (縦) の分割数
    float m_radius = 100.0f;   //!< 球の半径
    Color m_color;             //!< 全頂点に設定する頂点カラー

    //!@}
};
