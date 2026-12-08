//----------------------------------------------------------------------------
//! @file  CAnimationMeshBlender.cpp
//! @brief 2つのアニメーションのボーン姿勢を割合で混ぜて、ボーンの行列を求めるクラスの実装
//----------------------------------------------------------------------------
#include    <iostream>
#include <algorithm>
#include    "CAnimationMeshBlender.h"
#include    "transform.h"

//----------------------------------------------------------------------------
//! 切り替え前のアニメーションを設定する。第3引数は再生速度の倍率で、負の値は 0 に切り詰める
//----------------------------------------------------------------------------
void CAnimationMeshBlender::SetFromAnimation(
    const aiAnimation* animatiodata,
    bool loop,
    float speed)
{
    m_fromblendstate.animatiodata = animatiodata;
    m_fromblendstate.loop = loop;
    m_fromblendstate.speed = std::max(speed, 0.0f);
}

//----------------------------------------------------------------------------
//! 切り替え後のアニメーションを設定する。第3引数は再生速度の倍率で、負の値は 0 に切り詰める
//----------------------------------------------------------------------------
void CAnimationMeshBlender::SetToAnimation(
    const aiAnimation* animatiodata,
    bool loop,
    float speed)
{
    m_toblendstate.animatiodata = animatiodata;
    m_toblendstate.loop = loop;
    m_toblendstate.speed = std::max(speed, 0.0f);
}

//----------------------------------------------------------------------------
//! 親からの相対の姿勢を、ボーンごとに割合で混ぜる
//----------------------------------------------------------------------------
void CAnimationMeshBlender::BlendLocalPose(
    const std::unordered_map<std::string, SRTQ>& localposefrom,
    const std::unordered_map<std::string, SRTQ>& localposeto,
    float rate,
    std::unordered_map<std::string, SRTQ>& blendedlocalpose) {

    rate = std::clamp(rate, 0.0f, 1.0f);
    blendedlocalpose.clear();
    blendedlocalpose.reserve(std::max(localposefrom.size(), localposeto.size()));

    // 切り替え後の姿勢にあるボーンを先に混ぜる。切り替え前の姿勢に無いボーンは、拡大率 1、無回転、移動なしの姿勢から混ぜる
    for (const auto& [bone, toSrtq] : localposeto) {
        auto itFrom = localposefrom.find(bone);
        const SRTQ& fromSrtq = (itFrom != localposefrom.end()) ? itFrom->second : SRTQ();

        SRTQ blended{};
        blended.pos = Vector3::Lerp(fromSrtq.pos, toSrtq.pos, rate);
        blended.scale = Vector3::Lerp(fromSrtq.scale, toSrtq.scale, rate);
        blended.quat = Quaternion::Slerp(fromSrtq.quat, toSrtq.quat, rate);

        blendedlocalpose.emplace(bone, blended);
    }

    // 切り替え前の姿勢にだけあるボーンも行列が更新されるように、拡大率 1、無回転、移動なしの姿勢へ向けて混ぜる
    for (const auto& [bone, fromSrtq] : localposefrom) {
        if (blendedlocalpose.find(bone) != blendedlocalpose.end()) continue;
        const SRTQ& toSrtq = SRTQ();

        SRTQ blended{};
        blended.pos = Vector3::Lerp(fromSrtq.pos, toSrtq.pos, rate);
        blended.scale = Vector3::Lerp(fromSrtq.scale, toSrtq.scale, rate);
        blended.quat = Quaternion::Slerp(fromSrtq.quat, toSrtq.quat, rate);

        blendedlocalpose.emplace(bone, blended);
    }
}

//----------------------------------------------------------------------------
//! 2つのアニメーションの同じフレームの姿勢を混ぜ、ボーンの行列を求める
//----------------------------------------------------------------------------
void CAnimationMeshBlender::UpdateBlended(BoneCombMatrix& bonecombarray, int& CurrentFrame)
{
    //--------------------------------------------------------------
    // 行列にしてから混ぜると回転が正しく補間されないため、親からの相対の姿勢の段階で混ぜる
    //--------------------------------------------------------------
    std::unordered_map<std::string, SRTQ> localposefrom;
    std::unordered_map<std::string, SRTQ> localposeto;

    if (m_fromblendstate.animatiodata != nullptr) {
        BuildLocalPoseMap(m_fromblendstate.animatiodata, CurrentFrame, localposefrom);
    }

    if (m_toblendstate.animatiodata != nullptr) {
        BuildLocalPoseMap(m_toblendstate.animatiodata, CurrentFrame, localposeto);
    }

    std::unordered_map<std::string, SRTQ> blendedlocalpose;
    BlendLocalPose(localposefrom, localposeto, m_blendrate, blendedlocalpose);

    //--------------------------------------------------------------
    // 混ぜた姿勢を、親の行列を掛けたボーンの行列にする
    //--------------------------------------------------------------
    for (auto& [bonename, srtq] : blendedlocalpose) {
        // ボーン辞書のキーはアニメーションのノード名と同じため、ノード名で該当するボーンを取り出せる
        BONE* bone = &m_BoneDictionary[bonename];

        Matrix4x4 scalemtx = Matrix4x4::CreateScale(srtq.scale);
        Matrix4x4 rotmtx = Matrix4x4::CreateFromQuaternion(srtq.quat);
        Matrix4x4 transmtx = Matrix4x4::CreateTranslation(srtq.pos);

        bone->AnimationMatrix = scalemtx * rotmtx * transmtx;
    }

    // 子のボーンの行列は親の行列に依存するため、ノードの木をルートから再帰でたどって更新する
    UpdateBoneMatrix(&m_AssimpNodeNameTree, Matrix4x4::Identity);

    // 定数バッファーは列優先の行列として読み出されるため、転置して書き込む
    for (const auto& bone : m_BoneDictionary)
    {
        bonecombarray.ConstantBufferMemory.BoneCombMtx[bone.second.idx] = bone.second.Matrix.Transpose();
    }
}
