//----------------------------------------------------------------------------
//! @file  CAnimationMeshBlender.h
//! @brief 2つのアニメーションのボーン姿勢を割合で混ぜて、ボーンの行列を求めるクラス
//----------------------------------------------------------------------------
#pragma once

#include    "CAnimationMesh.h"
#include    "transform.h"

//============================================================================
//! 2つのアニメーションを混ぜて再生するアニメーションメッシュ
//! @detail 切り替え前のアニメーション (from) と切り替え後のアニメーション (to) の同じフレームの姿勢を、ボーンごとに親からの相対の姿勢で混ぜます。
//!         混ぜる割合を 0 から 1 へ徐々に変えると、2つのアニメーションの切り替えが滑らかになります。
//============================================================================
class CAnimationMeshBlender : public CAnimationMesh
{
public:
    //--------------------------------------------------------------
    //! 混ぜるアニメーション1つの再生設定
    //! @detail UpdateBlended では animatiodata だけが読み出され、timeSec、speed、loop は読み出されません。
    //--------------------------------------------------------------
    struct blendanimstate {
        //! nullptr の場合、全ボーンを拡大率 1、無回転、移動なしの姿勢として混ぜる
        const aiAnimation* animatiodata = nullptr;

        //! 再生位置 (秒)
        double             timeSec = 0.0;

        //! 再生速度の倍率。0 以上
        float              speed = 1.0f;

        //! true でループ再生
        bool               loop = true;
    };

    //  切り替え前のアニメーションを設定する。第3引数は再生速度の倍率で、負の値は 0 に切り詰める
    //! @param [in] animatiodata 切り替え前のアニメーション
    //! @param [in] loop         true でループ再生
    void SetFromAnimation(
        const aiAnimation* animatiodata,
        bool loop=true,
        float = 1.0f);

    //  切り替え後のアニメーションを設定する。第3引数は再生速度の倍率で、負の値は 0 に切り詰める
    //! @param [in] animatiodata 切り替え後のアニメーション
    //! @param [in] loop         true でループ再生
    void SetToAnimation(
        const aiAnimation* animatiodata,
        bool loop = true,
        float = 1.0f);

    //  2つのアニメーションの同じフレームの姿勢を混ぜ、ボーンの行列を求める
    //! @param [out] outBoneComb  定数バッファーへ書き込むボーンの行列の配列。転置して書き込む
    //! @param [in]  CurrentFrame 両方のアニメーションで使うフレーム番号
    void UpdateBlended(
        BoneCombMatrix& outBoneComb,
        int& CurrentFrame);

    //  混ぜる割合を設定する
    //! @param [in] rate 0 で切り替え前のアニメーションだけ、1 で切り替え後のアニメーションだけになる割合。範囲外の値は混ぜるときに 0 から 1 に切り詰める
    void SetBlendrate(float rate) {
        m_blendrate = rate;
    }

private:
    //  親からの相対の姿勢を、ボーンごとに割合で混ぜる
    //! @param [in]  localposefrom    切り替え前の姿勢。キーはボーン名
    //! @param [in]  localposeto      切り替え後の姿勢。キーはボーン名
    //! @param [in]  rate             切り替え後の姿勢の割合。0 から 1 に切り詰めて使う
    //! @param [out] blendedlocalpose 混ぜた姿勢。両方の姿勢のボーンを全て含む
    void BlendLocalPose(
        const std::unordered_map<std::string, SRTQ>& localposefrom,
        const std::unordered_map<std::string, SRTQ>& localposeto,
        float rate,
        std::unordered_map<std::string, SRTQ>& blendedlocalpose);

    //! 切り替え後の姿勢の割合。混ぜた姿勢は from * (1 - m_blendrate) + to * m_blendrate
    float   m_blendrate = 1.0f;

    blendanimstate    m_fromblendstate;    //!< 切り替え前のアニメーション
    blendanimstate    m_toblendstate;      //!< 切り替え後のアニメーション

};
