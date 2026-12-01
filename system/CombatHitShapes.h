//----------------------------------------------------------------------------
//! @file   CombatHitShapes.h
//! @brief  部位ごとのカプセルで表す当たり判定（攻撃する形と攻撃を受ける形）
//! @detail 体を骨に沿ったカプセル（線分と半径）の集まりで表し、部位ごとに受ける形と攻撃する形を持たせます。
//!         骨の位置から毎フレーム作るため、首を伸ばす、尾を振る、前転で体を丸めるといった姿勢の変化がそのまま判定に反映されます。
//!         部位ごとの形で判定するため、前脚を振り下ろす攻撃の爪の内側に入った相手には当たりません。
//----------------------------------------------------------------------------
#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

#include <SimpleMath.h>

namespace Combat
{

//--------------------------------------------------------------
//! 判定の部位。デバッグ表示と、どこに当たったかの記録に使う
//! @detail 竜は頭・首・胴・尾・4本の脚・両翼、プレイヤーは頭・胴・両腕・両脚を受ける形に使います。
//!         攻撃する形にはその攻撃で振る部位（爪・頭・尾、突進なら体）を使います。
//--------------------------------------------------------------
enum class HitPart : unsigned char
{
    Head,
    Neck,
    Body,
    Tail,
    FrontLegL,
    FrontLegR,
    BackLegL,
    BackLegR,
    WingL,
    WingR,
    ArmL,
    ArmR,
    LegL,
    LegR,
    Claw,
    Count    //!< 部位の数。部位としては使わない
};

//  デバッグ表示に出す部位の日本語名を返す
//! @param  [in] part 部位
//! @return 部位の名前。範囲外の値には "?" を返す
inline const char* HitPartDebugName(HitPart part)
{
    switch (part)
    {
    case HitPart::Head:      return "頭";
    case HitPart::Neck:      return "首";
    case HitPart::Body:      return "胴";
    case HitPart::Tail:      return "尾";
    case HitPart::FrontLegL: return "左前脚";
    case HitPart::FrontLegR: return "右前脚";
    case HitPart::BackLegL:  return "左後脚";
    case HitPart::BackLegR:  return "右後脚";
    case HitPart::WingL:     return "左翼";
    case HitPart::WingR:     return "右翼";
    case HitPart::ArmL:      return "左腕";
    case HitPart::ArmR:      return "右腕";
    case HitPart::LegL:      return "左脚";
    case HitPart::LegR:      return "右脚";
    case HitPart::Claw:      return "爪";
    default:                 return "?";
    }
}

//--------------------------------------------------------------
//! 線分 a→b から半径 radius 以内の範囲を表すカプセル。a と b が同じ位置なら球
//--------------------------------------------------------------
struct HitCapsule
{
    DirectX::SimpleMath::Vector3 a{};    //!< 芯の線分の始点（ワールド座標）
    DirectX::SimpleMath::Vector3 b{};    //!< 芯の線分の終点（ワールド座標）
    float radius = 0.0f;                 //!< 芯の線分からの半径（ワールドの単位）
    HitPart part = HitPart::Body;        //!< このカプセルが表す部位
};

//! 1体ぶんの攻撃する形、または受ける形の集まり
using HitShapeList = std::vector<HitCapsule>;

//  2本の線分の上で、互いに最も近い点の組を求める
//! @param  [in]  p1 1本目の線分の始点
//! @param  [in]  q1 1本目の線分の終点
//! @param  [in]  p2 2本目の線分の始点
//! @param  [in]  q2 2本目の線分の終点
//! @param  [out] c1 1本目の線分の上で最も近い点
//! @param  [out] c2 2本目の線分の上で最も近い点
//! @return c1 と c2 の距離の2乗
//! @detail Real-Time Collision Detection 5.1.9 の方法です。長さのない線分は点として扱います。
inline float ClosestPointsSegmentSegment(
    const DirectX::SimpleMath::Vector3& p1, const DirectX::SimpleMath::Vector3& q1,
    const DirectX::SimpleMath::Vector3& p2, const DirectX::SimpleMath::Vector3& q2,
    DirectX::SimpleMath::Vector3& c1, DirectX::SimpleMath::Vector3& c2)
{
    using DirectX::SimpleMath::Vector3;
    // 長さの2乗がこの値以下の線分は点として扱う
    constexpr float EPSILON = 1.0e-6f;
    const Vector3 d1 = q1 - p1;
    const Vector3 d2 = q2 - p2;
    const Vector3 r = p1 - p2;
    const float a = d1.Dot(d1);
    const float e = d2.Dot(d2);
    const float f = d2.Dot(r);
    float s = 0.0f;    // 1本目の線分の上の位置（0 が p1、1 が q1）
    float t = 0.0f;    // 2本目の線分の上の位置（0 が p2、1 が q2）

    // 両方が点の場合は、0 での割り算を避けるため、端点どうしの距離をそのまま返す
    if (a <= EPSILON && e <= EPSILON)
    {
        c1 = p1;
        c2 = p2;
        return (c1 - c2).LengthSquared();
    }

    // 1本目だけが点の場合は、その点に最も近い2本目の上の位置を求める
    if (a <= EPSILON)
    {
        t = (std::clamp)(f / e, 0.0f, 1.0f);
    }
    else
    {
        const float c = d1.Dot(r);

        // 2本目だけが点の場合は、その点に最も近い1本目の上の位置を求める
        if (e <= EPSILON)
        {
            s = (std::clamp)(-c / a, 0.0f, 1.0f);
        }
        else
        {
            // 2本が平行で denom が 0 に近い場合は s が1つに決まらないため、s を 0 に決めて t を求める
            const float b = d1.Dot(d2);
            const float denom = a * e - b * b;
            s = denom > EPSILON ? (std::clamp)((b * f - c * e) / denom, 0.0f, 1.0f) : 0.0f;
            t = (b * s + f) / e;

            // t が線分の外に出た場合は端点に固定し、その端点に最も近い s を求め直す
            if (t < 0.0f)
            {
                t = 0.0f;
                s = (std::clamp)(-c / a, 0.0f, 1.0f);
            }
            else if (t > 1.0f)
            {
                t = 1.0f;
                s = (std::clamp)((b - c) / a, 0.0f, 1.0f);
            }
        }
    }
    c1 = p1 + d1 * s;
    c2 = p2 + d2 * t;
    return (c1 - c2).LengthSquared();
}

//  2つのカプセルが重なっているかを調べ、重なっていれば接触点を求める
//! @param  [in]  left    1つ目のカプセル
//! @param  [in]  right   2つ目のカプセル
//! @param  [out] contact 接触点。nullptr なら求めない。重なっていない場合は書き換えない
//! @retval true  重なっている
//! @retval false 重なっていない
//! @detail 接触点は2本の芯の最も近い点の間を、半径の比で分けた位置です。火花を出す位置に使います。
inline bool CapsulesOverlap(
    const HitCapsule& left,
    const HitCapsule& right,
    DirectX::SimpleMath::Vector3* contact = nullptr)
{
    DirectX::SimpleMath::Vector3 c1{};
    DirectX::SimpleMath::Vector3 c2{};
    const float distanceSquared = ClosestPointsSegmentSegment(left.a, left.b, right.a, right.b, c1, c2);
    const float reach = left.radius + right.radius;
    if (distanceSquared > reach * reach)
        return false;
    if (contact != nullptr)
    {
        // 半径が両方とも 0 の場合に 0 で割らないための下限
        const float total = (std::max)(reach, 0.0001f);
        *contact = c1 + (c2 - c1) * (left.radius / total);
    }
    return true;
}

//--------------------------------------------------------------
//! 攻撃する形と受ける形の組のうち、最初に重なったもの
//--------------------------------------------------------------
struct HitShapeContact
{
    bool hit = false;                      //!< 重なった組があったか
    int attackIndex = -1;                  //!< 攻撃する形の添字。重なりなしは -1
    int hurtIndex = -1;                    //!< 受ける形の添字。重なりなしは -1
    DirectX::SimpleMath::Vector3 point{};  //!< 接触点（ワールド座標）
};

//  攻撃する形と受ける形の全ての組を調べ、最初に重なった組を返す
//! @param  [in] attack 攻撃する形の集まり
//! @param  [in] hurt   受ける形の集まり
//! @return 最初に重なった組。重なりがなければ hit が false
inline HitShapeContact FindFirstOverlap(const HitShapeList& attack, const HitShapeList& hurt)
{
    HitShapeContact result{};
    for (int i = 0; i < static_cast<int>(attack.size()); ++i)
    {
        for (int j = 0; j < static_cast<int>(hurt.size()); ++j)
        {
            if (CapsulesOverlap(attack[static_cast<size_t>(i)], hurt[static_cast<size_t>(j)], &result.point))
            {
                result.hit = true;
                result.attackIndex = i;
                result.hurtIndex = j;
                return result;
            }
        }
    }
    return result;
}

//  形の集まりを包む軸に平行な箱を求める。粗い判定とデバッグ表示に使う
//! @param  [in]  shapes 形の集まり
//! @param  [out] outMin 箱の最小の角（ワールド座標）
//! @param  [out] outMax 箱の最大の角（ワールド座標）
//! @retval true  箱を求めた
//! @retval false 形がなく、outMin と outMax は書き換えていない
inline bool HitShapesBounds(
    const HitShapeList& shapes,
    DirectX::SimpleMath::Vector3& outMin,
    DirectX::SimpleMath::Vector3& outMax)
{
    using DirectX::SimpleMath::Vector3;
    if (shapes.empty())
        return false;

    // どの形の座標よりも外側の値から始め、形ごとに Min と Max で内側へ縮める
    outMin = Vector3(1.0e30f, 1.0e30f, 1.0e30f);
    outMax = Vector3(-1.0e30f, -1.0e30f, -1.0e30f);
    for (const HitCapsule& shape : shapes)
    {
        const Vector3 r(shape.radius, shape.radius, shape.radius);
        outMin = Vector3::Min(outMin, Vector3::Min(shape.a, shape.b) - r);
        outMax = Vector3::Max(outMax, Vector3::Max(shape.a, shape.b) + r);
    }
    return true;
}
}    // namespace Combat
