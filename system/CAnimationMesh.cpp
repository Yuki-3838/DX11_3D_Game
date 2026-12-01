//----------------------------------------------------------------------------
//! @file  CAnimationMesh.cpp
//! @brief スキンメッシュの読み込み、クリップの再生と合成、脚の IK、手に持つ剣の配置と描画、スキニング後の頂点による接地の計算
//! @detail ボーンの行列は行ベクトルの規約で、子のローカル行列 × 親のモデル空間の行列の順に掛けてモデル空間の行列を求めます。
//----------------------------------------------------------------------------
#include    <iostream>
#include <filesystem>
#include <fstream>
#include <algorithm>
#include <cctype>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <optional>
#include    "CAnimationMesh.h"
#include    "utility.h"
#include    "meshmanager.h"
#include    "DebugUI.h"
#include    "imgui/imgui.h"

namespace
{
    //============================================================================
    //! 剣のモデルを読み込めない場合にも必ず表示できる、直方体3つで組んだ簡易の剣のメッシュ
    //============================================================================
    class CGuaranteedSwordMesh final : public CMesh
    {
        //  4頂点の四角形の面を、a・b・c と a・c・d の三角形2つとして追加する
        //! @param [in] a      面の頂点。a・b・c・d の順に面の外周を回る
        //! @param [in] b      面の頂点
        //! @param [in] c      面の頂点
        //! @param [in] d      面の頂点
        //! @param [in] normal 面の4頂点に共通の法線
        //! @param [in] color  面の4頂点に共通の色
        void AddFace(
            const Vector3& a, const Vector3& b, const Vector3& c, const Vector3& d,
            const Vector3& normal, const Color& color)
        {
            const unsigned int base = static_cast<unsigned int>(m_vertices.size());
            const Vector3 positions[4] = { a, b, c, d };
            const Vector2 texcoords[4] = {
                Vector2(0.0f, 1.0f), Vector2(0.0f, 0.0f),
                Vector2(1.0f, 0.0f), Vector2(1.0f, 1.0f)
            };
            for (int i = 0; i < 4; ++i)
            {
                VERTEX_3D vertex{};
                vertex.Position = positions[i];
                vertex.Normal = normal;
                vertex.Diffuse = color;
                vertex.TexCoord = texcoords[i];
                m_vertices.push_back(vertex);
            }
            m_indices.insert(m_indices.end(), {
                base + 0, base + 1, base + 2,
                base + 0, base + 2, base + 3
            });
        }

        //  軸に平行な直方体の6面を追加する
        //! @param [in] center 直方体の中心
        //! @param [in] size   X・Y・Z 方向の辺の長さ
        //! @param [in] color  6面に共通の色
        void AddBox(const Vector3& center, const Vector3& size, const Color& color)
        {
            const Vector3 h = size * 0.5f;
            const float l = center.x - h.x;
            const float r = center.x + h.x;
            const float b = center.y - h.y;
            const float t = center.y + h.y;
            const float n = center.z - h.z;
            const float f = center.z + h.z;

            AddFace(Vector3(l,b,f), Vector3(l,t,f), Vector3(r,t,f), Vector3(r,b,f), Vector3(0,0,1), color);
            AddFace(Vector3(r,b,n), Vector3(r,t,n), Vector3(l,t,n), Vector3(l,b,n), Vector3(0,0,-1), color);
            AddFace(Vector3(l,b,n), Vector3(l,t,n), Vector3(l,t,f), Vector3(l,b,f), Vector3(-1,0,0), color);
            AddFace(Vector3(r,b,f), Vector3(r,t,f), Vector3(r,t,n), Vector3(r,b,n), Vector3(1,0,0), color);
            AddFace(Vector3(l,t,f), Vector3(l,t,n), Vector3(r,t,n), Vector3(r,t,f), Vector3(0,1,0), color);
            AddFace(Vector3(l,b,n), Vector3(l,b,f), Vector3(r,b,f), Vector3(r,b,n), Vector3(0,-1,0), color);
        }

    public:
        CGuaranteedSwordMesh()
        {
            // 柄の底を原点として +Y 方向へ伸ばす。柄・鍔・刃の順に並べ、刃の先端は Y = 0.99。FBX とテクスチャに依存しない
            AddBox(Vector3(0.0f, 0.09f, 0.0f), Vector3(0.055f, 0.18f, 0.045f), Color(0.22f, 0.10f, 0.04f, 1.0f));
            AddBox(Vector3(0.0f, 0.195f, 0.0f), Vector3(0.25f, 0.035f, 0.055f), Color(0.95f, 0.68f, 0.12f, 1.0f));
            AddBox(Vector3(0.0f, 0.60f, 0.0f), Vector3(0.075f, 0.78f, 0.025f), Color(0.88f, 0.94f, 1.0f, 1.0f));
        }
    };

    std::string NormalizeBoneName(std::string value)
    {
        value.erase(std::remove_if(value.begin(), value.end(), [](char c) {
            return c == '_' || c == '-' || c == ' ';
        }), value.end());
        for (char& c : value)
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        return value;
    }

    // ローカルボーン行列をSRTとして補間する。行ベクトル規約では
    // 回転行列の各行の長さが各軸のスケールになる。
    // 回転だけを取り出して再構成すると、バインド姿勢に含まれる
    // ボーン固有スケールが消え、攻撃開始時にモデルの一部が拡大・縮小する。
    Matrix4x4 BlendLocalSrt(
        const Matrix4x4& from,
        const Matrix4x4& to,
        float amount)
    {
        const float rate = std::clamp(amount, 0.0f, 1.0f);
        if (rate <= 0.0f)
            return from;
        if (rate >= 1.0f)
            return to;

        const auto extractScale = [](const Matrix4x4& matrix)
        {
            return Vector3(
                Vector3(matrix._11, matrix._12, matrix._13).Length(),
                Vector3(matrix._21, matrix._22, matrix._23).Length(),
                Vector3(matrix._31, matrix._32, matrix._33).Length());
        };
        const auto removeScale = [&extractScale](const Matrix4x4& matrix)
        {
            Matrix4x4 rotation = matrix;
            const Vector3 scale = extractScale(matrix);
            const float sx = std::max(scale.x, 0.0001f);
            const float sy = std::max(scale.y, 0.0001f);
            const float sz = std::max(scale.z, 0.0001f);
            rotation._11 /= sx; rotation._12 /= sx; rotation._13 /= sx;
            rotation._21 /= sy; rotation._22 /= sy; rotation._23 /= sy;
            rotation._31 /= sz; rotation._32 /= sz; rotation._33 /= sz;
            rotation._41 = 0.0f;
            rotation._42 = 0.0f;
            rotation._43 = 0.0f;
            rotation._44 = 1.0f;
            return rotation;
        };

        const Vector3 fromScale = extractScale(from);
        const Vector3 toScale = extractScale(to);
        const Quaternion fromRotation =
            Quaternion::CreateFromRotationMatrix(removeScale(from));
        const Quaternion toRotation =
            Quaternion::CreateFromRotationMatrix(removeScale(to));
        const Quaternion rotation = Quaternion::Slerp(fromRotation, toRotation, rate);
        const Vector3 scale = Vector3::Lerp(fromScale, toScale, rate);
        const Vector3 position = Vector3::Lerp(
            Vector3(from._41, from._42, from._43),
            Vector3(to._41, to._42, to._43),
            rate);
        return Matrix4x4::CreateScale(scale) *
            Matrix4x4::CreateFromQuaternion(rotation) *
            Matrix4x4::CreateTranslation(position);
    }

    int SwordBonePriority(const std::string& name)
    {
        const std::string normalized = NormalizeBoneName(name);
        int score = 0;

        // このキャラクターでは実際に変形へ使われる右手首ボーンが
        // 「右手首D」。腕・腕捩より必ずこちらを優先する。
        if (name == "右手首D") score = 10000;
        else if (name.find("右手首") != std::string::npos) score = 9500;
        else if (normalized == "rightwrist" || normalized == "righthand") score = 9000;
        else if (normalized.find("rightwrist") != std::string::npos) score = 8500;
        else if (normalized.find("righthand") != std::string::npos) score = 8000;
        else if (name.find("右手") != std::string::npos) score = 7500;
        else if (normalized.find("hand") != std::string::npos) score = 6000;
        else if (name == "右腕D") score = 2500;
        else if (name.find("右腕") != std::string::npos) score = 1500;
        else if (normalized.find("rightarm") != std::string::npos) score = 1000;

        if (name.find("捩") != std::string::npos ||
            normalized.find("twist") != std::string::npos)
            score -= 5000;
        return score;
    }
}

void CAnimationMesh::SetCurentAnimation(aiAnimation * currentanimation) {
    m_CurrentAnimation = currentanimation;
}

// ノードツリー表示(debug用)
static void DispNodeTree(CTreeNode<std::string>* ptree) 
{
    std::cout << ptree->m_nodedata << std::endl;

    for (unsigned int n = 0; n < ptree->m_children.size(); n++)
    {
        DispNodeTree(ptree->m_children[n].get());
    }
}

void CAnimationMesh::LoadSwordAttachmentPreset()
{
    if (m_swordPresetPath.empty())
        return;

    std::ifstream input(m_swordPresetPath);
    if (!input)
    {
        return;
    }

    std::string key;
    float value = 0.0f;
    while (input >> key >> value)
    {
        if (key == "offset_x") m_swordHandOffset.x = value;
        else if (key == "offset_y") m_swordHandOffset.y = value;
        else if (key == "offset_z") m_swordHandOffset.z = value;
        else if (key == "rotation_x") m_swordRotationDegrees.x = value;
        else if (key == "rotation_y") m_swordRotationDegrees.y = value;
        else if (key == "rotation_z") m_swordRotationDegrees.z = value;
        else if (key == "scale") m_swordScale = value;
    }
}

bool CAnimationMesh::BuildEmbeddedSwordWorldSegment(
    const Matrix4x4& parentWorld,
    Vector3& base,
    Vector3& tip) const
{
    if (m_embeddedSwordVertexIndices.size() < 2)
        return false;
    const auto swordBoneIt = m_BoneDictionary.find(m_swordBoneName);

    // 内蔵メッシュの一部はウェイトが混在・不正なため、CPU変形後の頂点を
    // 攻撃判定の端点に使うと表示とずれる。見た目で武器を持つ右手ボーンと、
    // 調整済みの手元ローカル方向から端点を求める。
    // (Sword and Shield Pack 専用。手の骨の軸に合わせた値なので、ほかのモデルでは下のスキンからの求め方を使う)
    const auto rightHandIt = m_embeddedSwordFromSkin
        ? m_DebugBoneMatrices.end()
        : m_DebugBoneMatrices.find(m_swordHandBoneName);
    if (rightHandIt != m_DebugBoneMatrices.end())
    {
        Vector3 localMin = m_vertices[m_embeddedSwordVertexIndices.front()].Position;
        Vector3 localMax = localMin;
        for (const uint32_t vertexIndex : m_embeddedSwordVertexIndices)
        {
            if (vertexIndex >= m_vertices.size())
                continue;
            localMin = Vector3::Min(localMin, m_vertices[vertexIndex].Position);
            localMax = Vector3::Max(localMax, m_vertices[vertexIndex].Position);
        }
        const Vector3 localExtent = localMax - localMin;
        const float localLength = std::max({ localExtent.x, localExtent.y, localExtent.z, 0.001f });
        const Matrix4x4 handWorld = rightHandIt->second * parentWorld;
        base = Vector3::Transform(Vector3(0.0f, 0.0f, 0.0f), handWorld);
        float worldLength = localLength * Vector3::TransformNormal(
            Vector3(0.0f, 0.0f, 1.0f), handWorld).Length();
        if (swordBoneIt != m_BoneDictionary.end())
        {
            Vector3 localAxis(0.0f, 0.0f, 0.0f);
            if (localExtent.x >= localExtent.y && localExtent.x >= localExtent.z)
                localAxis.x = localLength;
            else if (localExtent.y >= localExtent.z)
                localAxis.y = localLength;
            else
                localAxis.z = localLength;
            worldLength = Vector3::TransformNormal(
                localAxis, swordBoneIt->second.Matrix * parentWorld).Length();
        }
        // 基準姿勢では見た目の剣が手から横向きに伸びている。
        // ワールド下方向の補正ではデバッグOBBが縦になったため、手のローカル横軸を使い、
        // キャラクターと一緒に回転するようにする。
        // 見た目の剣先方向へ軸を反転し、自然な斜め姿勢のため少しだけローカル下方向を加える。
        Vector3 bladeDirection = Vector3::TransformNormal(
            Vector3(1.0f, 0.18f, 0.0f), handWorld);
        if (bladeDirection.LengthSquared() <= 0.0001f)
            bladeDirection = Vector3(1.0f, 0.0f, 0.0f);
        else
            bladeDirection.Normalize();
        // 読み込み境界には鍔や柄尻が含まれ、手から見える刃の範囲より長い。
        // 以前の28%では剣先まで届かなかったため45%まで伸ばし、
        // 右手の握りを線分の始点として実際の剣先へ届かせる。
        worldLength *= 0.45f;
        base = Vector3::Transform(Vector3(0.0f, 0.0f, 0.0f), handWorld);
        tip = base + bladeDirection * worldLength;
        // このモデルでは手の関節が鍔より少し上にある。
        // OBBの中心が見た目の刃の中心に来るよう両端を同じ量だけ移動する。
        // これは長さではなく中心位置の補正である。
        const Vector3 centerOffset =
            -bladeDirection * (worldLength * 0.08f) +
            Vector3(0.0f, -worldLength * 0.12f, 0.0f);
        base += centerOffset;
        tip += centerOffset;
        return true;
    }

    if (swordBoneIt == m_BoneDictionary.end())
        return false;

    // スキニングシェーダーの変形をCPUで再現するが、柄と剣先は剣の
    // 「元メッシュの長手方向」から選ぶ。剣メッシュにはキャラクター側の余計な
    // ボーンウェイトがあるため、変形後の頂点群へPCAを行うと胴体の外れ値を
    // 剣先と誤認する可能性がある。ローカルメッシュの端部帯から選ぶことで、
    // シェーダーが描画する頂点と同じ部分に攻撃線分を置く。
    std::array<const BONE*, MAX_BONE> bonesByIndex{};
    for (const auto& [name, bone] : m_BoneDictionary)
    {
        if (bone.idx >= 0 && bone.idx < MAX_BONE)
            bonesByIndex[bone.idx] = &bone;
    }
    Vector3 localMin{};
    Vector3 localMax{};
    bool hasVertex = false;
    for (const uint32_t vertexIndex : m_embeddedSwordVertexIndices)
    {
        if (vertexIndex >= m_vertices.size())
            continue;
        const Vector3 point = m_vertices[vertexIndex].Position;
        if (!hasVertex)
        {
            localMin = point;
            localMax = point;
            hasVertex = true;
        }
        else
        {
            localMin = Vector3::Min(localMin, point);
            localMax = Vector3::Max(localMax, point);
        }
    }
    if (!hasVertex)
        return false;
    const Vector3 localExtent = localMax - localMin;
    int axisIndex = 0;
    if (localExtent.y > localExtent.x && localExtent.y >= localExtent.z)
        axisIndex = 1;
    else if (localExtent.z > localExtent.x && localExtent.z > localExtent.y)
        axisIndex = 2;
    const float axisMin = axisIndex == 0 ? localMin.x : axisIndex == 1 ? localMin.y : localMin.z;
    const float axisMax = axisIndex == 0 ? localMax.x : axisIndex == 1 ? localMax.y : localMax.z;
    const float endpointBand = std::max((axisMax - axisMin) * 0.08f, 0.001f);

    const auto skinToWorld = [&](const VERTEX_3D& vertex)
    {
        Vector3 skinned{};
        float weightSum = 0.0f;
        for (int slot = 0; slot < 4; ++slot)
        {
            const int boneIndex = vertex.BoneIndex[slot];
            const float weight = vertex.BoneWeight[slot];
            if (boneIndex < 0 || boneIndex >= MAX_BONE || weight <= 0.0f)
                continue;
            const BONE* bone = bonesByIndex[boneIndex];
            if (!bone)
                continue;
            skinned += Vector3::Transform(vertex.Position, bone->Matrix) * weight;
            weightSum += weight;
        }
        if (weightSum > 0.0001f)
            skinned += vertex.Position * std::max(0.0f, 1.0f - weightSum);
        else
            skinned = vertex.Position;
        return Vector3::Transform(skinned, parentWorld);
    };
    Vector3 endpointMin{};
    Vector3 endpointMax{};
    int endpointMinCount = 0;
    int endpointMaxCount = 0;
    for (const uint32_t vertexIndex : m_embeddedSwordVertexIndices)
    {
        if (vertexIndex >= m_vertices.size())
            continue;
        const VERTEX_3D& vertex = m_vertices[vertexIndex];
        const float value = axisIndex == 0 ? vertex.Position.x : axisIndex == 1 ? vertex.Position.y : vertex.Position.z;
        const Vector3 worldPoint = skinToWorld(vertex);
        if (value <= axisMin + endpointBand)
        {
            endpointMin += worldPoint;
            ++endpointMinCount;
        }
        if (value >= axisMax - endpointBand)
        {
            endpointMax += worldPoint;
            ++endpointMaxCount;
        }
    }
    if (endpointMinCount == 0 || endpointMaxCount == 0)
        return false;
    endpointMin /= static_cast<float>(endpointMinCount);
    endpointMax /= static_cast<float>(endpointMaxCount);

    const auto handIt = m_DebugBoneMatrices.find(m_swordHandBoneName);
    const Vector3 hand = handIt != m_DebugBoneMatrices.end()
        ? Vector3::Transform(Vector3(0.0f, 0.0f, 0.0f), handIt->second * parentWorld)
        : endpointMin;
    base = (endpointMin - hand).LengthSquared() <= (endpointMax - hand).LengthSquared()
        ? endpointMin
        : endpointMax;
    tip = (endpointMin - hand).LengthSquared() > (endpointMax - hand).LengthSquared()
        ? endpointMin
        : endpointMax;
    return true;
}

void CAnimationMesh::UpdateSwordWorldTransform(const Matrix4x4& parentWorld)
{
    const bool drawProxy = m_swordUseGuaranteedProxy && m_swordProxyMesh;
    const bool drawFbx = !m_swordUseGuaranteedProxy && m_swordMesh;
    const bool collisionOnlyEmbeddedSword = m_swordEmbeddedInPlayerAsset;
    if ((!m_swordEnabled && !collisionOnlyEmbeddedSword) ||
        (!drawProxy && !drawFbx && !collisionOnlyEmbeddedSword))
    {
        m_swordWorldSegmentValid = false;
        return;
    }
    if (m_swordEmbeddedInPlayerAsset)
    {
        Vector3 nextBase{};
        Vector3 nextTip{};
        if (!BuildEmbeddedSwordWorldSegment(parentWorld, nextBase, nextTip))
        {
            m_swordWorldSegmentValid = false;
            return;
        }
        m_swordPreviousWorldTip = m_swordWorldSegmentValid ? m_swordWorldTip : nextTip;
        m_swordWorldBase = nextBase;
        m_swordWorldTip = nextTip;
        m_swordWorldSegmentValid = true;
        if (!m_swordTransformLogged)
        {
            const auto handIt = m_DebugBoneMatrices.find(m_swordHandBoneName);
            const Vector3 rightHand = handIt != m_DebugBoneMatrices.end()
                ? Vector3::Transform(Vector3(0.0f, 0.0f, 0.0f), handIt->second * parentWorld)
                : Vector3(0.0f, 0.0f, 0.0f);
            std::cout << "[Sword] embedded CPU segment base="
                << nextBase.x << "," << nextBase.y << "," << nextBase.z
                << " tip=" << nextTip.x << "," << nextTip.y << "," << nextTip.z
                << " rightHand=" << rightHand.x << "," << rightHand.y << "," << rightHand.z
                << std::endl;
            m_swordTransformLogged = true;
        }
        return;
    }

    const auto boneIt = m_DebugBoneMatrices.find(m_swordBoneName);
    const bool useBoneAttachment = boneIt != m_DebugBoneMatrices.end();
    const Matrix4x4 boneMatrix = useBoneAttachment
        ? boneIt->second
        : Matrix4x4::Identity;
    const Vector3 rotationRadians(
        m_swordRotationDegrees.x * PI / 180.0f,
        m_swordRotationDegrees.y * PI / 180.0f,
        m_swordRotationDegrees.z * PI / 180.0f);
    const Matrix4x4 centerCorrection = drawProxy
        ? Matrix4x4::Identity
        : Matrix4x4::CreateTranslation(-m_swordModelCenter);
    const Matrix4x4 sizeMatrix = drawProxy
        ? Matrix4x4::CreateScale(m_swordProxyLength)
        : Matrix4x4::CreateScale(m_swordScale);
    // 手の骨が見つからなかったときは原点へ置く(剣が行方不明にならないようにするため)。
    const Vector3 placement = useBoneAttachment ? m_swordHandOffset : Vector3();
    const Matrix4x4 swordLocal = centerCorrection * sizeMatrix *
        Matrix4x4::CreateFromYawPitchRoll(
            rotationRadians.y, rotationRadians.x, rotationRadians.z) *
        Matrix4x4::CreateTranslation(
            placement.x, placement.y, placement.z);

    m_swordWorldMatrix = swordLocal * boneMatrix * parentWorld;
    const float halfLength = std::max(m_swordLocalHalfLength, 0.001f);
    const Vector3 localBase = m_swordUsesPlayerAsset
        // swordLocalでは各頂点からm_swordModelCenterを先に引いているため、
        // 見た目の剣メッシュと同じ中心座標系になるよう、ここで中心を戻す。
        ? m_swordModelCenter + m_swordCollisionLocalAxis * halfLength
        : Vector3(0.0f, 0.0f, 0.0f);
    const Vector3 localTip = m_swordUsesPlayerAsset
        ? m_swordModelCenter - m_swordCollisionLocalAxis * halfLength
        : (drawProxy ? Vector3(0.0f, 1.0f, 0.0f) : Vector3(0.0f, 0.5f, 0.0f));
    const Vector3 nextBase = Vector3::Transform(
        localBase, m_swordWorldMatrix);
    const Vector3 nextTip = Vector3::Transform(
        localTip,
        m_swordWorldMatrix);
    if (!m_swordTransformLogged)
    {
        const Matrix4x4 handWorld = boneMatrix * parentWorld;
        const Vector3 handOrigin = Vector3::Transform(Vector3(0.0f, 0.0f, 0.0f), handWorld);
        const Vector3 handAxisX = Vector3::TransformNormal(Vector3(1.0f, 0.0f, 0.0f), handWorld);
        const Vector3 handAxisY = Vector3::TransformNormal(Vector3(0.0f, 1.0f, 0.0f), handWorld);
        const Vector3 handAxisZ = Vector3::TransformNormal(Vector3(0.0f, 0.0f, 1.0f), handWorld);
        std::cout << "[Sword] handOrigin=" << handOrigin.x << "," << handOrigin.y << "," << handOrigin.z
            << " axesX=" << handAxisX.x << "," << handAxisX.y << "," << handAxisX.z
            << " axesY=" << handAxisY.x << "," << handAxisY.y << "," << handAxisY.z
            << " axesZ=" << handAxisZ.x << "," << handAxisZ.y << "," << handAxisZ.z
            << " base=" << nextBase.x << "," << nextBase.y << "," << nextBase.z
            << " tip=" << nextTip.x << "," << nextTip.y << "," << nextTip.z
            << " offset=" << m_swordHandOffset.x << "," << m_swordHandOffset.y << "," << m_swordHandOffset.z
            << std::endl;
        m_swordTransformLogged = true;
    }
    m_swordPreviousWorldTip = m_swordWorldSegmentValid ? m_swordWorldTip : nextTip;
    m_swordWorldBase = nextBase;
    m_swordWorldTip = nextTip;
    m_swordWorldSegmentValid = true;
}

void CAnimationMesh::Draw()
{
    // メッシュ描画
    m_StaticMeshRenderer.Draw();
    Matrix4x4 swordWorld{};
    if (GetAttachedSwordWorldMatrix(swordWorld))
    {
        Matrix4x4 parentWorld = Renderer::GetWorldMatrix();
        Renderer::SetWorldMatrix(&swordWorld);
        if (auto* swordShader = ShaderManager::Get<CShader>("Shader3D"))
        {
            swordShader->SetGPU();
            DrawAttachedSwordGeometry();
        }
        Renderer::SetWorldMatrix(&parentWorld);
    }
}

bool CAnimationMesh::GetAttachedSwordWorldMatrix(Matrix4x4& outWorld) const
{
    const bool drawProxy = m_swordUseGuaranteedProxy && m_swordProxyMesh;
    const bool drawFbx = !m_swordUseGuaranteedProxy && m_swordMesh;
    if (!m_swordEnabled || !m_swordWorldSegmentValid || (!drawProxy && !drawFbx))
        return false;
    outWorld = m_swordWorldMatrix;
    return true;
}

void CAnimationMesh::DrawAttachedSwordGeometry()
{
    if (m_swordUseGuaranteedProxy && m_swordProxyMesh)
    {
        m_swordProxyMaterial.SetGPU();
        m_swordProxyRenderer.Draw();
    }
    else if (m_swordMesh)
    {
        m_swordRenderer.Draw();
    }
}


void CAnimationMesh::Load(std::string filename, std::string texturedirectory) 
{
    LoadWithoutRenderResources(std::move(filename), std::move(texturedirectory));
    InitRenderResources();
}

void CAnimationMesh::InitRenderResources()
{
    m_StaticMeshRenderer.Init(*this);
    if (m_hideEmbeddedShieldSubset)
    {
        // 出力された装備名が入れ替わっており、Helmetというサブセットが大きな盾形、
        // Shieldが兜の外殻になっている。兜用関節のスケールを0にせず、
        // 描画時に盾サブセットだけを隠して攻撃中に復活しないようにする。
        if (!m_StaticMeshRenderer.SetSubsetVisibleByKeyword(
            "Paladin_J_Nordstrom_Helmet", false))
            std::cout << "[Player] shield subset not found" << std::endl;
    }

    m_swordProxyRenderer.Init(*m_swordProxyMesh);
    MATERIAL proxyMaterial{};
    proxyMaterial.Ambient = Color(0.55f, 0.55f, 0.60f, 1.0f);
    proxyMaterial.Diffuse = Color(1.0f, 1.0f, 1.0f, 1.0f);
    proxyMaterial.Specular = Color(0.8f, 0.8f, 0.9f, 1.0f);
    proxyMaterial.Emission = Color(0.12f, 0.12f, 0.16f, 1.0f);
    proxyMaterial.Shiness = 32.0f;
    proxyMaterial.TextureEnable = FALSE;
    m_swordProxyMaterial.Create(proxyMaterial);

    if (m_swordMesh)
        m_swordRenderer.Init(*m_swordMesh);
}

/**
 * @brief Assimp の作業領域(AssimpPerse)から、ボーン辞書・ボーン名ツリー・休止姿勢を受け取る。
 * CStaticMesh::LoadWithAssimp の直後に呼ぶ(作業領域は次の読み込みで上書きされる)。
 */
void CAnimationMesh::TakeSkeletonFromAssimp()
{
    // アニメーションデータ(ASSIMP用）
    std::unordered_map<std::string, GM31::GE::myAssimp::BONE> assimp_BoneDictionary{};  // 20240714 DX化

    // ボーン辞書取得（ボーン名をキーにしてボーン情報が取れる）
    assimp_BoneDictionary = GM31::GE::myAssimp::GetBoneDictionary();                    // 20240714 DX化

    for (auto& asimpbone : assimp_BoneDictionary) {                                     // 20240714 DX化
        BONE dxbone;                                                                    // 20240714 DX化   

        dxbone.meshname = asimpbone.second.meshname;                                    // 20240714 DX化
        dxbone.armaturename = asimpbone.second.armaturename;                            // 20240714 DX化
        dxbone.bonename = asimpbone.second.bonename;                                    // 20240714 DX化
        dxbone.idx = asimpbone.second.idx;                                              // 20240714 DX化

        dxbone.OffsetMatrix = utility::aiMtxToDxMtx(asimpbone.second.OffsetMatrix);
        dxbone.AnimationMatrix = Matrix4x4::Identity;                                       // 20240714 DX化
        dxbone.Matrix = Matrix4x4::Identity;                                                // 20240714 DX化

        dxbone.weights.clear();                                                         // 20240714 DX化
        for (auto& asimpweight : asimpbone.second.weights)                              // 20240714 DX化   
        {
            WEIGHT dxweight;                                                            // 20240714 DX化           
            dxweight.bonename = asimpweight.bonename;                                   // 20240714 DX化
            dxweight.meshname = asimpweight.meshname;                                   // 20240714 DX化
            dxweight.vertexindex = asimpweight.vertexindex;                             // 20240714 DX化
            dxweight.weight = asimpweight.weight;                                       // 20240714 DX化
            dxbone.weights.push_back(dxweight);                                         // 20240714 DX化       
        }                                                                               // 20240714 DX化

        m_BoneDictionary[asimpbone.first] = dxbone;                                     // 20240714 DX化
    }                                                                   

    // ボーン名ツリー取得
    m_AssimpNodeNameTree = GM31::GE::myAssimp::GetBoneNameTree();
    for (const auto& [name, matrix] : GM31::GE::myAssimp::GetNodeLocalMatrices())
    {
        m_RestLocalMatrices[name] = utility::aiMtxToDxMtx(matrix);
    }
}

namespace
{
    // 保存ファイル(ModelCache.h)の構造体の大きさ。どれかが変わったら古い保存ファイルは使わない。
    std::vector<uint32_t> SkinnedMeshCacheLayout()
    {
        return {
            static_cast<uint32_t>(sizeof(VERTEX_3D)),
            static_cast<uint32_t>(sizeof(MATERIAL)),
            static_cast<uint32_t>(sizeof(Matrix4x4)) };
    }

    void WriteNameTree(ModelCache::Writer& writer, const CTreeNode<std::string>& node)
    {
        writer.String(node.m_nodedata);
        writer.U32(static_cast<uint32_t>(node.m_children.size()));
        for (const auto& child : node.m_children)
            WriteNameTree(writer, *child);
    }

    bool ReadNameTree(ModelCache::Reader& reader, CTreeNode<std::string>& node, int depth)
    {
        if (depth > 512)
            return false; // 壊れた保存ファイルで止まらないように
        node.m_nodedata = reader.String();
        node.m_children.clear();
        const uint32_t childCount = reader.U32();
        for (uint32_t i = 0; i < childCount && reader.Ok(); ++i)
        {
            auto child = std::make_unique<CTreeNode<std::string>>();
            child->m_parent = &node;
            if (!ReadNameTree(reader, *child, depth + 1))
                return false;
            node.Addchild(std::move(child));
        }
        return reader.Ok();
    }
}

/** 保存ファイルへ、ボーン辞書・ボーン名ツリー・休止姿勢を書く(頂点などの後ろへ続ける)。 */
void CAnimationMesh::WriteSkeletonCache(ModelCache::Writer& writer) const
{
    writer.U32(static_cast<uint32_t>(m_BoneDictionary.size()));
    for (const auto& [key, bone] : m_BoneDictionary)
    {
        writer.String(key);
        writer.String(bone.bonename);
        writer.String(bone.meshname);
        writer.String(bone.armaturename);
        writer.Pod(bone.Matrix);
        writer.Pod(bone.AnimationMatrix);
        writer.Pod(bone.OffsetMatrix);
        writer.Pod(static_cast<int32_t>(bone.idx));
        writer.U32(static_cast<uint32_t>(bone.weights.size()));
        for (const WEIGHT& weight : bone.weights)
        {
            writer.String(weight.bonename);
            writer.String(weight.meshname);
            writer.Pod(weight.weight);
            writer.Pod(static_cast<int32_t>(weight.vertexindex));
        }
    }
    WriteNameTree(writer, m_AssimpNodeNameTree);
    writer.U32(static_cast<uint32_t>(m_RestLocalMatrices.size()));
    for (const auto& [name, matrix] : m_RestLocalMatrices)
    {
        writer.String(name);
        writer.Pod(matrix);
    }
}

/** WriteSkeletonCache で書いたものを読む。 */
bool CAnimationMesh::ReadSkeletonCache(ModelCache::Reader& reader)
{
    m_BoneDictionary.clear();
    m_RestLocalMatrices.clear();
    const uint32_t boneCount = reader.U32();
    m_BoneDictionary.reserve(boneCount);
    for (uint32_t i = 0; i < boneCount && reader.Ok(); ++i)
    {
        const std::string key = reader.String();
        BONE bone;
        bone.bonename = reader.String();
        bone.meshname = reader.String();
        bone.armaturename = reader.String();
        bone.Matrix = reader.Pod<Matrix4x4>();
        bone.AnimationMatrix = reader.Pod<Matrix4x4>();
        bone.OffsetMatrix = reader.Pod<Matrix4x4>();
        bone.idx = reader.Pod<int32_t>();
        const uint32_t weightCount = reader.U32();
        for (uint32_t w = 0; w < weightCount && reader.Ok(); ++w)
        {
            WEIGHT weight;
            weight.bonename = reader.String();
            weight.meshname = reader.String();
            weight.weight = reader.Pod<float>();
            weight.vertexindex = reader.Pod<int32_t>();
            bone.weights.push_back(std::move(weight));
        }
        m_BoneDictionary[key] = std::move(bone);
    }
    m_AssimpNodeNameTree = CTreeNode<std::string>{};
    if (!reader.Ok() || !ReadNameTree(reader, m_AssimpNodeNameTree, 0))
        return false;
    const uint32_t matrixCount = reader.U32();
    m_RestLocalMatrices.reserve(matrixCount);
    for (uint32_t i = 0; i < matrixCount && reader.Ok(); ++i)
    {
        std::string name = reader.String();
        m_RestLocalMatrices[std::move(name)] = reader.Pod<Matrix4x4>();
    }
    return reader.Ok();
}

void CAnimationMesh::LoadWithoutRenderResources(std::string filename, std::string texturedirectory)
{
    // 読み込みの作業領域(AssimpPerse)は共有なので、取り出し終わるまで排他する(敵の先読みが裏のスレッドで読むため)。
    std::lock_guard<std::recursive_mutex> assimpLock(GM31::GE::myAssimp::LoadMutex());
    m_BoneDictionary.clear();
    m_RestLocalMatrices.clear();
    m_RestGlobalMatrices.clear();

    // 保存ファイル(ModelCache.h)が使えれば、頂点・テクスチャ・ボーン・休止姿勢をそこから読む(Assimp を通らない)。
    // 無い・古いときは Assimp で読み、次から使えるよう保存する。
    ModelCache::Header cacheHeader;
    const bool useCache = ModelCache::Enabled() &&
        ModelCache::MakeHeader("anim", filename, texturedirectory, SkinnedMeshCacheLayout(), cacheHeader);
    const std::filesystem::path cachePath = useCache
        ? ModelCache::PathFor(cacheHeader.kind, filename, texturedirectory)
        : std::filesystem::path();
    bool loadedFromCache = false;
    if (useCache)
    {
        ModelCache::Reader reader;
        loadedFromCache = reader.Open(cachePath) && ModelCache::ReadAndCheckHeader(reader, cacheHeader) &&
            ReadMeshCache(reader) && ReadSkeletonCache(reader) && reader.AtEnd();
        if (!loadedFromCache)
        {
            m_BoneDictionary.clear();
            m_RestLocalMatrices.clear();
        }
    }
    if (!loadedFromCache)
    {
        {
            std::optional<ModelCache::KeepPixelsScope> keepPixels;
            if (useCache)
                keepPixels.emplace();
            // メッシュ読み込み
            // アニメーション用メッシュはボーン変換を後段で適用するため、
            // Assimp の静的頂点変換は行わない。
            CStaticMesh::LoadWithAssimp(filename, texturedirectory, false);
        }
        TakeSkeletonFromAssimp();
        if (useCache)
        {
            cacheHeader.dependencies = TextureDependencies();
            ModelCache::Writer writer;
            ModelCache::WriteHeader(writer, cacheHeader);
            const bool written = WriteMeshCache(writer);
            ReleaseTexturePixels();
            if (written)
            {
                WriteSkeletonCache(writer);
                if (writer.SaveTo(cachePath))
                    std::cout << "[ModelCache] saved " << cachePath.string() << std::endl;
            }
        }
    }


    // glTFの逆バインド行列は従来のPMX/FBX経路と読み込み規約が異なる。
    // バインド姿勢を安定させるため休止階層から再構築する。
    // 計算式はfinalBone = inverse(restGlobal) * currentGlobalである。
    const std::string extension = std::filesystem::path(filename).extension().string();
    // 休止姿勢のモデル空間の行列は、どの形式でも作る(GetRestBoneModelHeight が使う)。
    // 以前は glTF のときしか作っておらず、FBX のプレイヤー(騎士)では腰の高さが0になって
    // クリップの単位→ゲームの単位の換算(CCharacterAnimator の m_clipToWorld)が0になり、
    // 攻撃で腰・脚をクリップから取る経路を通らなかった(脚が休止姿勢のまま棒立ちで振っていた)。
    {
        const auto buildRestGlobals = [&](auto&& self,
            CTreeNode<std::string>* node,
            const Matrix4x4& parent) -> void
        {
            const auto local = m_RestLocalMatrices.find(node->m_nodedata);
            const Matrix4x4 localMatrix = local != m_RestLocalMatrices.end()
                ? local->second
                : Matrix4x4::Identity;
            const Matrix4x4 global = localMatrix * parent;
            m_RestGlobalMatrices[node->m_nodedata] = global;
            for (auto& child : node->m_children)
                self(self, child.get(), global);
        };
        buildRestGlobals(buildRestGlobals, &m_AssimpNodeNameTree, Matrix4x4::Identity);
    }
    if (extension == ".gltf" || extension == ".glb")
    {
        for (auto& [name, bone] : m_BoneDictionary)
        {
            if (bone.weights.empty())
                continue;
            const auto restGlobal = m_RestGlobalMatrices.find(name);
            if (restGlobal != m_RestGlobalMatrices.end())
                bone.OffsetMatrix = restGlobal->second.Invert();
        }
    }

    // レンダラの準備は InitRenderResources で行う(描画文脈を使うため)。
    m_hideEmbeddedShieldSubset = filename.find("SwordShieldPack_Player") != std::string::npos;

    float playerExtent = 100.0f;
    if (!m_vertices.empty())
    {
        Vector3 minPosition = m_vertices.front().Position;
        Vector3 maxPosition = minPosition;
        for (const auto& vertex : m_vertices)
        {
            minPosition = Vector3::Min(minPosition, vertex.Position);
            maxPosition = Vector3::Max(maxPosition, vertex.Position);
        }
        playerExtent = std::max(maxPosition.y - minPosition.y, 1.0f);
    }

    // FBXの状態に関係なく、剣を振る機能を確認できる描画用メッシュ。
    m_swordProxyLength = playerExtent * 0.75f;
    m_swordProxyMesh = std::make_unique<CGuaranteedSwordMesh>();

    // プレイヤー武器の追加接続処理。Fallen Paladinの元FBXには分離した剣が含まれるため、
    // 汎用デバッグ剣ではなく、抽出済みでテクスチャ付きのモデルを使う。
    const bool usesEmbeddedSword = filename.find("SwordShieldPack_Player") != std::string::npos;
    m_swordUsesPlayerAsset = filename.find("FallenPaladin_Player") != std::string::npos;
    if (usesEmbeddedSword)
    {
        // パックモデルにはSword_joint配下へスキニング済みの剣が含まれる。
        // 分離した剣を二重に読み込まず、キャラクターと一緒に描画される内蔵剣の
        // 関節を攻撃判定にも使う。
        m_swordEmbeddedInPlayerAsset = true;
        m_swordEnabled = false;
        m_swordUsesPlayerAsset = false;
        m_swordAssetPath = "embedded:mixamorig:Sword_joint";
        m_swordBoneName = "mixamorig:Sword_joint";
        m_embeddedSwordVertexIndices.clear();
        for (const SUBSET& subset : GetSubsets())
        {
            std::string meshName = subset.MeshName;
            std::transform(meshName.begin(), meshName.end(), meshName.begin(),
                [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (meshName.find("sword") == std::string::npos &&
                meshName.find("weapon") == std::string::npos)
                continue;
            for (unsigned int i = 0; i < subset.VertexNum; ++i)
                m_embeddedSwordVertexIndices.push_back(subset.VertexBase + i);
            std::cout << "[Sword] embedded mesh=" << subset.MeshName
                << " vertices=" << subset.VertexNum << std::endl;
        }
        m_swordWorldSegmentValid = false;
        return;
    }
    std::filesystem::path swordPath = m_swordUsesPlayerAsset
        ? std::filesystem::path("assets/model/FallenPaladin/runtime/FallenPaladin_Sword.glb")
        : std::filesystem::path("assets/model/Sword.fbx");
    if (!std::filesystem::exists(swordPath))
    {
        swordPath = m_swordUsesPlayerAsset
            ? std::filesystem::path("../assets/model/FallenPaladin/runtime/FallenPaladin_Sword.glb")
            : std::filesystem::path("../assets/model/Sword.fbx");
    }
    if (std::filesystem::exists(swordPath))
    {
        m_swordAssetPath = swordPath.string();
        // 常に絶対パスを使う。Visual Studio実行とEXEのダブルクリックでは
        // 作業フォルダが異なる場合があり、相対パスだと保存できたように見えて
        // 次回起動時に別ファイルを読み込むことがある。
        m_swordPresetPath = std::filesystem::absolute(swordPath).string() + ".attach.txt";
        m_swordMesh = std::make_unique<CStaticMesh>();
        // 読み込みノードの変換を適用し、抽出した剣が読み込み元のローカル位置に残らないようにする。
        m_swordMesh->Load(swordPath.string(), "assets/model/", true);
        if (!m_swordMesh->GetVertices().empty())
        {
            Vector3 minPosition = m_swordMesh->GetVertices().front().Position;
            Vector3 maxPosition = minPosition;
            for (const auto& vertex : m_swordMesh->GetVertices())
            {
                minPosition = Vector3::Min(minPosition, vertex.Position);
                maxPosition = Vector3::Max(maxPosition, vertex.Position);
            }
            const Vector3 extent = maxPosition - minPosition;
            m_swordModelCenter = (minPosition + maxPosition) * 0.5f;
            const float swordLength = std::max({ extent.x, extent.y, extent.z, 0.001f });
            if (extent.x >= extent.y && extent.x >= extent.z)
                m_swordCollisionLocalAxis = Vector3(1.0f, 0.0f, 0.0f);
            else if (extent.y >= extent.z)
                m_swordCollisionLocalAxis = Vector3(0.0f, 1.0f, 0.0f);
            else
                m_swordCollisionLocalAxis = Vector3(0.0f, 0.0f, 1.0f);
            m_swordScale = playerExtent * 0.75f / swordLength;
            if (m_swordUsesPlayerAsset)
            {
                // 抽出した剣はプレイヤー用の2.9単位で作られている。
                // 剣を手の中心に置いた後、柄側の端が手に来るよう長さの半分ほど移動する。
                m_swordScale = 1.0f;
                m_swordLocalHalfLength = swordLength * 0.5f;
                // 元剣のローカルZ軸はアイドル姿勢で前腕に対して斜めになっている。
                // ローカルY回転を加え、胴体を横切らず下向きに持たせる。
                m_swordRotationDegrees = Vector3(81.50f, -46.50f, 76.75f);
                // 実行時リグのhand.rは見た目の手のひらへ合わせている。
                // 剣は境界中心を基準にしているため、この描画器の行ベクトル規約では
                // 握りを手のひらへ入れるため少し+ローカルZへ置く。
                // モデル固有値だが、読み込んだ剣の長さに比例させ、描画と攻撃判定で同じ行列を使う。
                // 剣の境界中心を引いた後の柄・柄尻領域の重心から測定した値である。
                m_swordGripLocalPoint = Vector3(-0.0484f, 0.0094f, 0.7171f);
                // 実際に合わせた手の位置を維持する。
                // DirectXの行ベクトル変換にはモデルのノード基底が含まれるため、自動補正を
                // もう一度適用すると剣が手から離れてしまう。
                // 現在の手姿勢では手のひらが刃の中心と重なるため、接続ローカルZ方向へ
                // 柄側を寄せ、刃の中央ではなく握り・鍔が手のひらに来るようにする。
                m_swordHandOffset = Vector3(0.650f, -0.070f, 0.646f);
                m_swordUseGuaranteedProxy = false;
            }
        }
        int bestBoneScore = 0;
        for (const auto& [name, bone] : m_BoneDictionary)
        {
            const int score = SwordBonePriority(name);
            if (score > bestBoneScore)
            {
                bestBoneScore = score;
                m_swordBoneName = name;
            }
        }
        std::cout << "[Sword] vertices=" << m_swordMesh->GetVertices().size()
            << " subsets=" << m_swordMesh->GetSubsets().size()
            << " attachBone=" << m_swordBoneName
            << " scale=" << m_swordScale << std::endl;
    }
    LoadSwordAttachmentPreset();

}

// 階層構造を考慮したボーンコンビネーション行列を更新
void CAnimationMesh::UpdateBoneMatrix(
    CTreeNode<std::string>* ptree, 
    Matrix4x4 matrix)                                                       // 20240714 DX化   
{
    // ノード名からボーン辞書を使ってボーン情報を取得
    BONE* bone = &m_BoneDictionary[ptree->m_nodedata];                      // 20240714 DX化       

    Matrix4x4 bonecombination;                                              // 20240714 DX化；

    // ボーンオフセット行列×ボーンアニメメーション行列×逆ボーンオフセット行列
    bonecombination = bone->OffsetMatrix * bone->AnimationMatrix * matrix;  // 20240714 DX化
    bone->Matrix = bonecombination;                                         // 20240714 DX化

    // 自分の姿勢を表す行列を作成
    Matrix4x4 mybonemtx;                                                    // 20240714 DX化
    mybonemtx = bone->AnimationMatrix * matrix;                             // 20240714 DX化
    m_DebugBoneMatrices[ptree->m_nodedata] = mybonemtx;
    // 子ノードに対して再帰的に処理                                           // 20240714 DX化
    for (unsigned int n = 0; n < ptree->m_children.size(); n++)             // 20240714 DX化
    {                                                                       // 20240714 DX化
        UpdateBoneMatrix(ptree->m_children[n].get(), mybonemtx);            // 20240714 DX化
    }                                                                       // 20240714 DX化
}

// ローカルポーズ生成
void CAnimationMesh::BuildLocalPoseMap(
    const aiAnimation* animationdata,
    int& CurrentFrame,
    std::unordered_map<std::string, SRTQ>& localposemap,
    float frameFraction, bool loopAnimation)
{
    // アニメーションデータ取得
    const aiAnimation* animation = animationdata;

    // ボーン数分ループしてボーン行列を作成
    for (unsigned int c = 0; c < animation->mNumChannels; c++)
    {
        aiNodeAnim* nodeAnim = animation->mChannels[c];

        if (!nodeAnim || nodeAnim->mNumRotationKeys == 0 || nodeAnim->mNumPositionKeys == 0)
            continue;
        const auto keyIndex = [&](unsigned int count, unsigned int offset) {
            const unsigned int frame = static_cast<unsigned int>(std::max(CurrentFrame, 0));
            return loopAnimation ? (frame + offset) % count : std::min(frame + offset, count - 1);
        };
        const float blend = std::clamp(frameFraction, 0.0f, 1.0f);
        aiQuaternion rot;
        aiQuaternion::Interpolate(rot,
            nodeAnim->mRotationKeys[keyIndex(nodeAnim->mNumRotationKeys, 0)].mValue,
            nodeAnim->mRotationKeys[keyIndex(nodeAnim->mNumRotationKeys, 1)].mValue, blend);
        rot.Normalize();
        // 位置もキーの間を補間する。以前は現在のキーの値だけを読んでいたため、腰(根元の骨)が動くクリップでは
        // 回転は滑らかに進むのに腰の位置だけがキーごとに段々に飛び、地面に着けた足が前後に揺れて滑って見えた
        // (尾回転のモーションで、軸足が毎秒60〜280で揺れ、前足を下ろす所で体が0.2ほど上下した。撮影の記録で確認)。
        // 補間しても腰の動きそのもの(上下の幅)は変わらない。敵のワールド位置と接地は引き続きGameScene側のSRTで管理する。
        const aiVector3D posA =
            nodeAnim->mPositionKeys[keyIndex(nodeAnim->mNumPositionKeys, 0)].mValue;
        const aiVector3D posB =
            nodeAnim->mPositionKeys[keyIndex(nodeAnim->mNumPositionKeys, 1)].mValue;
        const aiVector3D pos = posA + (posB - posA) * blend;

        // assimp SRT=>DX版　SRT
        Vector3 s = { 1.0f,1.0f,1.0f };     // 20240714 DX化
        // 拡大のキーは使うと決めたモデルだけ読む(SetUseAnimationScaleKeys)。
        if (m_useAnimationScaleKeys && nodeAnim->mNumScalingKeys > 0)
        {
            const aiVector3D scale =
                nodeAnim->mScalingKeys[keyIndex(nodeAnim->mNumScalingKeys, 0)].mValue;
            s = Vector3(scale.x, scale.y, scale.z);
        }
        Vector3 t = { pos.x,pos.y,pos.z };  // 20240714 DX化
        Quaternion r{};                     // 20240714 DX化

        r.x = rot.x;                        // 20240714 DX化
        r.y = rot.y;                        // 20240714 DX化
        r.z = rot.z;                        // 20240714 DX化
        r.w = rot.w;                        // 20240714 DX化

        SRTQ srtq;
        srtq.scale = s;
        srtq.pos = t;
        srtq.rot = Vector3(0, 0, 0);
        srtq.quat = r;

        localposemap[nodeAnim->mNodeName.C_Str()] = srtq;
    }
}

// アニメーションの更新
void CAnimationMesh::Update(BoneCombMatrix& bonecombarray,int& CurrentFrame,
    float frameFraction, bool loopAnimation)
{
    m_DebugBoneMatrices.clear();
    // アニメーションデータ取得
    aiAnimation* animation = m_CurrentAnimation;

    // ローカルポーズを生成
    std::unordered_map<std::string, SRTQ> localpose;
    BuildLocalPoseMap(
        m_CurrentAnimation,
        CurrentFrame,
        localpose, frameFraction, loopAnimation);

    // クリップにキーが無いボーンは休止姿勢にする。以前は書き換えずに残していたため、
    // ドラゴンの歩き・待機クリップに無い back1(後脚と尾の親)が、攻撃クリップの最後の姿勢のまま
    // 残り、攻撃の後に後脚が上がったままになっていた(読み込み直後は単位行列で、最初から崩れていた)。
    ResetBonesToRestPose(localpose);

    // localpose の中身を 1 件ずつ取り出す
    for (auto& pair : localpose) {
        // map の「キー（ボーン名）」と「値（SRTQデータ）」を明示的に取り出す
        const std::string& bonename = pair.first;   // ボーンの名前
        SRTQ& srtq = pair.second;                   // 位置・回転・スケールの情報

        // ノード名からボーン辞書を使ってassimpのボーン情報を取得
        BONE* bone = &m_BoneDictionary[bonename];

        Matrix4x4 scalemtx = Matrix4x4::CreateScale(srtq.scale);
        Matrix4x4 rotmtx = Matrix4x4::CreateFromQuaternion(srtq.quat);
        Matrix4x4 transmtx = Matrix4x4::CreateTranslation(srtq.pos);

        // ローカル座標からボーンのアニメーション行列を作成
        bone->AnimationMatrix = scalemtx * rotmtx * transmtx;
    }
    m_LastSampledPose = std::move(localpose);

    UpdateBoneMatrix(&m_AssimpNodeNameTree, Matrix4x4::Identity);       // 20240714 DX化   

    // ボーンコンビネーション行列の配列をセット
    for (const auto& bone : m_BoneDictionary)
    {
        bonecombarray.ConstantBufferMemory.BoneCombMtx[bone.second.idx] = bone.second.Matrix.Transpose();   // 20240714 DX化
    }
}

void CAnimationMesh::UpdateBlendedRotationAnimation(
    BoneCombMatrix& bonecombarray,
    const aiAnimation* fromAnimation,
    int fromFrame,
    float fromFrameFraction,
    bool loopFromAnimation,
    const aiAnimation* toAnimation,
    int toFrame,
    float toFrameFraction,
    bool loopToAnimation,
    float blendRate)
{
    m_DebugBoneMatrices.clear();

    std::unordered_map<std::string, SRTQ> fromPose;
    std::unordered_map<std::string, SRTQ> toPose;
    if (fromAnimation != nullptr)
    {
        BuildLocalPoseMap(
            fromAnimation,
            fromFrame,
            fromPose,
            fromFrameFraction,
            loopFromAnimation);
    }
    if (toAnimation != nullptr)
    {
        BuildLocalPoseMap(
            toAnimation,
            toFrame,
            toPose,
            toFrameFraction,
            loopToAnimation);
    }
    ApplyBlendedRotationPose(bonecombarray, fromPose, toPose, blendRate);
}

void CAnimationMesh::UpdateBlendedRotationAnimation(
    BoneCombMatrix& bonecombarray,
    const std::unordered_map<std::string, SRTQ>& fromPose,
    const aiAnimation* toAnimation,
    int toFrame,
    float toFrameFraction,
    bool loopToAnimation,
    float blendRate)
{
    m_DebugBoneMatrices.clear();
    std::unordered_map<std::string, SRTQ> toPose;
    if (toAnimation != nullptr)
    {
        BuildLocalPoseMap(
            toAnimation,
            toFrame,
            toPose,
            toFrameFraction,
            loopToAnimation);
    }
    ApplyBlendedRotationPose(bonecombarray, fromPose, toPose, blendRate);
}

void CAnimationMesh::ApplyBlendedRotationPose(
    BoneCombMatrix& bonecombarray,
    const std::unordered_map<std::string, SRTQ>& fromPose,
    std::unordered_map<std::string, SRTQ>& toPose,
    float blendRate)
{
    const float rate = std::clamp(blendRate, 0.0f, 1.0f);
    std::unordered_map<std::string, SRTQ> blendedPose;
    blendedPose.reserve(std::max(fromPose.size(), toPose.size()));

    // to側にあるボーンを基準にする。スケールは補間せずto側を使う。
    // ボーンの位置(親から見た位置)も回転と同じ割合で混ぜる。敵のワールド移動はSRT側が管理するが、
    // 腰の高さ・前後の位置はクリップのボーンの位置に入っている。以前は位置をto側にしていたため、
    // 腰の高さが違うクリップへつなぐと、つなぎの最初のフレームで体ごと飛んだ
    // (下がる走り→周りを歩く で、記録で体と4本の足が1フレームに約4下がった)。
    for (const auto& [boneName, toSrtq] : toPose)
    {
        SRTQ blended = toSrtq;
        const auto fromIt = fromPose.find(boneName);
        if (fromIt != fromPose.end())
        {
            blended.quat = Quaternion::Slerp(fromIt->second.quat, toSrtq.quat, rate);
            blended.pos = Vector3::Lerp(fromIt->second.pos, toSrtq.pos, rate);
        }
        blendedPose.emplace(boneName, blended);
    }

    // どちらのクリップにもキーが無いボーンは休止姿勢にする(Update() と同じ理由)。
    ResetBonesToRestPose(toPose, &fromPose);

    for (const auto& [boneName, srtq] : blendedPose)
    {
        auto boneIt = m_BoneDictionary.find(boneName);
        if (boneIt == m_BoneDictionary.end())
            continue;

        Matrix4x4 scalemtx = Matrix4x4::CreateScale(srtq.scale);
        Matrix4x4 rotmtx = Matrix4x4::CreateFromQuaternion(srtq.quat);
        Matrix4x4 transmtx = Matrix4x4::CreateTranslation(srtq.pos);
        boneIt->second.AnimationMatrix = scalemtx * rotmtx * transmtx;
    }

    // to側にキーが無いボーンは、from側の姿勢から休止姿勢へ混ぜる。
    // 以前はfrom側をそのまま保持していたため、攻撃→歩きでは攻撃の back1 が残り続けた。
    // (保持していたのは単位行列=原点へ潰れるのを避けるためで、休止姿勢へ向かえばその心配も無い)
    for (const auto& [boneName, fromSrtq] : fromPose)
    {
        if (blendedPose.find(boneName) != blendedPose.end())
            continue;
        auto boneIt = m_BoneDictionary.find(boneName);
        if (boneIt == m_BoneDictionary.end())
            continue;
        const Matrix4x4 fromMatrix =
            Matrix4x4::CreateScale(fromSrtq.scale) *
            Matrix4x4::CreateFromQuaternion(fromSrtq.quat) *
            Matrix4x4::CreateTranslation(fromSrtq.pos);
        boneIt->second.AnimationMatrix =
            BlendLocalSrt(fromMatrix, boneIt->second.AnimationMatrix, rate);
    }

    UpdateBoneMatrix(&m_AssimpNodeNameTree, Matrix4x4::Identity);
    for (const auto& bone : m_BoneDictionary)
        bonecombarray.ConstantBufferMemory.BoneCombMtx[bone.second.idx] =
            bone.second.Matrix.Transpose();
    // 混ざった姿勢を控える(つなぎの途中で次のつなぎを始めるときのつなぎ元)。
    m_LastSampledPose = std::move(blendedPose);
}

float CAnimationMesh::GetAnimatedLocalMaxZ() const
{
    // 追加のピッチが無ければ、最下点はローカルZの最大値そのもの。
    return -GetAnimatedLowestLocalHeight(0.0f);
}

float CAnimationMesh::GetAnimatedLowestLocalHeight(float extraPitchRadians) const
{
    // 行ベクトル規約でX軸へθ回転すると、ワールドYは y*cosθ - z*sinθ になる。
    // 基準姿勢のθ=90度では -z となり、Z最大の頂点が最下点になる(従来の実装)。
    // θ=90度+pのときは cos=-sin(p)、sin=cos(p) なので、高さは -y*sin(p) - z*cos(p)。
    return GetAnimatedLowestAlong(
        Vector3(0.0f, -std::sin(extraPitchRadians), -std::cos(extraPitchRadians)));
}

float CAnimationMesh::GetAnimatedLocalMinY() const
{
    return GetAnimatedLowestAlong(Vector3(0.0f, 1.0f, 0.0f));
}

float CAnimationMesh::GetAnimatedLowestAlong(const Vector3& upAxis) const
{
    if (m_vertices.empty())
        return 0.0f;

    // 欲しいのは「upAxis 方向の高さ」1つだけなので、頂点を行列で丸ごと変形しない。
    // 行ベクトル規約で p' = (x, y, z, 1) * M のとき、p'・up = x*(1行目・up) + y*(2行目・up) + z*(3行目・up) + (4行目・up)。
    // 骨ごとにこの4つの係数を先に求めておけば、頂点ごとは掛け算と足し算だけで済む(式は以前と同じ)。
    // 以前は頂点ごとに Vector3::Transform を最大4回呼んでいて、敵(Wyvern)で毎フレーム約2.5ms(Debug版)かかっていた。
    struct BoneHeight
    {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
        float w = 0.0f;
        bool valid = false;
    };
    std::array<BoneHeight, MAX_BONE> boneHeights{};
    for (const auto& [name, bone] : m_BoneDictionary)
    {
        (void)name;
        if (bone.idx < 0 || bone.idx >= MAX_BONE)
            continue;
        const Matrix4x4& m = bone.Matrix;
        BoneHeight& h = boneHeights[bone.idx];
        h.x = m._11 * upAxis.x + m._12 * upAxis.y + m._13 * upAxis.z;
        h.y = m._21 * upAxis.x + m._22 * upAxis.y + m._23 * upAxis.z;
        h.z = m._31 * upAxis.x + m._32 * upAxis.y + m._33 * upAxis.z;
        h.w = m._41 * upAxis.x + m._42 * upAxis.y + m._43 * upAxis.z;
        h.valid = true;
    }
    const float upX = upAxis.x;
    const float upY = upAxis.y;
    const float upZ = upAxis.z;

    float lowestHeight = (std::numeric_limits<float>::max)();
    bool hasVertex = false;
    // 頂点が多いモデルは等間隔に間引いて見る(足の指のように地面に着く部分は頂点が密なので、間引いても拾える)。
    const size_t stride = m_groundingSampleBudget > 0
        ? std::max<size_t>(1, m_vertices.size() / m_groundingSampleBudget)
        : 1;
    for (size_t vertexIndex = 0; vertexIndex < m_vertices.size(); vertexIndex += stride)
    {
        // 剣は体の一番低い点に入れない(倒れたときに剣先が床を向き、それを床に合わせて体ごと浮いた)。
        if (vertexIndex < m_groundingIgnoredVertices.size() && m_groundingIgnoredVertices[vertexIndex])
            continue;
        const VERTEX_3D& vertex = m_vertices[vertexIndex];
        const float px = vertex.Position.x;
        const float py = vertex.Position.y;
        const float pz = vertex.Position.z;
        float height = 0.0f;
        float weightSum = 0.0f;
        for (int slot = 0; slot < 4; ++slot)
        {
            const int boneIndex = vertex.BoneIndex[slot];
            const float weight = vertex.BoneWeight[slot];
            if (boneIndex < 0 || boneIndex >= MAX_BONE || weight <= 0.0f)
                continue;

            const BoneHeight& h = boneHeights[boneIndex];
            if (!h.valid)
                continue;

            height += (px * h.x + py * h.y + pz * h.z + h.w) * weight;
            weightSum += weight;
        }

        const float restHeight = px * upX + py * upY + pz * upZ;
        if (weightSum > 0.0001f)
        {
            // GPU側と同じく、4ウェイトへ収まらなかった残りは恒等変換で補う。
            if (weightSum < 1.0f)
                height += restHeight * (1.0f - weightSum);
        }
        else
        {
            height = restHeight;
        }

        if (height < lowestHeight)
        {
            lowestHeight = height;
            // 一番強く効いている骨を控える(どの部位が一番低いかを記録に出すため)。
            int strongest = -1;
            float strongestWeight = 0.0f;
            for (int slot = 0; slot < 4; ++slot)
            {
                if (vertex.BoneWeight[slot] > strongestWeight)
                {
                    strongestWeight = vertex.BoneWeight[slot];
                    strongest = vertex.BoneIndex[slot];
                }
            }
            m_lastLowestBoneIndex = strongest;
        }
        hasVertex = true;
    }

    return hasVertex ? lowestHeight : 0.0f;
}

std::string CAnimationMesh::GetLastLowestBoneName() const
{
    for (const auto& [name, bone] : m_BoneDictionary)
    {
        if (bone.idx == m_lastLowestBoneIndex)
            return name;
    }
    return {};
}

void CAnimationMesh::ApplyAnimationToBones(
    aiAnimation* animationdata,
    int currentFrame,
    float frameFraction,
    const std::vector<std::string>& animatedBoneNames,
    bool loopAnimation,
    const std::string& translationBone)
{
    const auto isAnimatedBone = [&animatedBoneNames](const std::string& name)
    {
        return std::find(animatedBoneNames.begin(), animatedBoneNames.end(), name) !=
            animatedBoneNames.end();
    };

    if (animationdata != nullptr)
    {
        // FBX出力ではボーンごとのキー数が一致しないことがある。
        // 剣モーションでは前腕のキーが胴体より多く、同じ生キー番号を使うと
        // 腕が動いている間に胴体だけ先にループするため、クリップ内の正規化時間で
        // 全チャンネルを同じ位置からサンプリングする。
        unsigned int maxRotationKeys = 0;
        for (unsigned int c = 0; c < animationdata->mNumChannels; ++c)
            maxRotationKeys = std::max(
                maxRotationKeys,
                animationdata->mChannels[c]->mNumRotationKeys);
        const unsigned int sampledFrame = maxRotationKeys > 0 && loopAnimation
            ? static_cast<unsigned int>(std::max(currentFrame, 0)) % maxRotationKeys
            : static_cast<unsigned int>(std::max(currentFrame, 0));
        // キー番号の小数部を足してからクリップ内の正規化時間を求める。
        // これによりキーとキーの中間の時刻を表現でき、下でslerp補間できる。
        const float sampledPosition =
            static_cast<float>(sampledFrame) + std::clamp(frameFraction, 0.0f, 1.0f);
        const float normalizedFrame = maxRotationKeys > 1
            ? std::clamp(
                sampledPosition / static_cast<float>(maxRotationKeys - 1),
                0.0f,
                1.0f)
            : 0.0f;
        for (unsigned int c = 0; c < animationdata->mNumChannels; ++c)
        {
            aiNodeAnim* nodeAnim = animationdata->mChannels[c];
            const std::string boneName = nodeAnim->mNodeName.C_Str();
            if (!isAnimatedBone(boneName) || nodeAnim->mNumRotationKeys == 0)
                continue;

            auto boneIt = m_BoneDictionary.find(boneName);
            if (boneIt == m_BoneDictionary.end())
                continue;

            // キー間をslerpで補間する。
            // 以前は最も近いキーへ丸めていたため、元データ(約30fps)のキーが
            // そのまま段階的に切り替わり、60Hz以上の描画では明確にカクついて見えていた。
            // 球面線形補間にすることで、キーの間の姿勢を連続的に作る。
            aiQuaternion rotation = nodeAnim->mRotationKeys[0].mValue;
            if (nodeAnim->mNumRotationKeys > 1)
            {
                const float keyPosition =
                    normalizedFrame * static_cast<float>(nodeAnim->mNumRotationKeys - 1);
                const unsigned int keyIndex = std::min(
                    nodeAnim->mNumRotationKeys - 2,
                    static_cast<unsigned int>(std::max(0.0f, std::floor(keyPosition))));
                const float blend = std::clamp(
                    keyPosition - static_cast<float>(keyIndex), 0.0f, 1.0f);
                // aiQuaternion::Interpolateは最短経路のslerpを行い、
                // q と -q の符号違い(反対称性)も内部で処理してくれる。
                aiQuaternion::Interpolate(
                    rotation,
                    nodeAnim->mRotationKeys[keyIndex].mValue,
                    nodeAnim->mRotationKeys[keyIndex + 1].mValue,
                    blend);
            }
            Quaternion quaternion{};
            quaternion.x = rotation.x;
            quaternion.y = rotation.y;
            quaternion.z = rotation.z;
            quaternion.w = rotation.w;
            const Matrix4x4 rotationMatrix = Matrix4x4::CreateFromQuaternion(quaternion);

            // モデルのバインド姿勢の平行移動を維持する。
            // ワールド移動はシーン側が管理するため、ルート移動を読み込むと二重移動になる。
            const auto rest = m_RestLocalMatrices.find(boneName);
            if (rest != m_RestLocalMatrices.end())
        {
                Vector3 restPosition(rest->second._41,
                    rest->second._42, rest->second._43);

                // 腰など、指定されたボーンは「平行移動だけ」をクリップから取り込む。
                //
                // 回転まで取り込むと体全体が傾く。腰の回転はキャラクターの向きそのもので、
                // クリップ側の基準姿勢とモデルの休止姿勢が一致しないため、
                // そのまま適用すると寝転んだような姿勢になる(実機で確認済み)。
                // 欲しいのは沈み込みだけなので、回転は休止姿勢のまま維持する。
                //
                // 平行移動も絶対座標ではなく「クリップ先頭からの相対オフセット」にする。
                // ワールド移動はゲーム側(SRT)が管理しているため、
                // 絶対座標を入れると二重移動になる。
                // この沈み込みが無いと、腰が下がる前提で作られた脚の角度だけが適用され、
                // 脚が横へ開いて座り込んだ姿勢になる。
                const bool translationOnlyBone =
                    !translationBone.empty() && boneName == translationBone;
                if (translationOnlyBone && nodeAnim->mNumPositionKeys > 1)
                {
                    const unsigned int positionKeyCount = nodeAnim->mNumPositionKeys;
                    const float positionKeyPosition =
                        normalizedFrame * static_cast<float>(positionKeyCount - 1);
                    const unsigned int positionIndex = std::min(
                        positionKeyCount - 2,
                        static_cast<unsigned int>(
                            std::max(0.0f, std::floor(positionKeyPosition))));
                    const float positionBlend = std::clamp(
                        positionKeyPosition - static_cast<float>(positionIndex),
                        0.0f, 1.0f);
                    const aiVector3D a = nodeAnim->mPositionKeys[positionIndex].mValue;
                    const aiVector3D b = nodeAnim->mPositionKeys[positionIndex + 1].mValue;
                    const aiVector3D sampled = a + (b - a) * positionBlend;
                    const aiVector3D origin = nodeAnim->mPositionKeys[0].mValue;

                    // 上下方向だけを使う。
                    // 前後左右の移動はゲーム側(SRT)が管理しているので、
                    // 取り込むと足が滑ったり、その場でずれていったりする。
                    //
                    // さらに、クリップとモデルで長さの単位が違う(FBXはcm単位のことが多い)。
                    // 差分をそのまま足すと過大になり、キャラクターが地面へ埋まっていく。
                    // そこで「クリップ内での腰の高さに対する割合」へ直してから、
                    // モデル側の腰の高さへ掛ける。これで単位に依存しなくなる。
                    const float clipHipHeight = std::abs(origin.y);
                    if (clipHipHeight > 0.0001f)
                    {
                        const float sinkRatio = (sampled.y - origin.y) / clipHipHeight;
                        // 元データに極端な値が入っていても破綻しないよう、
                        // 沈み込みは腰の高さの±12%までに制限する。
                        const float clampedRatio = std::clamp(sinkRatio, -0.12f, 0.12f);
                        restPosition.y += restPosition.y * clampedRatio;
                    }
                }

                if (translationOnlyBone)
                {
                    // 回転は休止姿勢のものを使い、位置だけ差し替える。
                    Matrix4x4 pose = rest->second;
                    pose._41 = restPosition.x;
                    pose._42 = restPosition.y;
                    pose._43 = restPosition.z;
                    boneIt->second.AnimationMatrix = pose;
                }
                else
                {
                    boneIt->second.AnimationMatrix = rotationMatrix *
                        Matrix4x4::CreateTranslation(restPosition);
                }
            }
            else
            {
                boneIt->second.AnimationMatrix = rotationMatrix;
            }
        }
    }

}
void CAnimationMesh::UpdateAnimationWithManualPose(
    BoneCombMatrix& bonecombarray,
    aiAnimation* animationdata,
    int& CurrentFrame,
    const std::unordered_map<std::string, Matrix4x4>& manualLocalRotations,
    const std::vector<std::string>& animatedBoneNames,
    bool loopAnimation,
    float frameFraction,
    const std::unordered_map<std::string, Matrix4x4>* blendFromPose,
    float blendRate)
{
    m_DebugBoneMatrices.clear();
    const auto isAnimatedBone = [&animatedBoneNames](const std::string& name)
    {
        return std::find(animatedBoneNames.begin(), animatedBoneNames.end(), name) !=
            animatedBoneNames.end();
    };

    // モデルの休止姿勢から始め、下で選択したボーンだけを読み込んだクリップへ置き換える。
    for (auto& [name, bone] : m_BoneDictionary)
    {
        const auto rest = m_RestLocalMatrices.find(name);
        bone.AnimationMatrix = rest != m_RestLocalMatrices.end()
            ? rest->second
            : Matrix4x4::Identity;
    }

    ApplyAnimationToBones(
        animationdata, CurrentFrame, frameFraction, animatedBoneNames, loopAnimation);

    // タイトル姿勢は上半身だけへ適用する。
    // 歩きクリップの手のキーで剣の握りや契約書を持つ手が変わらないようにする。
    for (const auto& [boneName, localPose] : manualLocalRotations)
    {
        if (isAnimatedBone(boneName))
            continue;
        auto boneIt = m_BoneDictionary.find(boneName);
        auto rest = m_RestLocalMatrices.find(boneName);
        if (boneIt != m_BoneDictionary.end() && rest != m_RestLocalMatrices.end())
            boneIt->second.AnimationMatrix = localPose * rest->second;
    }

    // 指定ボーンだけを前姿勢から補間する。全身を一括で混ぜず、呼び出し側が
    // 渡したanimatedBoneNamesに限定することで、下半身の接地やルート移動を
    // 別レイヤーから維持できる。
    if (blendFromPose != nullptr && !blendFromPose->empty())
    {
        const float rate = std::clamp(blendRate, 0.0f, 1.0f);
        for (const std::string& boneName : animatedBoneNames)
        {
            const auto fromIt = blendFromPose->find(boneName);
            auto boneIt = m_BoneDictionary.find(boneName);
            if (fromIt == blendFromPose->end() || boneIt == m_BoneDictionary.end())
                continue;

            boneIt->second.AnimationMatrix = BlendLocalSrt(
                fromIt->second, boneIt->second.AnimationMatrix, rate);
        }
    }

    UpdateBoneMatrix(&m_AssimpNodeNameTree, Matrix4x4::Identity);
    for (const auto& bone : m_BoneDictionary)
    {
        if (bone.second.idx >= 0 && bone.second.idx < MAX_BONE)
            bonecombarray.ConstantBufferMemory.BoneCombMtx[bone.second.idx] =
                bone.second.Matrix.Transpose();
    }
}

void CAnimationMesh::UpdateLayeredAnimation(
    BoneCombMatrix& bonecombarray,
    aiAnimation* baseAnimation,
    int baseFrame,
    float baseFrameFraction,
    const std::vector<std::string>& baseBones,
    bool loopBaseAnimation,
    aiAnimation* overlayAnimation,
    int overlayFrame,
    float overlayFrameFraction,
    const std::vector<std::string>& overlayBones,
    bool loopOverlayAnimation,
    const std::unordered_map<std::string, Matrix4x4>& manualLocalRotations,
    const std::string& baseTranslationBone,
    const std::unordered_map<std::string, Matrix4x4>* overlayBlendFromPose,
    float overlayBlendRate)
{
    m_DebugBoneMatrices.clear();

    // 休止姿勢から始める。
    for (auto& [name, bone] : m_BoneDictionary)
    {
        const auto rest = m_RestLocalMatrices.find(name);
        bone.AnimationMatrix = rest != m_RestLocalMatrices.end()
            ? rest->second
            : Matrix4x4::Identity;
    }

    // 下半身(ベース)を先に適用し、その上へ上半身(オーバーレイ)を重ねる。
    // 同じボーンが両方の一覧にある場合は、後から書くオーバーレイが勝つ。
    ApplyAnimationToBones(
        baseAnimation, baseFrame, baseFrameFraction, baseBones, loopBaseAnimation,
        baseTranslationBone);
    ApplyAnimationToBones(
        overlayAnimation, overlayFrame, overlayFrameFraction, overlayBones,
        loopOverlayAnimation);

    // どちらのクリップにも含まれないボーンだけ、指定された姿勢で上書きする。
    const auto isDriven = [&baseBones, &overlayBones](const std::string& name)
    {
        return std::find(baseBones.begin(), baseBones.end(), name) != baseBones.end() ||
            std::find(overlayBones.begin(), overlayBones.end(), name) != overlayBones.end();
    };
    for (const auto& [boneName, localPose] : manualLocalRotations)
    {
        if (isDriven(boneName))
            continue;
        auto boneIt = m_BoneDictionary.find(boneName);
        auto rest = m_RestLocalMatrices.find(boneName);
        if (boneIt != m_BoneDictionary.end() && rest != m_RestLocalMatrices.end())
            boneIt->second.AnimationMatrix = localPose * rest->second;
    }

    // 攻撃開始時は、下半身の移動を維持したまま上半身だけを直前の
    // ロコモーション姿勢から攻撃姿勢へ補間する。全身を混ぜると、歩行側の
    // 足まで攻撃クリップへ引かれて接地が崩れるため、overlayBonesに限定する。
    if (overlayBlendFromPose != nullptr && !overlayBlendFromPose->empty())
    {
        const float rate = std::clamp(overlayBlendRate, 0.0f, 1.0f);
        for (const std::string& boneName : overlayBones)
        {
            const auto fromIt = overlayBlendFromPose->find(boneName);
            auto boneIt = m_BoneDictionary.find(boneName);
            if (fromIt == overlayBlendFromPose->end() || boneIt == m_BoneDictionary.end())
                continue;

            // 攻撃クリップがスケールキーを持たなくても、from側のバインド姿勢に
            // 含まれるスケールを保ったまま補間する。ここで回転・移動だけを
            // 再構成すると、攻撃開始時にプレイヤーが拡大して見えることがある。
            boneIt->second.AnimationMatrix = BlendLocalSrt(
                fromIt->second, boneIt->second.AnimationMatrix, rate);
        }
    }

    UpdateBoneMatrix(&m_AssimpNodeNameTree, Matrix4x4::Identity);
    for (const auto& bone : m_BoneDictionary)
    {
        if (bone.second.idx >= 0 && bone.second.idx < MAX_BONE)
            bonecombarray.ConstantBufferMemory.BoneCombMtx[bone.second.idx] =
                bone.second.Matrix.Transpose();
    }
}

namespace
{
    // 行ベクトル規約で、点pを中心にrotだけ回す行列。
    Matrix4x4 RotateAboutPoint(const Vector3& p, const Matrix4x4& rot)
    {
        return Matrix4x4::CreateTranslation(-p) * rot * Matrix4x4::CreateTranslation(p);
    }

    Vector3 MatrixPosition(const Matrix4x4& m)
    {
        return Vector3(m._41, m._42, m._43);
    }

    float SafeAcos(float value)
    {
        return std::acos(std::clamp(value, -1.0f, 1.0f));
    }

    // 目標までの距離を、脚を伸ばしきる長さの手前で滑らかに抑える。
    // 硬く切ると、遠い目標のときに膝が急に伸びきって棒のような脚になる。
    float SoftClampDistance(float distance, float maxLength, float softening)
    {
        const float soft = std::max(softening, 0.0001f);
        const float threshold = std::max(maxLength - soft, 0.0f);
        if (distance <= threshold)
            return distance;
        const float over = distance - threshold;
        return threshold + soft * (1.0f - std::exp(-over / soft));
    }
}

bool CAnimationMesh::GetBoneModelPosition(const std::string& boneName, Vector3& outPosition) const
{
    const auto found = m_DebugBoneMatrices.find(boneName);
    if (found == m_DebugBoneMatrices.end())
        return false;
    outPosition = MatrixPosition(found->second);
    return true;
}

bool CAnimationMesh::AddBoneLocalRotations(
    const std::unordered_map<std::string, Matrix4x4>& localRotations)
{
    // 行列が1ビットも変わっていないか。Update()がこの骨を書き換えたかの判定に使う。
    const auto sameMatrix = [](const Matrix4x4& a, const Matrix4x4& b)
    {
        return std::memcmp(&a, &b, sizeof(Matrix4x4)) == 0;
    };

    bool changed = false;
    // 1) 前回ここで足した分を取り消す。
    //    Update()がこのフレームで呼ばれなかった骨・更新の仕方(UpdateManualPose など)によっては、
    //    前フレームの姿勢(=前回足した結果)が残っているので、
    //    そこへさらに足すと回転が積み重なって骨が折れ曲がる。
    //    クリップが書き換えていれば(行列が変わっていれば)、その姿勢が正しいので取り消さない。
    for (const auto& [boneName, layer] : m_LayeredBoneRotations)
    {
        auto bone = m_BoneDictionary.find(boneName);
        if (bone == m_BoneDictionary.end())
            continue;
        if (!sameMatrix(bone->second.AnimationMatrix, layer.afterLayer))
            continue;
        bone->second.AnimationMatrix = layer.beforeLayer;
        changed = true;
    }
    m_LayeredBoneRotations.clear();

    // 2) 今回の分を足す。
    for (const auto& [boneName, rotation] : localRotations)
    {
        auto bone = m_BoneDictionary.find(boneName);
        if (bone == m_BoneDictionary.end())
            continue;
        LayeredBoneRotation layer;
        layer.beforeLayer = bone->second.AnimationMatrix;
        // 行ベクトル規約: 先に回してからクリップのローカル変換を掛けると、骨の根元を中心に回る。
        bone->second.AnimationMatrix = rotation * layer.beforeLayer;
        layer.afterLayer = bone->second.AnimationMatrix;
        m_LayeredBoneRotations.emplace(boneName, layer);
        changed = true;
    }
    return changed;
}

void CAnimationMesh::RefreshBoneMatrices(BoneCombMatrix& bonecombarray)
{
    UpdateBoneMatrix(&m_AssimpNodeNameTree, Matrix4x4::Identity);
    for (const auto& [name, bone] : m_BoneDictionary)
    {
        (void)name;
        if (bone.idx >= 0 && bone.idx < MAX_BONE)
            bonecombarray.ConstantBufferMemory.BoneCombMtx[bone.idx] = bone.Matrix.Transpose();
    }
}

bool CAnimationMesh::SolveLegIK(
    const LegIKChain& chain,
    const Vector3& targetToeModelPosition,
    float maxExtensionRatio,
    float softening,
    const Matrix4x4* footModelOrientation)
{
    auto upperIt = m_BoneDictionary.find(chain.upperLeg);
    auto lowerIt = m_BoneDictionary.find(chain.lowerLeg);
    auto footIt = m_BoneDictionary.find(chain.foot);
    if (upperIt == m_BoneDictionary.end() ||
        lowerIt == m_BoneDictionary.end() ||
        footIt == m_BoneDictionary.end())
    {
        return false;
    }
    const auto upperGlobalIt = m_DebugBoneMatrices.find(chain.upperLeg);
    const auto lowerGlobalIt = m_DebugBoneMatrices.find(chain.lowerLeg);
    const auto footGlobalIt = m_DebugBoneMatrices.find(chain.foot);
    const auto toeGlobalIt = m_DebugBoneMatrices.find(chain.toe);
    if (upperGlobalIt == m_DebugBoneMatrices.end() ||
        lowerGlobalIt == m_DebugBoneMatrices.end() ||
        footGlobalIt == m_DebugBoneMatrices.end() ||
        toeGlobalIt == m_DebugBoneMatrices.end())
    {
        return false;
    }

    const Matrix4x4 upperGlobal = upperGlobalIt->second;
    const Matrix4x4 lowerGlobal = lowerGlobalIt->second;
    const Matrix4x4 footGlobal = footGlobalIt->second;
    const Matrix4x4 toeGlobal = toeGlobalIt->second;

    // a=股、b=膝、c=足首。tは足首の目標。
    // 足首を目標にするのは、足の向きを元の姿勢のまま残すため。
    // つま先を目標にして解いてから足の向きを戻すと、その分つま先が目標からずれる
    // (実測でロック中も1コマ0.1ほど動いていた)。
    // 足首の目標 = つま先の目標 + 「元の姿勢での足首とつま先の差」。
    const Vector3 a = MatrixPosition(upperGlobal);
    const Vector3 b = MatrixPosition(lowerGlobal);
    const Vector3 c = MatrixPosition(footGlobal);
    // 足首の向きを指定されたときは、その向きで足を置いたときの「足首とつま先の差」を使う。
    Matrix4x4 footOrientation = footGlobal;
    if (footModelOrientation != nullptr)
        footOrientation = *footModelOrientation;
    footOrientation._41 = 0.0f;
    footOrientation._42 = 0.0f;
    footOrientation._43 = 0.0f;
    const Vector3 toeInFoot = MatrixPosition(toeGlobal * footGlobal.Invert());
    const Vector3 toeToFoot = -Vector3::Transform(toeInFoot, footOrientation);
    Vector3 t = targetToeModelPosition + toeToFoot;

    const float lab = (b - a).Length();
    const float lcb = (c - b).Length();
    if (lab < 0.0001f || lcb < 0.0001f)
        return false;

    Vector3 toTarget = t - a;
    const float rawDistance = toTarget.Length();
    if (rawDistance < 0.0001f)
        return false;
    const float maxLength = (lab + lcb) * std::clamp(maxExtensionRatio, 0.1f, 1.0f);
    const float lat = std::max(SoftClampDistance(rawDistance, maxLength, softening), 0.0001f);
    toTarget /= rawDistance;
    t = a + toTarget * lat;

    Vector3 ac = c - a;
    Vector3 ab = b - a;
    Vector3 ba = a - b;
    Vector3 bc = c - b;
    if (ac.Length() < 0.0001f)
        return false;

    // 今の角度と、目標へ届くための角度(余弦定理)。
    Vector3 acN = ac; acN.Normalize();
    Vector3 abN = ab; abN.Normalize();
    Vector3 baN = ba; baN.Normalize();
    Vector3 bcN = bc; bcN.Normalize();
    const float currentHipAngle = SafeAcos(acN.Dot(abN));
    const float currentKneeAngle = SafeAcos(baN.Dot(bcN));
    const float aimAngle = SafeAcos(acN.Dot(toTarget));
    const float desiredHipAngle = SafeAcos(
        (lcb * lcb - lab * lab - lat * lat) / (-2.0f * lab * lat));
    const float desiredKneeAngle = SafeAcos(
        (lat * lat - lab * lab - lcb * lcb) / (-2.0f * lab * lcb));

    // 膝の曲がる面の法線。脚が伸びきっていると求められないので、そのときは足の向きから補う。
    Vector3 bendAxis = ac.Cross(ab);
    if (bendAxis.Length() < 0.0001f)
        bendAxis = Vector3(footGlobal._11, footGlobal._12, footGlobal._13);
    if (bendAxis.Length() < 0.0001f)
        return false;
    bendAxis.Normalize();
    Vector3 aimAxis = ac.Cross(t - a);
    const bool hasAim = aimAxis.Length() > 0.0001f;
    if (hasAim)
        aimAxis.Normalize();

    // 股の回転(膝の角度合わせ + 目標へ向ける)をモデル空間で作る。
    Matrix4x4 hipRotation = Matrix4x4::CreateFromAxisAngle(
        bendAxis, desiredHipAngle - currentHipAngle);
    if (hasAim)
        hipRotation = hipRotation * Matrix4x4::CreateFromAxisAngle(aimAxis, aimAngle);
    const Matrix4x4 hipTransform = RotateAboutPoint(a, hipRotation);

    const Matrix4x4 upperGlobalNew = upperGlobal * hipTransform;
    const Matrix4x4 lowerGlobalAfterHip = lowerGlobal * hipTransform;
    const Matrix4x4 footGlobalAfterHip = footGlobal * hipTransform;

    // 膝の回転は、股を回した後の位置と面で作る。
    const Vector3 bAfter = MatrixPosition(lowerGlobalAfterHip);
    const Vector3 cAfter = MatrixPosition(footGlobalAfterHip);
    Vector3 kneeAxis = (cAfter - a).Cross(bAfter - a);
    if (kneeAxis.Length() < 0.0001f)
        kneeAxis = bendAxis;
    kneeAxis.Normalize();
    const Matrix4x4 kneeTransform = RotateAboutPoint(
        bAfter,
        Matrix4x4::CreateFromAxisAngle(kneeAxis, desiredKneeAngle - currentKneeAngle));

    const Matrix4x4 lowerGlobalNew = lowerGlobalAfterHip * kneeTransform;
    const Matrix4x4 footGlobalChain = footGlobalAfterHip * kneeTransform;

    // 足首は元の向き(指定があればその向き)のまま残し、位置だけ脚についていく(足の裏が地面と平行なまま残る)。
    Matrix4x4 footGlobalNew = footOrientation;
    const Vector3 footPosition = MatrixPosition(footGlobalChain);
    footGlobalNew._41 = footPosition.x;
    footGlobalNew._42 = footPosition.y;
    footGlobalNew._43 = footPosition.z;

    // ローカル行列へ戻す。親の行列は「今のローカル行列の逆 × 今のモデル空間の行列」で求まる。
    const Matrix4x4 upperParent = upperIt->second.AnimationMatrix.Invert() * upperGlobal;
    upperIt->second.AnimationMatrix = upperGlobalNew * upperParent.Invert();
    lowerIt->second.AnimationMatrix = lowerGlobalNew * upperGlobalNew.Invert();
    footIt->second.AnimationMatrix = footGlobalNew * lowerGlobalNew.Invert();
    // 膝の骨のほかの子(翼膜の付け根など)は、足首と同じく向きを元のまま残し、位置だけ脚についていかせる。
    const Matrix4x4 lowerInverse = lowerGlobal.Invert();
    const Matrix4x4 lowerNewInverse = lowerGlobalNew.Invert();
    for (const std::string& childName : chain.keepOrientation)
    {
        auto childIt = m_BoneDictionary.find(childName);
        const auto childGlobalIt = m_DebugBoneMatrices.find(childName);
        if (childIt == m_BoneDictionary.end() || childGlobalIt == m_DebugBoneMatrices.end())
            continue;
        const Matrix4x4 childGlobal = childGlobalIt->second;
        const Vector3 followed = MatrixPosition(childGlobal * lowerInverse * lowerGlobalNew);
        Matrix4x4 childGlobalNew = childGlobal;
        childGlobalNew._41 = followed.x;
        childGlobalNew._42 = followed.y;
        childGlobalNew._43 = followed.z;
        childIt->second.AnimationMatrix = childGlobalNew * lowerNewInverse;
    }
    return true;
}

std::unordered_map<std::string, Matrix4x4> CAnimationMesh::CaptureCurrentLocalPose() const
{
    std::unordered_map<std::string, Matrix4x4> pose;
    pose.reserve(m_BoneDictionary.size());
    for (const auto& [boneName, bone] : m_BoneDictionary)
        pose.emplace(boneName, bone.AnimationMatrix);
    return pose;
}

std::unordered_map<std::string, Matrix4x4> CAnimationMesh::SampleLocalPose(
    aiAnimation* animation,
    float normalizedTime,
    const std::vector<std::string>& boneNames)
{
    std::unordered_map<std::string, Matrix4x4> pose;
    if (animation == nullptr)
        return pose;

    // ApplyAnimationToBonesはボーン辞書へ直接書き込むので、対象ボーンの今の値を退避してから
    // 休止姿勢へ戻し、クリップを適用して読み取り、最後に元へ戻す。
    std::vector<std::pair<std::string, Matrix4x4>> saved;
    saved.reserve(boneNames.size());
    for (const std::string& name : boneNames)
    {
        auto boneIt = m_BoneDictionary.find(name);
        if (boneIt == m_BoneDictionary.end())
            continue;
        saved.emplace_back(name, boneIt->second.AnimationMatrix);
        boneIt->second.AnimationMatrix = GetRestLocalMatrix(name);
    }

    // 正規化時間をキー番号と小数部へ直す。キー数はチャンネルごとに違うことがあるので、
    // ApplyAnimationToBonesと同じく回転キーの最大数を基準にする。
    unsigned int maxRotationKeys = 0;
    for (unsigned int c = 0; c < animation->mNumChannels; ++c)
        maxRotationKeys = std::max(maxRotationKeys, animation->mChannels[c]->mNumRotationKeys);
    const float wrapped = normalizedTime - std::floor(normalizedTime);
    const float keyPosition = maxRotationKeys > 1
        ? wrapped * static_cast<float>(maxRotationKeys - 1)
        : 0.0f;
    const int frame = static_cast<int>(std::floor(keyPosition));
    const float fraction = keyPosition - static_cast<float>(frame);
    // ループ指定にすると末尾でキー番号が0へ巻き戻るため、ここでは非ループで渡す
    // (正規化時間の巻き戻しは上で済ませている)。
    ApplyAnimationToBones(animation, frame, fraction, boneNames, false, std::string());

    for (auto& [name, previous] : saved)
    {
        auto boneIt = m_BoneDictionary.find(name);
        pose.emplace(name, boneIt->second.AnimationMatrix);
        boneIt->second.AnimationMatrix = previous;
    }
    return pose;
}

void CAnimationMesh::ApplyLocalPose(
    BoneCombMatrix& bonecombarray,
    const std::unordered_map<std::string, Matrix4x4>& localPose,
    const std::unordered_map<std::string, Matrix4x4>& manualLocalRotations)
{
    m_DebugBoneMatrices.clear();
    for (auto& [name, bone] : m_BoneDictionary)
        bone.AnimationMatrix = GetRestLocalMatrix(name);

    for (const auto& [name, matrix] : localPose)
    {
        auto boneIt = m_BoneDictionary.find(name);
        if (boneIt != m_BoneDictionary.end())
            boneIt->second.AnimationMatrix = matrix;
    }

    for (const auto& [name, rotation] : manualLocalRotations)
    {
        if (localPose.find(name) != localPose.end())
            continue;
        auto boneIt = m_BoneDictionary.find(name);
        if (boneIt != m_BoneDictionary.end())
            boneIt->second.AnimationMatrix = rotation * GetRestLocalMatrix(name);
    }

    UpdateBoneMatrix(&m_AssimpNodeNameTree, Matrix4x4::Identity);
    for (const auto& [name, bone] : m_BoneDictionary)
    {
        if (bone.idx >= 0 && bone.idx < MAX_BONE)
            bonecombarray.ConstantBufferMemory.BoneCombMtx[bone.idx] = bone.Matrix.Transpose();
    }
}

Matrix4x4 CAnimationMesh::BlendLocalMatrix(const Matrix4x4& from, const Matrix4x4& to, float amount)
{
    return BlendLocalSrt(from, to, amount);
}

namespace
{
    const aiNodeAnim* FindChannel(const aiAnimation* animation, const std::string& boneName)
    {
        if (animation == nullptr)
            return nullptr;
        for (unsigned int c = 0; c < animation->mNumChannels; ++c)
        {
            const aiNodeAnim* channel = animation->mChannels[c];
            if (channel != nullptr && boneName == channel->mNodeName.C_Str())
                return channel;
        }
        return nullptr;
    }

    aiVector3D SamplePositionKeys(const aiNodeAnim* channel, float normalizedTime)
    {
        if (channel->mNumPositionKeys == 0)
            return aiVector3D(0.0f, 0.0f, 0.0f);
        if (channel->mNumPositionKeys == 1)
            return channel->mPositionKeys[0].mValue;
        const float position = std::clamp(normalizedTime, 0.0f, 1.0f) *
            static_cast<float>(channel->mNumPositionKeys - 1);
        const unsigned int index = std::min(
            channel->mNumPositionKeys - 2,
            static_cast<unsigned int>(std::floor(position)));
        const float blend = std::clamp(position - static_cast<float>(index), 0.0f, 1.0f);
        const aiVector3D& a = channel->mPositionKeys[index].mValue;
        const aiVector3D& b = channel->mPositionKeys[index + 1].mValue;
        return a + (b - a) * blend;
    }

    aiQuaternion SampleRotationKeys(const aiNodeAnim* channel, float normalizedTime)
    {
        if (channel->mNumRotationKeys == 0)
            return aiQuaternion();
        if (channel->mNumRotationKeys == 1)
            return channel->mRotationKeys[0].mValue;
        const float position = std::clamp(normalizedTime, 0.0f, 1.0f) *
            static_cast<float>(channel->mNumRotationKeys - 1);
        const unsigned int index = std::min(
            channel->mNumRotationKeys - 2,
            static_cast<unsigned int>(std::floor(position)));
        const float blend = std::clamp(position - static_cast<float>(index), 0.0f, 1.0f);
        aiQuaternion result;
        aiQuaternion::Interpolate(
            result, channel->mRotationKeys[index].mValue, channel->mRotationKeys[index + 1].mValue, blend);
        result.Normalize();
        return result;
    }

    Matrix4x4 QuaternionToMatrix(const aiQuaternion& q)
    {
        Quaternion dx{};
        dx.x = q.x;
        dx.y = q.y;
        dx.z = q.z;
        dx.w = q.w;
        return Matrix4x4::CreateFromQuaternion(dx);
    }
}

Vector3 CAnimationMesh::SampleBonePositionOffset(
    aiAnimation* animation, float normalizedTime, const std::string& boneName) const
{
    const aiNodeAnim* channel = FindChannel(animation, boneName);
    if (channel == nullptr || channel->mNumPositionKeys == 0)
        return Vector3(0.0f, 0.0f, 0.0f);
    const aiVector3D now = SamplePositionKeys(channel, normalizedTime);
    const aiVector3D& origin = channel->mPositionKeys[0].mValue;
    return Vector3(now.x - origin.x, now.y - origin.y, now.z - origin.z);
}

Matrix4x4 CAnimationMesh::SampleHipsInPlace(
    aiAnimation* animation, float normalizedTime, const std::string& boneName, int rotationMode) const
{
    Matrix4x4 rest = GetRestLocalMatrix(boneName);
    const aiNodeAnim* channel = FindChannel(animation, boneName);
    if (channel == nullptr)
        return rest;

    Vector3 restPosition(rest._41, rest._42, rest._43);
    Matrix4x4 restRotation = rest;
    restRotation._41 = 0.0f;
    restRotation._42 = 0.0f;
    restRotation._43 = 0.0f;

    // 上下: クリップの腰の高さを、そのままモデルの腰の高さにする。
    //
    // 以前は「クリップ先頭からの変化」を割合で足していた。ところが slash (5) のように
    // クリップの先頭ですでにしゃがんでいる(腰41cm、立つと約92cm)クリップでは、
    // 変化が0のまま腰だけが立った高さに残り、しゃがんだ脚の角度で足が宙に浮いた(実機で確認)。
    // 脚の角度はクリップの腰の高さを前提に作られているので、高さは絶対値で合わせる必要がある。
    //
    // 前提: クリップの位置キーとモデルの腰の休止位置が同じ単位(Mixamoはどちらもcm)。
    // 高さの軸はクリップはY、モデルの親空間は最も大きい成分の軸(このモデルではZ)。
    if (channel->mNumPositionKeys > 0)
    {
        const aiVector3D now = SamplePositionKeys(channel, normalizedTime);
        const float ax = std::abs(restPosition.x);
        const float ay = std::abs(restPosition.y);
        const float az = std::abs(restPosition.z);
        const int restAxis = (az >= ax && az >= ay) ? 2 : (ay >= ax ? 1 : 0);
        // クリップの高さの軸。Mixamo のクリップは Y が上で、モデルの親空間(Z が上)と違うので Y を使う。
        // クリップとモデルが同じリグから書き出したもの(騎士: どちらも Z が上)なら、同じ軸の値を使う
        // (Y を高さとして読むと、前後の位置を高さにしてしまい腰が床まで沈む)。
        const aiVector3D& first = channel->mPositionKeys[0].mValue;
        const float fx = std::abs(first.x);
        const float fy = std::abs(first.y);
        const float fz = std::abs(first.z);
        const int clipAxis = (fz >= fx && fz >= fy) ? 2 : (fy >= fx ? 1 : 0);
        const float height = clipAxis == restAxis
            ? (restAxis == 2 ? now.z : (restAxis == 1 ? now.y : now.x))
            : now.y;
        if (restAxis == 2)
            restPosition.z = std::copysign(height, restPosition.z);
        else if (restAxis == 1)
            restPosition.y = std::copysign(height, restPosition.y);
        else
            restPosition.x = std::copysign(height, restPosition.x);
    }

    Matrix4x4 rotation = restRotation;
    if (rotationMode == 1 && channel->mNumRotationKeys > 0)
    {
        // クリップのバインド姿勢からの回転の変化を、腰自身のローカル空間で休止姿勢へ重ねる。
        // 行ベクトル規約: 変化 = 現在 * 基準の逆、結果 = 変化 * 休止姿勢。
        // 親空間で重ねる(休止姿勢 * 基準の逆 * 現在)と、親の上の軸がクリップと違うモデルでは
        // 回転の軸がずれ、腰のひねりが前後の倒れに化けてキャラクターが寝転ぶ。
        //
        // 基準: クリップのファイル自身のバインド姿勢(Mixamoのクリップでは腰の回転なし = 単位回転。調査で確認)。
        // モデルの休止姿勢も同じバインド姿勢なので、クリップの腰の向きがそのままモデルに再現される。
        //
        // 以前の基準と、それぞれの問題:
        // - 攻撃クリップ自身の先頭: 先頭で前かがみ・しゃがみのクリップ(slash (5)など)ではその傾きが消え、脚の角度と合わない。
        // - 待機クリップの先頭: 待機は片手剣の構えで**腰が55度ひねれている**。その分だけ攻撃中の体が常に斜めを向き、
        //   前へ跳ぶダッシュ攻撃で「前を向いているのに斜めを向いて攻撃する」と指摘された。
        const Matrix4x4 now = QuaternionToMatrix(SampleRotationKeys(channel, normalizedTime));
        rotation = now * restRotation;
    }
    else if (rotationMode == 2 && channel->mNumRotationKeys > 0)
    {
        rotation = QuaternionToMatrix(SampleRotationKeys(channel, normalizedTime));
    }
    return rotation * Matrix4x4::CreateTranslation(restPosition);
}

float CAnimationMesh::DominantAxisComponent(const Matrix4x4& localMatrix)
{
    const float x = localMatrix._41;
    const float y = localMatrix._42;
    const float z = localMatrix._43;
    if (std::abs(z) >= std::abs(x) && std::abs(z) >= std::abs(y))
        return z;
    return std::abs(y) >= std::abs(x) ? y : x;
}

Matrix4x4 CAnimationMesh::GetRestLocalMatrix(const std::string& boneName) const
{
    const auto rest = m_RestLocalMatrices.find(boneName);
    return rest != m_RestLocalMatrices.end() ? rest->second : Matrix4x4::Identity;
}

void CAnimationMesh::ResetBonesToRestPose(
    const std::unordered_map<std::string, SRTQ>& pose,
    const std::unordered_map<std::string, SRTQ>* otherPose)
{
    // 骨格(クリップが動かす一番上の骨と、その下にある骨)だけを戻す。
    // 辞書には、ボーンの木をたどるときに作られたシーンの根やアーマチュアの節点も入っている。
    // それらはこれまで単位行列のまま使われ、描画側の向きや接地の補正もその前提で合わせてあるので、
    // 休止姿勢(Z上向き→Y上向きの変換などを含む)にすると体全体が回って宙に浮く(撮影で確認)。
    // 木を上からたどり、クリップにキーのある骨が最初に出てきたところ(ドラゴンでは base)から下を骨格とみなす。
    // 「ウェイトを持つ骨」で見分けると、ドラゴンの back1 のような中継の骨が漏れて戻らなかった(撮影で確認)。
    const auto animated = [&pose, otherPose](const std::string& name)
    {
        return pose.count(name) > 0 || (otherPose != nullptr && otherPose->count(name) > 0);
    };
    const auto reset = [&](auto&& self, const CTreeNode<std::string>* node, bool inSkeleton) -> void
    {
        const bool skeleton = inSkeleton || animated(node->m_nodedata);
        if (skeleton)
        {
            auto bone = m_BoneDictionary.find(node->m_nodedata);
            if (bone != m_BoneDictionary.end())
                bone->second.AnimationMatrix = GetRestLocalMatrix(node->m_nodedata);
        }
        for (const auto& child : node->m_children)
            self(self, child.get(), skeleton);
    };
    reset(reset, &m_AssimpNodeNameTree, false);
}

float CAnimationMesh::GetRestBoneModelHeight(const std::string& boneName) const
{
    const auto rest = m_RestGlobalMatrices.find(boneName);
    // 行ベクトル規約なので平行移動は4行目にある。
    return rest != m_RestGlobalMatrices.end() ? rest->second._42 : 0.0f;
}

void CAnimationMesh::UpdateManualPose(
    BoneCombMatrix& bonecombarray,
    const std::unordered_map<std::string, Matrix4x4>& localRotations)
{
    m_DebugBoneMatrices.clear();
    for (auto& [name, bone] : m_BoneDictionary)
    {
        auto rest = m_RestLocalMatrices.find(name);
        bone.AnimationMatrix = (rest != m_RestLocalMatrices.end())
            ? rest->second
            : Matrix4x4::Identity;
    }

    for (const auto& [name, rotation] : localRotations)
    {
        auto bone = m_BoneDictionary.find(name);
        auto rest = m_RestLocalMatrices.find(name);
        if (bone != m_BoneDictionary.end() && rest != m_RestLocalMatrices.end())
        {
            // 頂点をボーンのローカル回転で動かしてから、Rest姿勢と親階層へ戻す。
            bone->second.AnimationMatrix = rotation * rest->second;
        }
    }

    UpdateBoneMatrix(&m_AssimpNodeNameTree, Matrix4x4::Identity);
    for (const auto& [name, bone] : m_BoneDictionary)
    {
        if (bone.idx >= 0 && bone.idx < MAX_BONE)
        {
            bonecombarray.ConstantBufferMemory.BoneCombMtx[bone.idx] = bone.Matrix.Transpose();
        }
    }
}

void CAnimationMesh::ApplyModelProfile(const CharacterModelProfile& profile)
{
    if (!profile.weaponBone.empty())
        m_swordBoneName = profile.weaponBone;
    if (!profile.weaponHandBone.empty())
        m_swordHandBoneName = profile.weaponHandBone;
    m_swordRotationDegrees = profile.weaponRotationDegrees;
    m_swordHandOffset = profile.weaponHandOffset;
    m_swordScale = profile.weaponScale;

    if (!profile.embeddedWeapon)
        return;
    // 剣はモデルの一部(weaponBone へスキンした部品)。キャラクターと一緒に描画されるので、
    // 読み込み時に用意した別の剣(assets/model/Sword.fbx)は使わない(二重に描かれるため)。
    // 攻撃判定・軌跡は、剣の部品の頂点をスキンで動かした位置から求める。
    m_swordEmbeddedInPlayerAsset = true;
    m_embeddedSwordFromSkin = true;
    m_swordEnabled = false;
    m_swordUsesPlayerAsset = false;
    m_swordUseGuaranteedProxy = false;
    m_swordMesh.reset();
    m_swordPresetPath.clear();
    m_swordAssetPath = "embedded:" + m_swordBoneName;
    m_embeddedSwordVertexIndices.clear();
    std::string keyword = profile.embeddedWeaponMeshKeyword;
    std::transform(keyword.begin(), keyword.end(), keyword.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    for (const SUBSET& subset : GetSubsets())
    {
        std::string meshName = subset.MeshName;
        std::transform(meshName.begin(), meshName.end(), meshName.begin(),
            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (meshName.find(keyword) == std::string::npos)
            continue;
        for (unsigned int i = 0; i < subset.VertexNum; ++i)
            m_embeddedSwordVertexIndices.push_back(subset.VertexBase + i);
        std::cout << "[Sword] embedded mesh=" << subset.MeshName
            << " vertices=" << subset.VertexNum << " bone=" << m_swordBoneName << std::endl;
    }
    if (m_embeddedSwordVertexIndices.empty())
        std::cout << "[Sword] embedded weapon mesh not found (keyword=" << keyword << ")" << std::endl;
    m_groundingIgnoredVertices.assign(m_vertices.size(), false);
    for (const uint32_t index : m_embeddedSwordVertexIndices)
    {
        if (index < m_groundingIgnoredVertices.size())
            m_groundingIgnoredVertices[index] = true;
    }
    m_swordWorldSegmentValid = false;
}

static void CollectDebugBoneParents(
    const CTreeNode<std::string>* node,
    std::unordered_map<std::string, std::string>& parents)
{
    if (!node)
        return;

    for (const auto& child : node->m_children)
    {
        if (child && !node->m_nodedata.empty() && !child->m_nodedata.empty())
            parents[child->m_nodedata] = node->m_nodedata;
        CollectDebugBoneParents(child.get(), parents);
    }
}

std::vector<std::string> CAnimationMesh::GetBoneNames() const
{
    std::vector<std::string> names;
    names.reserve(m_BoneDictionary.size());
    for (const auto& [name, bone] : m_BoneDictionary)
    {
        if (!name.empty() && bone.idx >= 0 && bone.idx < MAX_BONE)
        {
            names.push_back(name);
        }
    }
    return names;
}

std::unordered_map<std::string, std::string> CAnimationMesh::GetDebugBoneParentNames() const
{
    std::unordered_map<std::string, std::string> parents;
    CollectDebugBoneParents(&m_AssimpNodeNameTree, parents);
    return parents;
}

void CAnimationMesh::GetAnimatedVertexPositions(std::vector<Vector3>& out, size_t sampleBudget) const
{
    out.clear();
    if (m_vertices.empty())
        return;

    std::array<const BONE*, MAX_BONE> bonesByIndex{};
    for (const auto& [name, bone] : m_BoneDictionary)
    {
        (void)name;
        if (bone.idx >= 0 && bone.idx < MAX_BONE)
            bonesByIndex[bone.idx] = &bone;
    }

    const size_t stride = sampleBudget > 0
        ? (std::max)(static_cast<size_t>(1), m_vertices.size() / sampleBudget)
        : 1;
    out.reserve(m_vertices.size() / stride + 1);
    for (size_t vertexIndex = 0; vertexIndex < m_vertices.size(); vertexIndex += stride)
    {
        // 剣は体の太さに入れない(GetAnimatedLowestAlong と同じ)。
        if (vertexIndex < m_groundingIgnoredVertices.size() && m_groundingIgnoredVertices[vertexIndex])
            continue;
        // スキニングは GetAnimatedLowestAlong(GPU側)と同じ式。
        const VERTEX_3D& vertex = m_vertices[vertexIndex];
        Vector3 skinned{};
        float weightSum = 0.0f;
        for (int slot = 0; slot < 4; ++slot)
        {
            const int boneIndex = vertex.BoneIndex[slot];
            const float weight = vertex.BoneWeight[slot];
            if (boneIndex < 0 || boneIndex >= MAX_BONE || weight <= 0.0f)
                continue;
            const BONE* bone = bonesByIndex[boneIndex];
            if (bone == nullptr)
                continue;
            skinned += Vector3::Transform(vertex.Position, bone->Matrix) * weight;
            weightSum += weight;
        }
        if (weightSum > 0.0001f)
        {
            if (weightSum < 1.0f)
                skinned += vertex.Position * (1.0f - weightSum);
        }
        else
        {
            skinned = vertex.Position;
        }
        out.push_back(skinned);
    }
}
