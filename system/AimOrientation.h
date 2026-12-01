//----------------------------------------------------------------------------
//! @file   AimOrientation.h
//! @brief  +Y 方向を指定の向きへ回す姿勢と、その向きを円錐と球で表示するデバッグ表示
//----------------------------------------------------------------------------
#pragma once
#include "commontypes.h"
#include "utility.h"
#include "ConeDrawer.h"
#include "SphereDrawer.h"

//============================================================================
//! +Y 方向を指定の向きへ回す姿勢
//! @detail 円錐のモデルは +Y 方向を向いているため、基準の向きを +Y にしています。
//============================================================================
class AimOrientation {

    const Vector3 baseorien={0,1,0};    //!< 回転の基準の向き。円錐のモデルの向きと同じ +Y
    Quaternion m_quaternion{};          //!< baseorien を m_targetvector へ回す回転
    Vector3 m_targetvector{};           //!< 向ける先の向き。単位ベクトルを前提とする

public:
    AimOrientation() = delete;
    ~AimOrientation() {}

    //  +Y 方向を targetvector の向きへ回す姿勢を作る
    //! @param  [in] targetvector 向ける先の向き。VisualizeDirection の球の位置にも使うため、単位ベクトルを渡す
    AimOrientation(Vector3 targetvector) {
        m_quaternion = utility::CreateTargetQuaternion(
            baseorien,
            targetvector);
        m_targetvector = targetvector;
    }

    //  姿勢の回転を表す行列を返す
    Matrix4x4 ToMatrix() {
        return Matrix4x4::CreateFromQuaternion(m_quaternion);
    }

    //  向きを、centerposition から伸びる円錐と、その先端の球で表示する
    //! @param  [in] centerposition 円錐を置く位置（ワールド座標）
    //! @param  [in] coneheight     円錐の高さ。半透明の白い球の半径にも使う
    //! @param  [in] coneradius     円錐の底面の半径
    //! @param  [in] conecolor      円錐の色
    //! @param  [in] sphereradius   先端の球の半径
    //! @param  [in] spherecolor    先端の球の色
    //! @detail 向きを見比べる目安として、centerposition を中心に半径 coneheight の半透明の白い球も描画します。
    void VisualizeDirection(
        Vector3 centerposition,
        float coneheight,
        float coneradius,
        Color conecolor,
        float sphereradius,
        Color spherecolor) 
    {

        Matrix4x4 mtx = ToMatrix();
        ConeDrawerDraw(coneradius, coneheight, conecolor, 
            centerposition.x, centerposition.y, centerposition.z, 
            mtx);

        Vector3 pos = (m_targetvector* coneheight) + centerposition;
        SphereDrawerDraw(sphereradius, spherecolor, pos.x, pos.y, pos.z);

        SphereDrawerDraw(coneheight, Color(1,1,1,0.3f), centerposition.x, centerposition.y, centerposition.z);
    }
};
