//----------------------------------------------------------------------------
//! @file   FootLock.h
//! @brief  接地している足のつま先をワールドの位置に固定し、足の滑りを消すフットロック
//! @detail 参考資料は Daniel Holden「Inverse Kinematics and Foot Locking」(https://theorangeduck.com/page/inverse-kinematics-foot-locking) です。
//!         単位はこのゲームのワールド単位で、プレイヤーの身長が約 18、1メートルが約 10 です。
//----------------------------------------------------------------------------
#pragma once

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "commontypes.h"

namespace FootLock
{

//--------------------------------------------------------------
//! フットロックの調整値
//--------------------------------------------------------------
struct Settings
{
    //! つま先のワールドでの水平の速さ (単位/秒) がこの値を下回り、かつ地面の近くにあるときに固定する
    //! 歩きは 20、ダッシュは 45 の速さで、接地中のつま先はほぼ止まり、踏み出し中は 40 以上になる
    float lockSpeed = 8.0f;

    //! 固定中に、モーションどおりのつま先の速さ (単位/秒) がこの値を超えたら、足が地面から離れたとみなして解除する
    float unlockSpeed = 16.0f;

    //! 固定した位置からモーションどおりのつま先がこの距離より離れたら解除する
    //! 脚の長さ (股からつま先まで約 11) を超える目標には届かず、届かないまま固定し続けると脚が伸びきったまま結局滑るため、届く範囲で解除する
    float unlockDistance = 2.0f;

    //! 接地とみなす、地面からのつま先の高さ
    float groundContactHeight = 4.0f;

    //! 解除したときのずれを 0 へ戻すのにかける時間 (秒)
    float releaseBlendSeconds = 0.15f;

    //! 固定を掛けはじめてから、固定した位置へ完全に合わせるまでの時間 (秒)
    //! 0 にすると、固定が掛かった瞬間に足が目標の位置へ移る。実測で1フレームに 0.15 モデル単位動いた
    float engageBlendSeconds = 0.12f;

    //! 地面の高さ (ワールドの Y)
    float groundY = -0.3f;
};

//--------------------------------------------------------------
//! 片足のフットロックの状態
//--------------------------------------------------------------
struct FootState
{
    bool locked = false;    //!< true の間はつま先を固定している

    //! 固定した位置。Y は使わず、水平の位置だけを使う
    Vector3 lockedPosition{ 0.0f, 0.0f, 0.0f };

    //! 解除したときのずれ。releaseBlendSeconds の時間をかけて 0 へ戻す
    Vector3 releaseOffset{ 0.0f, 0.0f, 0.0f };

    float releaseTime = 0.0f;    //!< 解除してからの時間 (秒)

    //! 前のフレームのモーションどおりのつま先の位置。速さの計算に使う
    Vector3 previousAnimatedPosition{ 0.0f, 0.0f, 0.0f };

    //! false の間は前のフレームの位置がなく、速さを計算できない
    bool hasPreviousPosition = false;

    //! 固定を掛けてからの時間 (秒)。0 から engageBlendSeconds までかけて固定した位置へ合わせる
    float engageTime = 0.0f;

    float speed = 0.0f;    //!< 直近の水平の速さ (単位/秒)。デバッグ表示用

    //  固定を外し、前のフレームの位置を忘れる。固定した位置は次の固定で上書きされるため残す
    void Reset()
    {
        locked = false;
        releaseOffset = Vector3(0.0f, 0.0f, 0.0f);
        releaseTime = 0.0f;
        engageTime = 0.0f;
        hasPreviousPosition = false;
        speed = 0.0f;
    }
};

//  1フレーム分の更新を行い、モーションどおりのつま先の位置から IK の目標位置を求める
//! @param  [in,out] state            片足の状態
//! @param  [in]     animatedWorldToe モーションどおりのつま先のワールド位置
//! @param  [in]     deltaSeconds     前のフレームからの経過時間 (秒)
//! @param  [in]     settings         調整値
//! @return IK で合わせるつま先のワールド位置
//! @detail 足が滑るのは、モーションの足の速さとキャラクターが実際に進む速さが食い違うためです。
//!         接地している間はつま先の位置をワールドに固定し、その位置へ脚を2ボーンの IK で合わせます。
//!         接地は高さではなく速さで判定します。地面の高さだけで判定すると、滑っていても接地とみなされます。
//!         足首 (かかと) を固定すると腰が下がって膝が曲がりすぎた姿勢になりやすいため、固定するのはつま先です。
//!         元のモーションを崩すよりは少し滑るほうが自然に見えるため、目標へ届かないときは無理に脚を伸ばさずに解除します。
inline Vector3 Update(
    FootState& state,
    const Vector3& animatedWorldToe,
    float deltaSeconds,
    const Settings& settings)
{
    if (!state.hasPreviousPosition || deltaSeconds <= 0.0001f)
    {
        state.previousAnimatedPosition = animatedWorldToe;
        state.hasPreviousPosition = true;
        state.speed = 0.0f;
        return animatedWorldToe;
    }

    // 水平の動きだけを見る。高さは、体の一番低い点を地面に合わせる接地の計算で決まる
    // 高さも固定すると、足が宙にある間に速さが下がったときにその高さのまま固定され、立ち止まっても足が浮いたままになる
    // 足の滑りを消すのに必要なのは水平方向だけなので、高さはモーションの値をそのまま使う
    const Vector3 horizontalMove(
        animatedWorldToe.x - state.previousAnimatedPosition.x,
        0.0f,
        animatedWorldToe.z - state.previousAnimatedPosition.z);
    state.speed = horizontalMove.Length() / deltaSeconds;
    state.previousAnimatedPosition = animatedWorldToe;

    // 目標は、水平の位置は固定した位置、高さはモーションのままの位置
    const auto targetFrom = [&animatedWorldToe](const Vector3& locked)
    {
        return Vector3(locked.x, animatedWorldToe.y, locked.z);
    };

    if (state.locked)
    {
        const Vector3 offset(
            animatedWorldToe.x - state.lockedPosition.x,
            0.0f,
            animatedWorldToe.z - state.lockedPosition.z);
        const float distance = offset.Length();
        if (state.speed > settings.unlockSpeed || distance > settings.unlockDistance)
        {
            // 急に戻すと足が跳ねるため、解除したときのずれを覚えておき、少しずつ 0 へ戻す
            state.locked = false;
            state.releaseOffset = targetFrom(state.lockedPosition) - animatedWorldToe;
            state.releaseTime = 0.0f;
        }
        else
        {
            // 固定を掛けはじめは、モーションどおりの位置から固定した位置へ少しずつ近づける
            // いきなり固定した位置へ移すと、一歩ごとにそこで足が跳ねて見える
            state.engageTime += deltaSeconds;
            const float linear = std::clamp(
                state.engageTime / std::max(settings.engageBlendSeconds, 0.001f), 0.0f, 1.0f);
            const float weight = linear * linear * (3.0f - 2.0f * linear);
            const Vector3 target = targetFrom(state.lockedPosition);
            return animatedWorldToe + (target - animatedWorldToe) * weight;
        }
    }
    else if (state.speed < settings.lockSpeed &&
        animatedWorldToe.y <= settings.groundY + settings.groundContactHeight)
    {
        state.locked = true;
        state.lockedPosition = animatedWorldToe;
        state.releaseOffset = Vector3(0.0f, 0.0f, 0.0f);
        state.engageTime = 0.0f;
        return animatedWorldToe;
    }

    // 解除した直後のずれを、速度が急に変わらないように smoothstep の重みで 0 へ戻す
    if (state.releaseOffset.LengthSquared() > 0.0001f)
    {
        state.releaseTime += deltaSeconds;
        const float linear = std::clamp(
            state.releaseTime / std::max(settings.releaseBlendSeconds, 0.001f), 0.0f, 1.0f);
        const float weight = 1.0f - linear * linear * (3.0f - 2.0f * linear);
        if (linear >= 1.0f)
            state.releaseOffset = Vector3(0.0f, 0.0f, 0.0f);
        return animatedWorldToe + state.releaseOffset * weight;
    }
    return animatedWorldToe;
}

//--------------------------------------------------------------
//! 脚1本分の骨の名前
//--------------------------------------------------------------
struct LegBoneNames
{
    std::string upperLeg;    //!< 太ももの骨
    std::string lowerLeg;    //!< すねの骨
    std::string foot;        //!< 足首の骨
    std::string toe;         //!< つま先の骨

    //  4本の骨の名前が全て見つかっているかを返す
    bool IsValid() const
    {
        return !upperLeg.empty() && !lowerLeg.empty() && !foot.empty() && !toe.empty();
    }
};

//  骨の名前の一覧から左右の脚の骨を探す。見つからない骨の名前は空のまま残す
//! @param  [in]  boneNames 探す対象の骨の名前の一覧
//! @param  [out] left      左脚の骨の名前
//! @param  [out] right     右脚の骨の名前
//! @detail Mixamo の命名を想定しつつ、他の命名でも見つかるように、記号を除いて小文字にした名前の部分一致で探します。
inline void FindLegBones(
    const std::vector<std::string>& boneNames,
    LegBoneNames& left,
    LegBoneNames& right)
{
    // 命名の違いを吸収するため、区切りの記号を除き、大文字を小文字にそろえる
    const auto normalize = [](std::string value) {
        std::string result;
        result.reserve(value.size());
        for (const char c : value)
        {
            if (c == '_' || c == '-' || c == ' ' || c == ':')
                continue;
            result.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c);
        }
        return result;
    };
    for (const std::string& name : boneNames)
    {
        const std::string key = normalize(name);
        const bool isLeft = key.find("left") != std::string::npos || key.find(".l") != std::string::npos;
        const bool isRight = key.find("right") != std::string::npos || key.find(".r") != std::string::npos;
        if (!isLeft && !isRight)
            continue;
        LegBoneNames& leg = isLeft ? left : right;
        // "leg" は太ももの名前 (upleg、upperleg) にも含まれるため、太ももとつま先と足首を先に判定し、残りをすねとする
        // 同じ部位に該当する名前が複数ある場合は、最初に見つかった名前を使う
        if (key.find("upleg") != std::string::npos || key.find("upperleg") != std::string::npos ||
            key.find("thigh") != std::string::npos)
        {
            if (leg.upperLeg.empty()) leg.upperLeg = name;
        }
        else if (key.find("toebase") != std::string::npos || key.find("toe") != std::string::npos)
        {
            if (leg.toe.empty()) leg.toe = name;
        }
        else if (key.find("foot") != std::string::npos || key.find("ankle") != std::string::npos)
        {
            if (leg.foot.empty()) leg.foot = name;
        }
        else if (key.find("leg") != std::string::npos || key.find("calf") != std::string::npos ||
            key.find("shin") != std::string::npos || key.find("knee") != std::string::npos)
        {
            if (leg.lowerLeg.empty()) leg.lowerLeg = name;
        }
    }
}

}    // namespace FootLock
