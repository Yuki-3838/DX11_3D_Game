//----------------------------------------------------------------------------
//! @file  CPlaneMesh.h
//! @brief 格子状に分割した長方形の平面メッシュを作るクラス
//----------------------------------------------------------------------------
#pragma once

#include    <simplemath.h>
#include    <random>
#include    "CMesh.h"

//============================================================================
//! 格子状に分割した長方形の平面メッシュ
//! @detail 平面の中心を原点に置き、XY 平面か XZ 平面に頂点を並べます。
//!         マス1つを2枚の三角形で構成し、テクスチャはマス1つに1枚ずつ繰り返して貼ります。
//============================================================================
class CPlaneMesh : public CMesh {
public:
    //--------------------------------------------------------------
    //! 三角形1枚を構成する頂点の番号
    //--------------------------------------------------------------
    struct FACE {
        unsigned int idx[3];    //!< インデックスの並びと同じ順の頂点の番号
    };

    //--------------------------------------------------------------
    //! @name 初期化
    //--------------------------------------------------------------
    //!@{

    //  頂点とインデックスを作成する
    //! @param [in] divx   横方向のマスの数
    //! @param [in] divy   縦方向のマスの数。XZ 平面では Z 方向
    //! @param [in] width  横方向の長さ
    //! @param [in] height 縦方向の長さ。XZ 平面では Z 方向の長さ
    //! @param [in] color  全頂点の頂点カラー
    //! @param [in] normal 全頂点の法線
    //! @param [in] xzflag true で XZ 平面、false で XY 平面に頂点を並べる
    //! @param [in] cwflag true で時計回り、false で反時計回りの順にインデックスを並べる
    void Init(int divx, int divy,
        float width, float height,
        DirectX::SimpleMath::Color color,
        DirectX::SimpleMath::Vector3 normal,
        bool xzflag = false,
        bool cwflag = true);

    //!@}
    //--------------------------------------------------------------
    //! @name 頂点とインデックスの作成
    //--------------------------------------------------------------
    //!@{

    //  XY 平面に頂点を並べる
    void CreateVertex();

    //  XZ 平面に頂点を並べる
    void CreateVertexXZ();

    //  時計回りの順にインデックスを作成する
    void CreateIndexCW();

    //  CreateIndexCW と同じ三角形を、頂点の並びを逆にして作成する。表と裏が反対になる
    void CreateIndexCCW();

    //!@}
    //--------------------------------------------------------------
    //! @name 取得
    //--------------------------------------------------------------
    //!@{

    float GetWidth();
    float GetHeight();
    int GetDivX();
    int GetDivY();

    //  指定した番号の三角形を構成する頂点の番号を返す
    //! @param [in] triangleno インデックスの並びの先頭から数えた三角形の番号
    CPlaneMesh::FACE GetTriangle(int triangleno);

    //  XZ 平面上の位置が含まれるマスの番号を返す
    //! @param  [in] pos 位置。x と z だけを使う
    //! @return 左下のマスを 0 として、横方向に数えたマスの番号。範囲外の番号は 0 か最後の番号に切り詰める
    int GetSquareNo(DirectX::SimpleMath::Vector3 pos);

    //!@}

private:
    unsigned int m_divX = 1;    //!< 横方向のマスの数
    unsigned int m_divY = 1;    //!< 縦方向のマスの数

    float  m_height = 100.0f;   //!< 縦方向の長さ
    float  m_width = 100.0f;    //!< 横方向の長さ

    DirectX::SimpleMath::Color m_color;      //!< 全頂点の頂点カラー
    DirectX::SimpleMath::Vector3 m_normal;   //!< 全頂点の法線
};