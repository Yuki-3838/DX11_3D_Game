//----------------------------------------------------------------------------
//! @file   LocomotionBlendSpace.h
//! @brief  キャラクターから見た移動速度から、待機と8方向の移動クリップを混ぜる重みを求める2次元のブレンドスペース
//! @detail 速度のしきい値でクリップを切り替えると、歩き出し・走り出し・停止の瞬間に足の姿勢が飛ぶため、重みを速度に対して連続的に変えます。
//!         方向は前・右・後・左のうち移動方向を挟む隣り合う2方向を角度で配分し、歩調は待機と歩き、または歩きと走りを速さで配分します。
//!         描画とボーンに依存しない計算だけの関数です。
//----------------------------------------------------------------------------
#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace Anim
{
//============================================================================
//! @name 移動クリップの種類
//============================================================================
//!@{

//--------------------------------------------------------------
//! 移動クリップの方向
//! @detail 上から見て、前から時計回りの順に並べています。ComputeLocomotionWeights の角度の計算はこの順に依存します。
//--------------------------------------------------------------
enum class LocomotionDirection : int
{
    Forward = 0,
    Right = 1,
    Backward = 2,
    Left = 3,
    Count = 4,    //!< 方向の数
};

//--------------------------------------------------------------
//! 移動クリップの歩調
//--------------------------------------------------------------
enum class LocomotionGait : int
{
    Walk = 0,
    Run = 1,
    Count = 2,    //!< 歩調の数
};

//!@}
//============================================================================
//! @name ブレンドスペースの評価結果
//============================================================================
//!@{

//--------------------------------------------------------------
//! 1本の移動クリップと、そのクリップを混ぜる重み
//--------------------------------------------------------------
struct LocomotionClipWeight
{
    LocomotionDirection direction = LocomotionDirection::Forward;
    LocomotionGait gait = LocomotionGait::Walk;
    float weight = 0.0f;    //!< 0〜1。待機を含む全クリップの重みの合計は1
};

//--------------------------------------------------------------
//! ComputeLocomotionWeights で求めた、待機と移動クリップの重み
//--------------------------------------------------------------
struct LocomotionWeights
{
    float idle = 1.0f;    //!< 待機クリップの重み。止まっているときは1

    //! 重みが 0 より大きい移動クリップ。有効なのは先頭から movingCount 個まで
    std::array<LocomotionClipWeight, 4> moving{};

    int movingCount = 0;    //!< 0〜4
    float speed = 0.0f;     //!< 重みの計算に使った速さ。単位は引数の速度と同じ
};

//!@}

//  キャラクターから見た移動速度から、待機と移動クリップの重みを求める
//! @param  [in] velocityRight   キャラクターの右方向の速度 (ワールドの長さの単位毎秒)。負の値は左向き
//! @param  [in] velocityForward キャラクターの前方向の速度 (ワールドの長さの単位毎秒)。負の値は後ろ向き
//! @param  [in] walkSpeed       歩きクリップの足の運びと一致する速さ。0 以下のときは常に待機だけを返す
//! @param  [in] runSpeed        走りクリップの足の運びと一致する速さ。walkSpeed 以下のときは走りクリップを使わない
//! @return 待機と最大4本の移動クリップの重み。重みの合計は1
//! @detail 速さが walkSpeed 以下では待機と歩きを、walkSpeed を超えると歩きと走りを、速さで線形に配分します。
//!         方向の重みと歩調の重みの積を、各移動クリップの重みにします。
inline LocomotionWeights ComputeLocomotionWeights(
    float velocityRight, float velocityForward, float walkSpeed, float runSpeed)
{
    LocomotionWeights result{};
    const float speed = std::sqrt(velocityRight * velocityRight + velocityForward * velocityForward);
    result.speed = speed;

    // 速さが小さいと移動方向が定まらず、ごく小さな速度の変化で方向の重みが大きく変わるため、STOP_EPSILON 未満では待機の重みだけを返す
    constexpr float STOP_EPSILON = 0.5f;
    if (speed < STOP_EPSILON || walkSpeed <= 0.0f)
        return result;

    //---- 速さに合う歩調を選ぶため、待機・歩き・走りのうち隣り合う2つへ速さで重みを配分する ----
    float idleWeight = 0.0f;
    float walkWeight = 0.0f;
    float runWeight = 0.0f;
    if (speed <= walkSpeed || runSpeed <= walkSpeed)
    {
        walkWeight = std::clamp(speed / walkSpeed, 0.0f, 1.0f);
        idleWeight = 1.0f - walkWeight;
    }
    else
    {
        runWeight = std::clamp((speed - walkSpeed) / (runSpeed - walkSpeed), 0.0f, 1.0f);
        walkWeight = 1.0f - runWeight;
    }

    //---- 移動方向を挟む隣り合う2方向のクリップへ、角度で重みを配分する ----
    // 前を 0、右を π/2 とし、上から見て時計回りに増える角度 (ラジアン)。sector の整数部は LocomotionDirection の番号と一致する
    constexpr float PI_F = 3.14159265f;
    float angle = std::atan2(velocityRight, velocityForward);
    if (angle < 0.0f)
        angle += 2.0f * PI_F;
    const float sector = angle / (0.5f * PI_F);
    const int first = static_cast<int>(std::floor(sector)) % 4;
    const int second = (first + 1) % 4;
    const float secondWeight = sector - std::floor(sector);
    const float firstWeight = 1.0f - secondWeight;

    result.idle = idleWeight;
    // 重みが 0.001 以下のクリップは結果へ入れない。外した重みのぶんは、後で合計を1へ正規化し直す
    const auto push = [&result](int direction, LocomotionGait gait, float weight)
    {
        if (weight <= 0.001f || result.movingCount >= static_cast<int>(result.moving.size()))
            return;
        result.moving[result.movingCount++] = {
            static_cast<LocomotionDirection>(direction), gait, weight };
    };
    push(first, LocomotionGait::Walk, firstWeight * walkWeight);
    push(second, LocomotionGait::Walk, secondWeight * walkWeight);
    push(first, LocomotionGait::Run, firstWeight * runWeight);
    push(second, LocomotionGait::Run, secondWeight * runWeight);

    // 0.001 以下で外した重みのぶん合計が1より小さくなるため、全体を合計で割って合計を1へ戻す
    float total = result.idle;
    for (int i = 0; i < result.movingCount; ++i)
        total += result.moving[i].weight;
    if (total > 0.0001f)
    {
        result.idle /= total;
        for (int i = 0; i < result.movingCount; ++i)
            result.moving[i].weight /= total;
    }
    return result;
}
}    // namespace Anim
