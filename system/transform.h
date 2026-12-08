//----------------------------------------------------------------------------
//! @file   transform.h
//! @brief  拡大縮小・回転・平行移動の組と、その組から求めるワールド行列
//----------------------------------------------------------------------------
#pragma once

#include    "CommonTypes.h"

//--------------------------------------------------------------
//! 拡大縮小・回転・平行移動の組。回転はオイラー角で持つ
//--------------------------------------------------------------
struct SRT {
    Vector3 scale = { 1.0f,1.0f,1.0f };  //!< 軸ごとの拡大率（無単位）

    //! 回転角（ラジアン）。x がピッチ、y がヨー、z がロール
    Vector3 rot = { 0.0f,0.0f,0.0f };

    Vector3 pos = { 0.0f,0.0f,0.0f };    //!< 平行移動量（ワールド座標）

    //! 回転の中心。拡大縮小を適用した後のローカル座標
    Vector3 pivot = { 0.0f,0.0f,0.0f };

    //  拡大縮小、ピボットを中心にした回転、平行移動の順に適用するワールド行列を返す
    Matrix4x4 GetMatrix() const {
        Matrix4x4 tmtx;
        tmtx = Matrix4x4::CreateTranslation(pos.x, pos.y, pos.z);

        Matrix4x4 rmtx;
        rmtx = Matrix4x4::CreateFromYawPitchRoll(rot.y,rot.x,rot.z);

        // 回転の中心を原点からピボットへ移すため、回転の前にピボットを原点へ移し、回転の後に元の位置へ戻す
        Matrix4x4 pivotmtx1;
        Matrix4x4 pivotmtx2;
        pivotmtx1 = Matrix4x4::CreateTranslation(-pivot.x, -pivot.y, -pivot.z);
        pivotmtx2 = Matrix4x4::CreateTranslation(pivot.x, pivot.y, pivot.z);

        Matrix4x4 smtx;
        smtx = Matrix4x4::CreateScale(scale.x, scale.y, scale.z);

        // SimpleMath の行列は行ベクトルへ右から掛けるため、左に書いた行列から順に適用される
        Matrix4x4 mtx = smtx * pivotmtx1 * rmtx * pivotmtx2 * tmtx;

        return mtx;
    }
};

//--------------------------------------------------------------
//! SRT に回転の四元数を加えた組
//! @detail ボーンの姿勢のように、回転を球面線形補間で混ぜる場面で使います。
//--------------------------------------------------------------
struct SRTQ :public SRT{
    //! 回転の四元数。初期値は無回転
    Quaternion  quat = { 0.0f,0.0f,0.0f,1.0f };

    //  拡大率 1、無回転、原点の姿勢で初期化する
    SRTQ(){
        scale = Vector3(1, 1, 1);
        pos = Vector3(0, 0, 0);
        rot = Vector3(0, 0, 0);
        quat = Quaternion(0, 0, 0, 1);
    };
};
