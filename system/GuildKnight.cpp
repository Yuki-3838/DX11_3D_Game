//----------------------------------------------------------------------------
//! @file   GuildKnight.cpp
//! @brief  タイトル画面の騎士の、裏のスレッドでの読み込み、クリップと IK による姿勢、描画
//----------------------------------------------------------------------------
#include "GuildKnight.h"

#include "CShader.h"
#include "CharacterModelProfile.h"
#include "meshmanager.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <unordered_map>

namespace
{
    //! 待機のクリップ。騎士のモデルに付いていた元のクリップ
    constexpr const char* IDLE_CLIP = "assets/model/Knight/anim/Knight_idle.fbx";

    //! 歩きのクリップ。剣を構えずに腕を振って歩く
    constexpr const char* WALK_CLIP = "assets/model/Knight/anim/Knight_walk_unarmed.fbx";

    constexpr const char* PELVIS_BONE = "pelvis";       //!< 腰の骨
    constexpr const char* HEAD_BONE = "head";           //!< 頭の骨
    constexpr const char* SWORD_BONE = "handr.002";     //!< 剣の部品をスキンした骨

    //! 左腕の IK の骨。指の付け根を目標へ伸ばす
    //! 先の骨は手首の骨。指の付け根の骨は手の骨ではなく手首の骨の子のため、手の骨で解くと手の形が裂ける
    const CAnimationMesh::LegIKChain LEFT_ARM{ "armupperl", "armlowerl", "wristl", "indexl1", {} };

    //! 右腕の IK の骨。依頼書を巻くときと扉を押すときに、指の付け根を目標へ伸ばす
    const CAnimationMesh::LegIKChain RIGHT_ARM{ "armupperr", "armlowerr", "wristr", "indexr1", {} };

    //! 右腕を伸ばしたときに肘を向ける向き（モデル空間）。下と体の外側へ向ける。モデルは -Z が前、-X が右
    //! 待機の姿勢のまま曲げると、体の前へ手を出したときに肘が上へ跳ね上がるため
    const Vector3 RIGHT_ELBOW_DIRECTION(-0.5f, -1.0f, 0.2f);

    //! 左腕を伸ばしたときに肘を向ける向き（モデル空間）。右腕と左右を逆にした向き
    const Vector3 LEFT_ELBOW_DIRECTION(0.5f, -1.0f, 0.2f);

    constexpr const char* LEFT_PINKY_BONE = "pinkl1";     //!< 左手の小指の付け根の骨
    constexpr const char* RIGHT_PINKY_BONE = "pinkR1";    //!< 右手の小指の付け根の骨

    //! 左手の薬指の付け根の骨。モデルでは右手の名前に ".001" を付けた名前で、"ringl1" という骨は無い
    constexpr const char* LEFT_RING_ROOT_BONE = "ringr1.001";

    //! 握った左手の指の関節の骨。指ごとに付け根から先へ並べる。拳の穴の位置を求めるのに使う
    constexpr const char* LEFT_GRIP_BONES[4][3] = {
        { "indexl1", "indexl2", "indexl3" }, { "midl1", "midl2", "midl3" },
        { LEFT_RING_ROOT_BONE, "ringl2", "ringl3" }, { "pinkl1", "pinkl2", "pinkl3" } };

    constexpr float GRIP_TOWARD_PALM = 0.15f;    //!< 拳の穴の中心を、指の関節の平均から手のひらの側へ寄せる距離（ワールドの単位）。籠手の指の太さの半分ほど

    //! 指を曲げる回転の軸（骨のローカル座標）。指の骨は Y 軸が骨の向きで、X 軸の負の向きを軸に回すと手のひらの側へ曲がる
    const Vector3 FINGER_CURL_AXIS(-1.0f, 0.0f, 0.0f);

    //! 握ったときに指の骨ごとに曲げる角度
    struct FingerCurl
    {
        const char* bone;    //!< 指の骨の名前
        float radians;       //!< 握りきったときに曲げる角度（ラジアン）
    };

    //! 左手の指を握るときの曲げ方。親指は紙を上から押さえる程度に浅く曲げる
    constexpr FingerCurl LEFT_FINGER_CURLS[] = {
        { "indexl1", 0.95f }, { "indexl2", 1.25f }, { "indexl3", 0.80f },
        { "midl1", 1.05f },   { "midl2", 1.30f },   { "midl3", 0.85f },
        { LEFT_RING_ROOT_BONE, 1.10f }, { "ringl2", 1.35f }, { "ringl3", 0.85f },
        { "pinkl1", 1.15f },  { "pinkl2", 1.35f },  { "pinkl3", 0.85f },
        { "thumbl2", 0.35f }, { "thumbl3", 0.45f },
    };

    //! 丸めた依頼書を拳に握るときに、親指へ足して曲げる角度。親指を筒の外から指の上へ掛ける
    constexpr FingerCurl LEFT_THUMB_WRAP[] = {
        { "thumbl2", 0.45f }, { "thumbl3", 0.65f },
    };

    //----------------------------------------------------------------------------
    //! クリップの再生位置（秒）を、クリップの長さを 1 とした再生位置へ変換する
    //! @param  [in] clip    クリップ
    //! @param  [in] seconds 再生位置（秒）。クリップの長さで折り返す
    //! @return クリップの長さを 1 とした再生位置（0〜1）
    //----------------------------------------------------------------------------
    float NormalizedTime(const aiAnimation* clip, float seconds)
    {
        // assimp の mTicksPerSecond が設定されていないクリップは 30 キー/秒とみなす
        const double ticksPerSecond = clip->mTicksPerSecond > 0.0 ? clip->mTicksPerSecond : 30.0;
        const double duration = std::max(1.0, clip->mDuration);
        const double ticks = std::fmod(static_cast<double>(seconds) * ticksPerSecond, duration);
        return static_cast<float>(ticks / duration);
    }
}    // namespace

//----------------------------------------------------------------------------
//! モデルとクリップの読み込みを裏のスレッドで始める
//----------------------------------------------------------------------------
void GuildKnight::StartLoading()
{
    if (m_mesh || m_loading.valid())
        return;
    if (!KnightPlayerModelAvailable())
    {
        m_failed = true;
        return;
    }
    m_mesh = std::make_unique<CAnimationMesh>();
    m_loading = std::async(std::launch::async, [this]() {
        const CharacterModelProfile profile = MakeKnightPlayerProfile();
        m_mesh->LoadWithoutRenderResources(profile.meshPath, profile.textureDirectory);
        m_mesh->ApplyModelProfile(profile);
        const bool idle = m_clips.LoadAnimation(IDLE_CLIP, "idle");
        const bool walk = m_clips.LoadAnimation(WALK_CLIP, "walk");
        return idle && walk;
    });
}

//----------------------------------------------------------------------------
//! 読み込みが終わっていれば描画の準備を済ませ、使える状態かを返す
//----------------------------------------------------------------------------
bool GuildKnight::IsReady()
{
    if (m_ready)
        return true;
    if (m_failed || !m_loading.valid())
        return false;
    if (m_loading.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return false;
    if (!m_loading.get())
    {
        m_failed = true;
        return false;
    }
    m_idleClip = m_clips.GetAnimation("idle", 0);
    m_walkClip = m_clips.GetAnimation("walk", 0);
    m_mesh->InitRenderResources();
    m_boneComb.Create();
    // 腰とその先の骨だけをクリップで動かす。腰より根元のアーマチュアの骨は、クリップに入っている倍率で体が縮むため休止姿勢のままにする
    const auto parents = m_mesh->GetDebugBoneParentNames();
    m_poseBones.clear();
    for (const std::string& name : m_mesh->GetBoneNames())
    {
        if (name == SWORD_BONE)
            continue;
        std::string bone = name;
        while (bone != PELVIS_BONE)
        {
            const auto parentIt = parents.find(bone);
            if (parentIt == parents.end())
                break;
            bone = parentIt->second;
        }
        if (bone == PELVIS_BONE)
            m_poseBones.push_back(name);
    }
    m_modelScale = MakeKnightPlayerProfile().modelScale.y;

    // 骨で変形するシェーダーは GameScene と同じものを使う。先に GameScene が登録していれば登録し直さない
    if (!ShaderManager::Contains("Shader3DSkin") || !ShaderManager::Contains("Shader3D"))
    {
        auto shader = std::make_unique<CShader>();
        shader->Create("shader/vertexLightingVS.hlsl", "shader/vertexLightingPS.hlsl");
        ShaderManager::Register<CShader>("Shader3D", std::move(shader));
        auto skinShader = std::make_unique<CShader>();
        skinShader->Create("shader/vertexLightingOneSkinVSHybrid.hlsl", "shader/vertexLightingSkinPS.hlsl");
        ShaderManager::Register<CShader>("Shader3DSkin", std::move(skinShader));
    }
    m_ready = true;
    UpdatePose(0.0f, 0.0f);
    return true;
}

//----------------------------------------------------------------------------
//! 読み込みを待ってからモデルを解放する
//----------------------------------------------------------------------------
void GuildKnight::Dispose()
{
    if (m_loading.valid())
        m_loading.wait();
    m_mesh.reset();
    m_idleClip = nullptr;
    m_walkClip = nullptr;
    m_ready = false;
}

//----------------------------------------------------------------------------
//! 足元の位置と向きを決める
//----------------------------------------------------------------------------
void GuildKnight::SetPlacement(const Vector3& feet, float yaw)
{
    m_feet = feet;
    m_yaw = yaw;
}

//----------------------------------------------------------------------------
//! クリップを進めて姿勢を作る
//----------------------------------------------------------------------------
void GuildKnight::UpdatePose(float deltaSeconds, float walkBlend)
{
    if (!m_ready)
        return;
    walkBlend = std::clamp(walkBlend, 0.0f, 1.0f);
    m_idleSeconds += deltaSeconds;
    // 歩き始めは足を出す前の姿勢から始めるため、歩きの割合が 0 の間は歩きの再生位置を進めない
    if (walkBlend > 0.0f)
        m_walkSeconds += deltaSeconds;
    else
        m_walkSeconds = 0.0f;

    // クリップの骨の平行移動はメートル、モデルの休止姿勢はセンチメートルで作られているため、
    // 平行移動は休止姿勢のまま、回転だけをクリップから取り出して混ぜる
    auto pose = m_mesh->SampleLocalPose(m_idleClip, NormalizedTime(m_idleClip, m_idleSeconds), m_poseBones);
    if (walkBlend > 0.0f)
    {
        const auto walk = m_mesh->SampleLocalPose(m_walkClip, NormalizedTime(m_walkClip, m_walkSeconds), m_poseBones);
        for (auto& [name, matrix] : pose)
        {
            const auto walkIt = walk.find(name);
            if (walkIt != walk.end())
                matrix = CAnimationMesh::BlendLocalMatrix(matrix, walkIt->second, walkBlend);
        }
    }

    // 剣の骨を縮めて剣を隠す
    const float hidden = 0.0001f;
    m_mesh->ApplyLocalPose(m_boneComb, pose, { { SWORD_BONE, Matrix4x4::CreateScale(hidden, hidden, hidden) } });
}

//----------------------------------------------------------------------------
//! 左手の指の付け根を目標の位置へ伸ばす
//----------------------------------------------------------------------------
void GuildKnight::ReachLeftHand(const Vector3& target, float weight, const HandAim& aim)
{
    ReachHand(LEFT_ARM, target, weight, &LEFT_ELBOW_DIRECTION, LEFT_PINKY_BONE, &aim);
}

//----------------------------------------------------------------------------
//! 右手の指の付け根を目標の位置へ伸ばす
//----------------------------------------------------------------------------
void GuildKnight::ReachRightHand(const Vector3& target, float weight)
{
    ReachHand(RIGHT_ARM, target, weight, &RIGHT_ELBOW_DIRECTION, RIGHT_PINKY_BONE, nullptr);
}

//----------------------------------------------------------------------------
//! 腕の指の付け根を目標の位置へ伸ばす
//----------------------------------------------------------------------------
void GuildKnight::ReachHand(const CAnimationMesh::LegIKChain& arm, const Vector3& target, float weight,
    const Vector3* elbowDirection, const char* pinkyBone, const HandAim* aim)
{
    if (!m_ready || weight <= 0.0f)
        return;
    Vector3 finger;
    if (!m_mesh->GetBoneModelPosition(arm.toe, finger))
        return;
    const Matrix4x4 toModel = WorldMatrix().Invert();
    const Vector3 goal = Vector3::Transform(target, toModel);
    const float amount = std::clamp(weight, 0.0f, 1.0f);
    const Vector3 blended = finger + (goal - finger) * amount;

    // 手首の向きを回して手の向きを決める。回した分は weight の割合だけ加える
    // aim があれば、指の向きと手のひらの向きをその向きへ揃える
    // aim が無く肘の向きを決める腕では、指の向きを肩から目標へ向かう線に揃える。クリップの手の向きのまま指の付け根を目標へ置くと、
    // 指が下を向いた手の上に手首が来て、手が逆さまに見えるため
    Matrix4x4 handOrientation;
    const Matrix4x4* orientation = nullptr;
    const auto& matrices = m_mesh->GetDebugBoneMatrices();
    const auto handIt = matrices.find(arm.foot);
    Vector3 shoulder, wrist, pinky;
    if (handIt != matrices.end() && m_mesh->GetBoneModelPosition(arm.upperLeg, shoulder) &&
        m_mesh->GetBoneModelPosition(arm.foot, wrist) && m_mesh->GetBoneModelPosition(pinkyBone, pinky))
    {
        Quaternion turn = Quaternion::Identity;
        bool turned = false;
        if (aim != nullptr)
        {
            // 今の手と、向けたい手の、指の向きと手のひらの向きと残りの1軸を並べた基底を作り、前者を後者へ移す回転を求める
            const auto basis = [](Vector3 fingerDirection, Vector3 palmDirection, Matrix4x4& out) {
                if (fingerDirection.LengthSquared() < 0.000001f)
                    return false;
                fingerDirection.Normalize();
                palmDirection -= fingerDirection * fingerDirection.Dot(palmDirection);
                if (palmDirection.LengthSquared() < 0.000001f)
                    return false;
                palmDirection.Normalize();
                const Vector3 third = fingerDirection.Cross(palmDirection);
                out = Matrix4x4(fingerDirection, palmDirection, third);
                return true;
            };
            // 左手と右手で、人差し指と小指の並びから求めた面の向きが手のひらの側か甲の側かが逆になる
            Vector3 palmNow = (finger - wrist).Cross(pinky - wrist);
            if (arm.toe == RIGHT_ARM.toe)
                palmNow = -palmNow;
            Matrix4x4 now, wanted;
            if (basis(finger - wrist, palmNow, now) &&
                basis(Vector3::TransformNormal(aim->finger, toModel), Vector3::TransformNormal(aim->palm, toModel), wanted))
            {
                turn = Quaternion::CreateFromRotationMatrix(now.Transpose() * wanted);
                turned = true;
            }
        }
        else if (elbowDirection != nullptr)
        {
            Vector3 from = finger - wrist;
            Vector3 to = goal - shoulder;
            Vector3 axis = from.Cross(to);
            if (from.Length() > 0.0001f && to.Length() > 0.0001f && axis.Length() > 0.0001f)
            {
                from.Normalize();
                to.Normalize();
                axis.Normalize();
                const float angle = std::acos(std::clamp(from.Dot(to), -1.0f, 1.0f));
                // 回す向きは、回した後の手の向きが目標の向きにより近くなる方を選ぶ
                const Quaternion plus = Quaternion::CreateFromAxisAngle(axis, angle);
                const Quaternion minus = Quaternion::CreateFromAxisAngle(axis, -angle);
                turn = Vector3::Transform(from, plus).Dot(to) >= Vector3::Transform(from, minus).Dot(to) ? plus : minus;
                turned = true;
            }
        }
        if (turned)
        {
            handOrientation = handIt->second * Matrix4x4::CreateFromQuaternion(Quaternion::Slerp(Quaternion::Identity, turn, amount));
            orientation = &handOrientation;
        }
    }
    if (m_mesh->SolveLegIK(arm, blended, 0.995f, 0.5f, orientation, elbowDirection))
        m_mesh->RefreshBoneMatrices(m_boneComb);
}

//----------------------------------------------------------------------------
//! 左手の指を曲げて握らせる
//----------------------------------------------------------------------------
void GuildKnight::GripLeftHand(float amount, float thumbWrap)
{
    amount = std::clamp(amount, 0.0f, 1.0f);
    thumbWrap = std::clamp(thumbWrap, 0.0f, 1.0f);
    if (!m_ready || amount <= 0.0f)
        return;
    std::unordered_map<std::string, float> radians;
    for (const FingerCurl& finger : LEFT_FINGER_CURLS)
        radians[finger.bone] += finger.radians * amount;
    for (const FingerCurl& finger : LEFT_THUMB_WRAP)
        radians[finger.bone] += finger.radians * amount * thumbWrap;
    std::unordered_map<std::string, Matrix4x4> curls;
    for (const auto& [bone, angle] : radians)
        curls.emplace(bone, Matrix4x4::CreateFromAxisAngle(FINGER_CURL_AXIS, angle));
    if (m_mesh->AddBoneLocalRotations(curls))
        m_mesh->RefreshBoneMatrices(m_boneComb);
}

//----------------------------------------------------------------------------
//! 騎士を描く
//----------------------------------------------------------------------------
void GuildKnight::Draw(const Color& light)
{
    if (!m_ready)
        return;
    // 部屋の照明は壁を照らす弱い光のため、騎士を描く間だけ周りの明るさに合わせた光へ替える
    // 光は騎士の後ろの上から当て、後ろから追うカメラに写る背中と、目の前に出した手を照らす
    const LIGHT savedLight = Renderer::GetLight();
    LIGHT knightLight = savedLight;
    knightLight.Enable = TRUE;
    const Vector3 forward = GetForward();
    Vector3 direction = forward * 0.6f + Vector3(0.0f, -0.8f, 0.0f);
    direction.Normalize();
    knightLight.Direction = Vector4(direction.x, direction.y, direction.z, 0.0f);
    knightLight.Diffuse = Color(light.x * 0.75f, light.y * 0.75f, light.z * 0.75f, 1.0f);
    knightLight.Ambient = Color(light.x * 0.55f, light.y * 0.55f, light.z * 0.55f, 1.0f);
    Renderer::SetLight(knightLight);

    Matrix4x4 world = WorldMatrix();
    Renderer::SetWorldMatrix(&world);
    if (auto* shader = ShaderManager::Get<CShader>("Shader3DSkin"))
        shader->SetGPU();
    m_boneComb.Update();
    m_boneComb.SetGPU();
    m_mesh->Draw();
    Renderer::SetLight(savedLight);
}

//----------------------------------------------------------------------------
//! 足元の位置と向きからワールド行列を作る
//----------------------------------------------------------------------------
Matrix4x4 GuildKnight::WorldMatrix() const
{
    // モデルは -Z を向いて作られているため、半周回してから向きを足す
    return Matrix4x4::CreateScale(m_modelScale) *
        Matrix4x4::CreateRotationY(m_yaw + PI) * Matrix4x4::CreateTranslation(m_feet);
}

//----------------------------------------------------------------------------
//! 骨の位置をモデル空間からワールド座標へ変換する
//----------------------------------------------------------------------------
Vector3 GuildKnight::BoneWorldPosition(const char* boneName) const
{
    Vector3 position;
    if (!m_ready || !m_mesh->GetBoneModelPosition(boneName, position))
        return m_feet;
    return Vector3::Transform(position, WorldMatrix());
}

//----------------------------------------------------------------------------
//! 左手の指の付け根の位置を返す
//----------------------------------------------------------------------------
Vector3 GuildKnight::GetLeftHandPosition() const
{
    return BoneWorldPosition(LEFT_ARM.toe.c_str());
}

//----------------------------------------------------------------------------
//! 握った左手の、指で囲んだ穴の中心と、穴の通る向きを返す
//----------------------------------------------------------------------------
void GuildKnight::GetLeftGrip(Vector3& center, Vector3& axis) const
{
    std::array<Vector3, 4> fingers{};
    Vector3 knuckles(0.0f, 0.0f, 0.0f);
    Vector3 tips(0.0f, 0.0f, 0.0f);
    center = Vector3(0.0f, 0.0f, 0.0f);
    for (size_t i = 0; i < fingers.size(); ++i)
    {
        for (const char* bone : LEFT_GRIP_BONES[i])
            fingers[i] += BoneWorldPosition(bone) / 3.0f;
        center += fingers[i] / static_cast<float>(fingers.size());
        knuckles += BoneWorldPosition(LEFT_GRIP_BONES[i][0]) / static_cast<float>(fingers.size());
        tips += BoneWorldPosition(LEFT_GRIP_BONES[i][2]) / static_cast<float>(fingers.size());
    }
    axis = fingers.front() - fingers.back();
    if (axis.LengthSquared() < 0.000001f)
        axis = GetForward();
    axis.Normalize();

    // 関節の骨は指の太さの中心を通るため、関節の平均から手のひらの側へ寄せた所を穴の中心とする
    // 手のひらの側は、付け根の関節から曲げた指先の関節へ向かう向きから、指の並ぶ向きと手首から指へ向かう向きを除いた向き
    Vector3 along = knuckles - BoneWorldPosition(LEFT_ARM.foot.c_str());
    along -= axis * along.Dot(axis);
    if (along.LengthSquared() > 0.000001f)
        along.Normalize();
    Vector3 palm = tips - knuckles;
    palm -= axis * palm.Dot(axis);
    palm -= along * palm.Dot(along);
    if (palm.LengthSquared() > 0.000001f)
    {
        palm.Normalize();
        center += palm * GRIP_TOWARD_PALM;
    }
}

//----------------------------------------------------------------------------
//! 両目の間の位置を返す
//----------------------------------------------------------------------------
Vector3 GuildKnight::GetEyePosition() const
{
    // 読み込みが終わる前は、身長から決めた目の高さを返す
    if (!m_ready)
        return m_feet + Vector3(0.0f, 16.4f, 0.0f) + GetForward() * 0.9f;
    // 頭の骨は首の付け根寄りにあるため、目の高さと顔の前まで動かす
    return BoneWorldPosition(HEAD_BONE) + Vector3(0.0f, 1.1f, 0.0f) + GetForward() * 0.9f;
}

//----------------------------------------------------------------------------
//! 向いている向きの単位ベクトルを返す
//----------------------------------------------------------------------------
Vector3 GuildKnight::GetForward() const
{
    return Vector3(std::sin(m_yaw), 0.0f, std::cos(m_yaw));
}
