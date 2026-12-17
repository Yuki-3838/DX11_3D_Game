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
#include <unordered_set>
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

    //----------------------------------------------------------------------------
    //! 区切りの記号・空白・英字の大文字と小文字の違いに関係なくボーン名を比べるため、名前の表記をそろえる
    //! @param  [in] value ボーン名
    //! @return '_'、'-'、空白を除き、英字の大文字を小文字にした名前
    //----------------------------------------------------------------------------
    std::string NormalizeBoneName(std::string value)
    {
        value.erase(std::remove_if(value.begin(), value.end(), [](char c) {
            return c == '_' || c == '-' || c == ' ';
        }), value.end());
        for (char& c : value)
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        return value;
    }

    //----------------------------------------------------------------------------
    //! ボーンのローカル行列を、スケール・回転・平行移動に分けて補間する
    //! @param  [in] from   amount が 0 のときの行列
    //! @param  [in] to     amount が 1 のときの行列
    //! @param  [in] amount 補間の割合。0〜1 の範囲へ制限する
    //! @return スケールと平行移動は線形補間、回転は slerp で補間した行列
    //! @detail 行ベクトルの規約では、回転行列の各行の長さが各軸のスケールになります。
    //!         回転だけを取り出して組み立て直すと、バインド姿勢に含まれるボーン固有のスケールが消え、攻撃の開始時にモデルの一部が拡大・縮小します。
    //----------------------------------------------------------------------------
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

    //----------------------------------------------------------------------------
    //! 剣を取り付けるボーンを選ぶための、ボーン名の優先度
    //! @param  [in] name ボーン名
    //! @return 値が大きいほど優先する。右手首、右手、手、右腕の順に高く、捩りのボーンは 5000 を引く
    //----------------------------------------------------------------------------
    int SwordBonePriority(const std::string& name)
    {
        const std::string normalized = NormalizeBoneName(name);
        int score = 0;

        // 頂点の変形に実際に使われる右手首のボーンが「右手首D」のモデルがあるため、腕と腕捩より必ず優先する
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
}    // namespace

//----------------------------------------------------------------------------
//! Update で再生するクリップを設定する
//----------------------------------------------------------------------------
void CAnimationMesh::SetCurentAnimation(aiAnimation * currentanimation) {
    m_CurrentAnimation = currentanimation;
}

//----------------------------------------------------------------------------
//! ノードの名前の木を、深さ優先の順に1行に1つずつ標準出力へ表示する。デバッグ用
//! @param [in] ptree 表示を始めるノード
//----------------------------------------------------------------------------
static void DispNodeTree(CTreeNode<std::string>* ptree)
{
    std::cout << ptree->m_nodedata << std::endl;

    for (unsigned int n = 0; n < ptree->m_children.size(); n++)
    {
        DispNodeTree(ptree->m_children[n].get());
    }
}

//----------------------------------------------------------------------------
//! 剣を手へ合わせる位置・回転・拡大率を、プリセットのファイルから読み直す
//----------------------------------------------------------------------------
void CAnimationMesh::LoadSwordAttachmentPreset()
{
    if (m_swordPresetPath.empty())
        return;

    std::ifstream input(m_swordPresetPath);
    if (!input)
    {
        return;
    }

    // 1行に「キー 値」の組を書く形式。ファイルにないキーは、メンバーの既定値のまま使う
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

//----------------------------------------------------------------------------
//! モデルに内蔵された剣の、握りから剣先までの線分をワールド座標で求める
//----------------------------------------------------------------------------
bool CAnimationMesh::BuildEmbeddedSwordWorldSegment(
    const Matrix4x4& parentWorld,
    Vector3& base,
    Vector3& tip) const
{
    if (m_embeddedSwordVertexIndices.size() < 2)
        return false;
    const auto swordBoneIt = m_BoneDictionary.find(m_swordBoneName);

    //--------------------------------------------------------------
    // 手の骨から求める方法。Sword and Shield Pack のモデル専用
    //--------------------------------------------------------------
    // このモデルの内蔵の剣は一部の頂点のウェイトが混在・不正なため、CPU で変形した頂点を攻撃判定の端点に使うと表示とずれる
    // 見た目で武器を持つ右手のボーンと、調整済みの手元のローカルの方向から端点を求める
    // 値は手の骨の軸に合わせてあるため、ほかのモデルでは下のスキニングした頂点から求める方法を使う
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
        // 基準の姿勢では、見た目の剣は手から横向きに伸びている
        // キャラクターと一緒に回転するように、ワールドの方向ではなく手のローカルの横軸 (+X) を刃の方向にする
        // 0.18 は、見た目の剣の傾きに合わせて手のローカルの Y 方向へ少し傾ける量
        Vector3 bladeDirection = Vector3::TransformNormal(
            Vector3(1.0f, 0.18f, 0.0f), handWorld);
        if (bladeDirection.LengthSquared() <= 0.0001f)
            bladeDirection = Vector3(1.0f, 0.0f, 0.0f);
        else
            bladeDirection.Normalize();
        // 頂点の範囲の長さには鍔と柄尻が含まれ、手から伸びる刃の長さより長い
        // 右手の握りを線分の始点としたとき、長さの 45% で見た目の剣先へ届く
        worldLength *= 0.45f;
        base = Vector3::Transform(Vector3(0.0f, 0.0f, 0.0f), handWorld);
        tip = base + bladeDirection * worldLength;
        // このモデルでは手の関節が鍔より少し上にあるため、判定の箱の中心が見た目の刃の中心に来るように、両端を同じ量だけ移動する
        // 長さは変えず、中心の位置だけを補正する
        const Vector3 centerOffset =
            -bladeDirection * (worldLength * 0.08f) +
            Vector3(0.0f, -worldLength * 0.12f, 0.0f);
        base += centerOffset;
        tip += centerOffset;
        return true;
    }

    if (swordBoneIt == m_BoneDictionary.end())
        return false;

    //--------------------------------------------------------------
    // スキニングした頂点から求める方法。手の骨から求める方法を使わないモデル用
    //--------------------------------------------------------------
    // スキニングのシェーダーの変形を CPU で再現するが、柄と剣先の頂点は、変形前のメッシュで最も長い軸の両端から選ぶ
    // 剣のメッシュにはキャラクター側の余計なボーンのウェイトがあるため、変形後の頂点の主成分分析で軸を求めると、胴体の側へ外れた頂点を剣先と誤って判定する場合がある
    // 変形前のメッシュの両端の帯から選ぶことで、シェーダーで描画される頂点と同じ部分に攻撃の線分を置く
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
    // 端の帯の幅は、軸方向の長さの 8%
    const float endpointBand = std::max((axisMax - axisMin) * 0.08f, 0.001f);

    // ウェイトの合計が1に満たない頂点は、足りないぶんを変形前の位置で埋める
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

    // 両端のうち、剣を握る手の骨に近い方を握り、遠い方を剣先とする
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

//----------------------------------------------------------------------------
//! 剣のワールド行列と、攻撃判定に使う握りから剣先までの線分を、現在の骨の姿勢から求める
//----------------------------------------------------------------------------
void CAnimationMesh::UpdateSwordWorldTransform(const Matrix4x4& parentWorld)
{
    const bool drawProxy = m_swordUseGuaranteedProxy && m_swordProxyMesh;
    const bool drawFbx = !m_swordUseGuaranteedProxy && m_swordMesh;
    // 内蔵の剣は本体と一緒に描画されるため、攻撃判定の線分だけを求める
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
        // 前の更新の線分がない場合は、剣先の移動を 0 として扱う
        m_swordPreviousWorldTip = m_swordWorldSegmentValid ? m_swordWorldTip : nextTip;
        m_swordWorldBase = nextBase;
        m_swordWorldTip = nextTip;
        m_swordWorldSegmentValid = true;
        // 剣の位置の確認用に、最初の1回だけ握り・剣先・右手の位置をログへ出す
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
    // 簡易の剣は柄の底が原点で全長がほぼ1のため、中心を補正せず、拡大率で全長を m_swordProxyLength にする
    const Matrix4x4 centerCorrection = drawProxy
        ? Matrix4x4::Identity
        : Matrix4x4::CreateTranslation(-m_swordModelCenter);
    const Matrix4x4 sizeMatrix = drawProxy
        ? Matrix4x4::CreateScale(m_swordProxyLength)
        : Matrix4x4::CreateScale(m_swordScale);
    // 手の骨が見つからなかったときは、剣がどこにあるか分からなくならないように、親のワールド行列の原点へ置く
    const Vector3 placement = useBoneAttachment ? m_swordHandOffset : Vector3();
    const Matrix4x4 swordLocal = centerCorrection * sizeMatrix *
        Matrix4x4::CreateFromYawPitchRoll(
            rotationRadians.y, rotationRadians.x, rotationRadians.z) *
        Matrix4x4::CreateTranslation(
            placement.x, placement.y, placement.z);

    m_swordWorldMatrix = swordLocal * boneMatrix * parentWorld;
    const float halfLength = std::max(m_swordLocalHalfLength, 0.001f);
    const Vector3 localBase = m_swordUsesPlayerAsset
        // swordLocal では各頂点から m_swordModelCenter を先に引いているため、見た目の剣のメッシュと同じ座標になるように、ここで中心を足し戻す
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
    // 剣を手へ合わせる値の確認用に、最初の1回だけ手の位置と軸、剣の両端をログへ出す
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

//----------------------------------------------------------------------------
//! 本体のスキンメッシュと、骨に付けた別メッシュの剣を描画する
//----------------------------------------------------------------------------
void CAnimationMesh::Draw()
{
    m_StaticMeshRenderer.Draw();
    Matrix4x4 swordWorld{};
    // 剣はスキニングしないため、ボーンで変形しないシェーダーへ切り替えて描画し、描画後にワールド行列を本体のものへ戻す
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

//----------------------------------------------------------------------------
//! 骨に付けた別メッシュの剣を描画する状態なら、そのワールド行列を返す
//----------------------------------------------------------------------------
bool CAnimationMesh::GetAttachedSwordWorldMatrix(Matrix4x4& outWorld) const
{
    const bool drawProxy = m_swordUseGuaranteedProxy && m_swordProxyMesh;
    const bool drawFbx = !m_swordUseGuaranteedProxy && m_swordMesh;
    if (!m_swordEnabled || !m_swordWorldSegmentValid || (!drawProxy && !drawFbx))
        return false;
    outWorld = m_swordWorldMatrix;
    return true;
}

//----------------------------------------------------------------------------
//! 骨に付けた別メッシュの剣を、現在設定されているシェーダーとワールド行列で描画する
//----------------------------------------------------------------------------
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


//----------------------------------------------------------------------------
//! モデルファイルを読み込み、描画用のバッファも作成する
//----------------------------------------------------------------------------
void CAnimationMesh::Load(std::string filename, std::string texturedirectory)
{
    LoadWithoutRenderResources(std::move(filename), std::move(texturedirectory));
    InitRenderResources();
}

//----------------------------------------------------------------------------
//! 読み込みの後半。描画用のバッファとマテリアルを作成する。描画のデバイスコンテキストを使うため、メインスレッドで呼ぶ
//----------------------------------------------------------------------------
void CAnimationMesh::InitRenderResources()
{
    m_StaticMeshRenderer.Init(*this);
    if (m_hideEmbeddedShieldSubset)
    {
        // このモデルは書き出された装備の名前が入れ替わっており、Helmet という名前のサブセットが大きな盾の形、Shield が兜の外側になっている
        // 兜の関節のスケールを 0 にする方法では攻撃中に盾が再び表示されるため、描画のときに盾のサブセットだけを隠す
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

//----------------------------------------------------------------------------
//! Assimp の作業領域から、ボーン辞書・ボーン名の木・休止姿勢を受け取る
//----------------------------------------------------------------------------
void CAnimationMesh::TakeSkeletonFromAssimp()
{
    std::unordered_map<std::string, GM31::GE::myAssimp::BONE> assimp_BoneDictionary{};    // キーはボーン名

    assimp_BoneDictionary = GM31::GE::myAssimp::GetBoneDictionary();

    // Assimp の行列の型を DirectX の行列の型へ変換して受け取る。姿勢の行列は単位行列から始める
    for (auto& asimpbone : assimp_BoneDictionary) {
        BONE dxbone;

        dxbone.meshname = asimpbone.second.meshname;
        dxbone.armaturename = asimpbone.second.armaturename;
        dxbone.bonename = asimpbone.second.bonename;
        dxbone.idx = asimpbone.second.idx;

        dxbone.OffsetMatrix = utility::aiMtxToDxMtx(asimpbone.second.OffsetMatrix);
        dxbone.AnimationMatrix = Matrix4x4::Identity;
        dxbone.Matrix = Matrix4x4::Identity;

        dxbone.weights.clear();
        for (auto& asimpweight : asimpbone.second.weights)
        {
            WEIGHT dxweight;
            dxweight.bonename = asimpweight.bonename;
            dxweight.meshname = asimpweight.meshname;
            dxweight.vertexindex = asimpweight.vertexindex;
            dxweight.weight = asimpweight.weight;
            dxbone.weights.push_back(dxweight);
        }

        m_BoneDictionary[asimpbone.first] = dxbone;
    }                                                                   

    m_AssimpNodeNameTree = GM31::GE::myAssimp::GetBoneNameTree();
    for (const auto& [name, matrix] : GM31::GE::myAssimp::GetNodeLocalMatrices())
    {
        m_RestLocalMatrices[name] = utility::aiMtxToDxMtx(matrix);
    }
}

namespace
{
    //----------------------------------------------------------------------------
    //! モデルキャッシュに書き込む構造体の大きさの並び
    //! @return VERTEX_3D・MATERIAL・Matrix4x4 の大きさ (バイト)
    //! @detail どれかの大きさが変わった場合、古いキャッシュのファイルは使いません。
    //----------------------------------------------------------------------------
    std::vector<uint32_t> SkinnedMeshCacheLayout()
    {
        return {
            static_cast<uint32_t>(sizeof(VERTEX_3D)),
            static_cast<uint32_t>(sizeof(MATERIAL)),
            static_cast<uint32_t>(sizeof(Matrix4x4)) };
    }

    //----------------------------------------------------------------------------
    //! ノードの名前の木を、ノードの名前と子の数の組として深さ優先の順にキャッシュへ書き込む
    //! @param [in] writer 書き込み先のキャッシュ
    //! @param [in] node   書き込みを始めるノード
    //----------------------------------------------------------------------------
    void WriteNameTree(ModelCache::Writer& writer, const CTreeNode<std::string>& node)
    {
        writer.String(node.m_nodedata);
        writer.U32(static_cast<uint32_t>(node.m_children.size()));
        for (const auto& child : node.m_children)
            WriteNameTree(writer, *child);
    }

    //----------------------------------------------------------------------------
    //! WriteNameTree で書き込んだノードの名前の木を読み込む
    //! @param  [in]  reader 読み込み元のキャッシュ
    //! @param  [out] node   読み込んだ木を受け取るノード
    //! @param  [in]  depth  node の深さ。最上位は 0
    //! @retval true  読み込みに成功
    //! @retval false キャッシュが壊れている
    //----------------------------------------------------------------------------
    bool ReadNameTree(ModelCache::Reader& reader, CTreeNode<std::string>& node, int depth)
    {
        if (depth > 512)
            return false;    // 壊れたキャッシュのファイルで再帰が止まらなくなるのを防ぐ上限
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
}    // namespace

//----------------------------------------------------------------------------
//! ボーン辞書・ボーン名の木・休止姿勢を、モデルキャッシュの頂点などのデータの後ろへ書き込む
//----------------------------------------------------------------------------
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

//----------------------------------------------------------------------------
//! WriteSkeletonCache で書き込んだボーン辞書・ボーン名の木・休止姿勢を、モデルキャッシュから読み込む
//----------------------------------------------------------------------------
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

//----------------------------------------------------------------------------
//! 読み込みの前半。メッシュ・骨格・剣のデータを読み込む。描画のデバイスコンテキストを使わないため、メインスレッド以外のスレッドから呼べる
//----------------------------------------------------------------------------
void CAnimationMesh::LoadWithoutRenderResources(std::string filename, std::string texturedirectory)
{
    //--------------------------------------------------------------
    // メッシュと骨格の読み込み
    //--------------------------------------------------------------
    // Assimp の読み込みの作業領域はスレッド間で共有されるため、メインスレッド以外のスレッドの読み込みと重ならないように、取り出し終わるまで排他する
    std::lock_guard<std::recursive_mutex> assimpLock(GM31::GE::myAssimp::LoadMutex());
    m_BoneDictionary.clear();
    m_RestLocalMatrices.clear();
    m_RestGlobalMatrices.clear();

    // 有効なモデルキャッシュがあれば、頂点・テクスチャ・ボーン・休止姿勢を Assimp を通さずにキャッシュから読み込む
    // キャッシュがないか古い場合は Assimp で読み込み、次の読み込みで使えるようにキャッシュを保存する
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
            // スキンメッシュはボーンの変換を後から適用するため、Assimp でノードの変換を頂点へ適用しない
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


    //--------------------------------------------------------------
    // 休止姿勢とバインド姿勢の行列
    //--------------------------------------------------------------
    const std::string extension = std::filesystem::path(filename).extension().string();
    // 休止姿勢のモデル空間の行列は、どの形式でも作る
    // GetRestBoneModelHeight で腰の高さを求めるのに使い、行列がないと腰の高さが 0 になって、クリップの単位からゲームの単位への換算ができない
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
    // glTF の逆バインド行列は、PMX と FBX の読み込みとは規約が異なる
    // バインド姿勢を安定させるため、休止姿勢の階層から作り直す。最終的なボーンの行列は inverse(restGlobal) * currentGlobal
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

    //--------------------------------------------------------------
    // 手に持つ剣の準備
    //--------------------------------------------------------------
    // 描画用のバッファは描画のデバイスコンテキストを使うため、ここでは作成せず、InitRenderResources で作成する
    m_hideEmbeddedShieldSubset = filename.find("SwordShieldPack_Player") != std::string::npos;

    // 剣の長さの基準にする、モデルの高さ (Y 方向の頂点の範囲)。頂点がない場合は 100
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

    // 剣のモデルを読み込めない場合にも剣を振る動きを確認できるように、簡易の剣を必ず用意する。全長はモデルの高さの 75%
    m_swordProxyLength = playerExtent * 0.75f;
    m_swordProxyMesh = std::make_unique<CGuaranteedSwordMesh>();

    // Fallen Paladin の元の FBX には分離した剣が含まれるため、簡易の剣ではなく、抽出済みでテクスチャ付きの剣のモデルを使う
    const bool usesEmbeddedSword = filename.find("SwordShieldPack_Player") != std::string::npos;
    m_swordUsesPlayerAsset = filename.find("FallenPaladin_Player") != std::string::npos;
    if (usesEmbeddedSword)
    {
        // Sword and Shield Pack のモデルには、Sword_joint の下にスキニング済みの剣が含まれる
        // 分離した剣を重ねて読み込まず、キャラクターと一緒に描画される内蔵の剣の関節を攻撃判定にも使う
        m_swordEmbeddedInPlayerAsset = true;
        m_swordEnabled = false;
        m_swordUsesPlayerAsset = false;
        m_swordAssetPath = "embedded:mixamorig:Sword_joint";
        m_swordBoneName = "mixamorig:Sword_joint";
        m_embeddedSwordVertexIndices.clear();
        // メッシュ名に sword または weapon を含むサブセットの頂点を、内蔵の剣の頂点とする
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
        // Visual Studio からの実行と EXE のダブルクリックでは作業フォルダーが異なる場合があり、相対パスでは別のファイルを読み込むことがあるため、常に絶対パスを使う
        m_swordPresetPath = std::filesystem::absolute(swordPath).string() + ".attach.txt";
        m_swordMesh = std::make_unique<CStaticMesh>();
        // ノードの変換を頂点へ適用し、抽出した剣が抽出元のモデルでのローカルの位置に残らないようにする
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
            // 剣の全長をモデルの高さの 75% にする拡大率
            m_swordScale = playerExtent * 0.75f / swordLength;
            if (m_swordUsesPlayerAsset)
            {
                // 抽出した剣はプレイヤーのモデルと同じ単位の長さ (2.9) で作られているため、拡大しない
                // 攻撃判定の両端は、剣の頂点の範囲の中心から最も長い軸に沿って長さの半分ずつ離れた位置
                m_swordScale = 1.0f;
                m_swordLocalHalfLength = swordLength * 0.5f;
                // 元の剣のローカルの Z 軸は、待機の姿勢で前腕に対して斜めになっている
                // ローカルの Y 軸の回転を加え、胴体を横切らずに下向きに持つ角度 (度)
                m_swordRotationDegrees = Vector3(81.50f, -46.50f, 76.75f);
                // 剣の頂点の範囲の中心を引いた後の、柄と柄尻の部分の重心から測った握りの位置 (剣のローカル座標)
                m_swordGripLocalPoint = Vector3(-0.0484f, 0.0094f, 0.7171f);
                // 実際の表示に合わせて調整した、手の骨のローカル座標での剣の位置
                // 行ベクトルの変換にはモデルのノードの基底が含まれるため、位置の自動補正をもう一度適用すると剣が手から離れる
                // 今の手の姿勢では手のひらが刃の中心と重なるため、ローカルの Z 方向へ柄の側を寄せ、握りと鍔が手のひらに来るようにする
                m_swordHandOffset = Vector3(0.650f, -0.070f, 0.646f);
                m_swordUseGuaranteedProxy = false;
            }
        }
        // 剣を取り付けるボーンは、SwordBonePriority の優先度が最も高いボーン。優先度が 0 以下のボーンだけなら選ばない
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

//----------------------------------------------------------------------------
//! 親子関係をたどって、各ボーンのモデル空間の行列とボーンコンビネーション行列を更新する
//----------------------------------------------------------------------------
void CAnimationMesh::UpdateBoneMatrix(
    CTreeNode<std::string>* ptree,
    Matrix4x4 matrix)
{
    BONE* bone = &m_BoneDictionary[ptree->m_nodedata];

    Matrix4x4 bonecombination;

    // オフセット行列で頂点をボーンのローカル空間へ移してから、ボーンのローカル行列と親のモデル空間の行列を掛ける
    bonecombination = bone->OffsetMatrix * bone->AnimationMatrix * matrix;
    bone->Matrix = bonecombination;

    // このボーンのモデル空間の行列。子のボーンの親の行列として渡し、骨の位置の取得にも使う
    Matrix4x4 mybonemtx;
    mybonemtx = bone->AnimationMatrix * matrix;
    m_DebugBoneMatrices[ptree->m_nodedata] = mybonemtx;
    for (unsigned int n = 0; n < ptree->m_children.size(); n++)
    {
        UpdateBoneMatrix(ptree->m_children[n].get(), mybonemtx);
    }
}

//----------------------------------------------------------------------------
//! クリップのキーを補間して、ボーンごとのローカルの姿勢を取り出す
//----------------------------------------------------------------------------
void CAnimationMesh::BuildLocalPoseMap(
    const aiAnimation* animationdata,
    int& CurrentFrame,
    std::unordered_map<std::string, SRTQ>& localposemap,
    float frameFraction, bool loopAnimation)
{
    const aiAnimation* animation = animationdata;

    // 回転か位置のキーを持たないチャンネルのボーンは、姿勢に含めない
    for (unsigned int c = 0; c < animation->mNumChannels; c++)
    {
        aiNodeAnim* nodeAnim = animation->mChannels[c];

        if (!nodeAnim || nodeAnim->mNumRotationKeys == 0 || nodeAnim->mNumPositionKeys == 0)
            continue;
        // ループするクリップでは最後のキーの次を先頭のキーとし、ループしないクリップでは最後のキーで止める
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
        // 位置も回転と同じくキーの間を補間する
        // 現在のキーの値だけを使うと、腰 (根元のボーン) が動くクリップで腰の位置だけがキーごとに段階的に飛び、地面に着けた足が前後に揺れて滑って見える
        // 補間しても腰の動きの幅は変わらない
        const aiVector3D posA =
            nodeAnim->mPositionKeys[keyIndex(nodeAnim->mNumPositionKeys, 0)].mValue;
        const aiVector3D posB =
            nodeAnim->mPositionKeys[keyIndex(nodeAnim->mNumPositionKeys, 1)].mValue;
        const aiVector3D pos = posA + (posB - posA) * blend;

        // Assimp の型のスケール・回転・位置を、DirectX の型へ移す
        Vector3 s = { 1.0f,1.0f,1.0f };
        // 拡大のキーは SetUseAnimationScaleKeys で使うと指定したモデルだけで読み、ほかのモデルでは常に1倍にする
        if (m_useAnimationScaleKeys && nodeAnim->mNumScalingKeys > 0)
        {
            const aiVector3D scale =
                nodeAnim->mScalingKeys[keyIndex(nodeAnim->mNumScalingKeys, 0)].mValue;
            s = Vector3(scale.x, scale.y, scale.z);
        }
        Vector3 t = { pos.x,pos.y,pos.z };
        Quaternion r{};

        r.x = rot.x;
        r.y = rot.y;
        r.z = rot.z;
        r.w = rot.w;

        SRTQ srtq;
        srtq.scale = s;
        srtq.pos = t;
        srtq.rot = Vector3(0, 0, 0);
        srtq.quat = r;

        localposemap[nodeAnim->mNodeName.C_Str()] = srtq;
    }
}

//----------------------------------------------------------------------------
//! SetCurentAnimation で設定したクリップの姿勢をボーンへ適用し、定数バッファーへ書き込む行列を更新する
//----------------------------------------------------------------------------
void CAnimationMesh::Update(BoneCombMatrix& bonecombarray,int& CurrentFrame,
    float frameFraction, bool loopAnimation)
{
    m_DebugBoneMatrices.clear();
    aiAnimation* animation = m_CurrentAnimation;

    std::unordered_map<std::string, SRTQ> localpose;
    BuildLocalPoseMap(
        m_CurrentAnimation,
        CurrentFrame,
        localpose, frameFraction, loopAnimation);

    // クリップにキーがないボーンを休止姿勢にする
    // 書き換えずに残すと、たとえばドラゴンの歩きと待機のクリップにない back1 (後脚と尾の親) が、前に再生した攻撃のクリップの最後の姿勢のまま残る
    ResetBonesToRestPose(localpose);

    for (auto& pair : localpose) {
        const std::string& bonename = pair.first;
        SRTQ& srtq = pair.second;

        BONE* bone = &m_BoneDictionary[bonename];

        Matrix4x4 scalemtx = Matrix4x4::CreateScale(srtq.scale);
        Matrix4x4 rotmtx = Matrix4x4::CreateFromQuaternion(srtq.quat);
        Matrix4x4 transmtx = Matrix4x4::CreateTranslation(srtq.pos);

        // 行ベクトルの規約のため、スケール・回転・平行移動の順に掛ける
        bone->AnimationMatrix = scalemtx * rotmtx * transmtx;
    }
    m_LastSampledPose = std::move(localpose);

    UpdateBoneMatrix(&m_AssimpNodeNameTree, Matrix4x4::Identity);

    // HLSL 側の行列の並びに合わせ、転置して書き込む
    for (const auto& bone : m_BoneDictionary)
    {
        bonecombarray.ConstantBufferMemory.BoneCombMtx[bone.second.idx] = bone.second.Matrix.Transpose();
    }
}

//----------------------------------------------------------------------------
//! 2つのクリップの姿勢を混ぜてボーンへ適用する。スケールはつなぎ先のクリップの値を使う
//----------------------------------------------------------------------------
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

//----------------------------------------------------------------------------
//! つなぎ元をクリップのキーではなく、控えておいた姿勢 (GetLastSampledPose) で渡す UpdateBlendedRotationAnimation
//----------------------------------------------------------------------------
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

//----------------------------------------------------------------------------
//! つなぎ元とつなぎ先の姿勢を混ぜてボーンへ適用する。UpdateBlendedRotationAnimation の本体
//----------------------------------------------------------------------------
void CAnimationMesh::ApplyBlendedRotationPose(
    BoneCombMatrix& bonecombarray,
    const std::unordered_map<std::string, SRTQ>& fromPose,
    std::unordered_map<std::string, SRTQ>& toPose,
    float blendRate)
{
    const float rate = std::clamp(blendRate, 0.0f, 1.0f);
    std::unordered_map<std::string, SRTQ> blendedPose;
    blendedPose.reserve(std::max(fromPose.size(), toPose.size()));

    // つなぎ先にあるボーンを基準にする。スケールは補間せず、つなぎ先の値を使う
    // ボーンの位置 (親から見た位置) も回転と同じ割合で混ぜる。腰の高さと前後の位置はクリップのボーンの位置に入っているため、
    // 位置をつなぎ先の値にすると、腰の高さが違うクリップへつなぐときに、つなぎの最初のフレームで体ごと飛ぶ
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

    // どちらのクリップにもキーがないボーンは、Update と同じ理由で休止姿勢にする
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

    // つなぎ先にキーがないボーンは、つなぎ元の姿勢から休止姿勢へ混ぜる
    // つなぎ元の姿勢のまま残すと、攻撃から歩きへつないだときに攻撃のクリップの back1 の姿勢が残り続ける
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
    // つなぎの途中で次のつなぎを始めるときのつなぎ元として、混ぜた姿勢を控える
    m_LastSampledPose = std::move(blendedPose);
}

//----------------------------------------------------------------------------
//! 現在のボーンの行列でスキニングした頂点の、ローカルの Z の最大値を返す
//----------------------------------------------------------------------------
float CAnimationMesh::GetAnimatedLocalMaxZ() const
{
    // 追加のピッチがなければ、最下点はローカルの Z の最大値と一致する
    return -GetAnimatedLowestLocalHeight(0.0f);
}

//----------------------------------------------------------------------------
//! X 軸まわりに 90度 + extraPitchRadians 回転させたときの、スキニングした頂点のワールドの Y の最小値を返す
//----------------------------------------------------------------------------
float CAnimationMesh::GetAnimatedLowestLocalHeight(float extraPitchRadians) const
{
    // 行ベクトルの規約で X 軸まわりに θ 回転すると、ワールドの Y は y*cosθ - z*sinθ になる
    // θ = 90度 のときは -z となり、Z が最大の頂点が最下点になる
    // θ = 90度 + p のときは cosθ = -sin(p)、sinθ = cos(p) のため、高さは -y*sin(p) - z*cos(p)
    return GetAnimatedLowestAlong(
        Vector3(0.0f, -std::sin(extraPitchRadians), -std::cos(extraPitchRadians)));
}

//----------------------------------------------------------------------------
//! 現在のボーンの行列でスキニングした頂点の、ローカルの Y の最小値を返す
//----------------------------------------------------------------------------
float CAnimationMesh::GetAnimatedLocalMinY() const
{
    return GetAnimatedLowestAlong(Vector3(0.0f, 1.0f, 0.0f));
}

//----------------------------------------------------------------------------
//! 現在のボーンの行列でスキニングした頂点の、upAxis 方向の成分の最小値を返す
//----------------------------------------------------------------------------
float CAnimationMesh::GetAnimatedLowestAlong(const Vector3& upAxis) const
{
    if (m_vertices.empty())
        return 0.0f;

    // 必要なのは upAxis 方向の高さの1つだけのため、頂点を行列で全成分まで変形しない
    // 行ベクトルの規約で p' = (x, y, z, 1) * M のとき、p'・up = x*(1行目・up) + y*(2行目・up) + z*(3行目・up) + (4行目・up)
    // ボーンごとにこの4つの係数を先に求めておけば、頂点ごとの計算は掛け算と足し算だけで済む
    struct BoneHeight
    {
        float x = 0.0f;        // 1行目と upAxis の内積
        float y = 0.0f;        // 2行目と upAxis の内積
        float z = 0.0f;        // 3行目と upAxis の内積
        float w = 0.0f;        // 4行目 (平行移動) と upAxis の内積
        bool valid = false;    // m_BoneDictionary に、この番号のボーンがある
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
    // 頂点が多いモデルは等間隔に間引いて調べる。足の指のように地面に着く部分は頂点が密なため、間引いても最下点の近くの頂点が残る
    const size_t stride = m_groundingSampleBudget > 0
        ? std::max<size_t>(1, m_vertices.size() / m_groundingSampleBudget)
        : 1;
    for (size_t vertexIndex = 0; vertexIndex < m_vertices.size(); vertexIndex += stride)
    {
        // 剣の頂点は体の最下点に含めない。含めると、倒れたときに床を向いた剣先が床の高さに合わせられ、体ごと浮く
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
            // スキニングのシェーダーと同じく、4つのウェイトの合計が1に満たない残りは変形前の位置で埋める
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
            // どの部位が最も低いかをログで調べるため、ウェイトが最も大きいボーンの番号を控える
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

//----------------------------------------------------------------------------
//! 直前に求めた最も低い頂点に、最も大きいウェイトで付いているボーンの名前を返す
//----------------------------------------------------------------------------
std::string CAnimationMesh::GetLastLowestBoneName() const
{
    for (const auto& [name, bone] : m_BoneDictionary)
    {
        if (bone.idx == m_lastLowestBoneIndex)
            return name;
    }
    return {};
}

//----------------------------------------------------------------------------
//! 1本のクリップを、指定したボーンだけへ適用する
//----------------------------------------------------------------------------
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
        // FBX の書き出しでは、ボーンごとのキーの数が一致しないことがある
        // 剣のモーションでは前腕のキーが胴体より多く、同じキーの番号を使うと腕が動いている間に胴体だけ先にループするため、
        // クリップの中の正規化時間で、全チャンネルを同じ時刻の位置から取り出す
        unsigned int maxRotationKeys = 0;
        for (unsigned int c = 0; c < animationdata->mNumChannels; ++c)
            maxRotationKeys = std::max(
                maxRotationKeys,
                animationdata->mChannels[c]->mNumRotationKeys);
        const unsigned int sampledFrame = maxRotationKeys > 0 && loopAnimation
            ? static_cast<unsigned int>(std::max(currentFrame, 0)) % maxRotationKeys
            : static_cast<unsigned int>(std::max(currentFrame, 0));
        // キーの番号の小数部を足してから正規化時間を求め、キーとキーの間の時刻を下の slerp の補間で使えるようにする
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

            // キーの間を slerp で補間する
            // 元のデータのキーは約 30fps のため、最も近いキーへ丸めると 60Hz 以上の描画では姿勢が段階的に切り替わって見える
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
                // aiQuaternion::Interpolate は最短経路の slerp で、q と -q の符号の違いも内部で扱われる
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

            // 平行移動はモデルの休止姿勢の値を使う
            // ワールドの移動はゲーム側で管理しているため、クリップのルートの移動を取り込むと二重に移動する
            const auto rest = m_RestLocalMatrices.find(boneName);
            if (rest != m_RestLocalMatrices.end())
        {
                Vector3 restPosition(rest->second._41,
                    rest->second._42, rest->second._43);

                // translationBone (腰など) に指定したボーンは、クリップから平行移動だけを取り込む
                // 腰の回転はキャラクターの向きそのもので、クリップの基準姿勢とモデルの休止姿勢が一致しないため、
                // 回転まで取り込むと体全体が傾き、寝転んだような姿勢になる。必要なのは沈み込みだけのため、回転は休止姿勢のまま
                // 平行移動も絶対座標ではなく、クリップの先頭からの相対的な変化量にする。絶対座標を入れるとワールドの移動と二重になる
                // この沈み込みがないと、腰が下がる前提で作られた脚の角度だけが適用され、脚が横へ開いて座り込んだ姿勢になる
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

                    // 上下方向の変化だけを使う。前後左右の移動はゲーム側で管理しているため、取り込むと足が滑ったり、その場でずれたりする
                    // クリップとモデルでは長さの単位が違う場合がある (FBX は cm 単位のことが多い)。変化量をそのまま足すと大きすぎて地面へ埋まるため、
                    // クリップの中での腰の高さに対する割合へ直してから、モデルの腰の高さへ掛けて、単位に依存しない値にする
                    const float clipHipHeight = std::abs(origin.y);
                    if (clipHipHeight > 0.0001f)
                    {
                        const float sinkRatio = (sampled.y - origin.y) / clipHipHeight;
                        // 元のデータに極端な値が入っていても姿勢が崩れないように、沈み込みは腰の高さの ±12% までに制限する
                        const float clampedRatio = std::clamp(sinkRatio, -0.12f, 0.12f);
                        restPosition.y += restPosition.y * clampedRatio;
                    }
                }

                if (translationOnlyBone)
                {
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

//----------------------------------------------------------------------------
//! 指定したボーンだけをクリップで動かし、ほかのボーンには手続きの回転を休止姿勢へ加えた姿勢を適用する
//----------------------------------------------------------------------------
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

    // 全ボーンをモデルの休止姿勢から始め、animatedBoneNames のボーンだけをクリップの姿勢へ置き換える
    for (auto& [name, bone] : m_BoneDictionary)
    {
        const auto rest = m_RestLocalMatrices.find(name);
        bone.AnimationMatrix = rest != m_RestLocalMatrices.end()
            ? rest->second
            : Matrix4x4::Identity;
    }

    ApplyAnimationToBones(
        animationdata, CurrentFrame, frameFraction, animatedBoneNames, loopAnimation);

    // 手続きの回転は、クリップで動かさないボーンだけへ適用する
    // タイトル画面の姿勢では、歩きのクリップの手のキーで、剣を握る手と契約書を持つ手の姿勢が変わらないようにする
    for (const auto& [boneName, localPose] : manualLocalRotations)
    {
        if (isAnimatedBone(boneName))
            continue;
        auto boneIt = m_BoneDictionary.find(boneName);
        auto rest = m_RestLocalMatrices.find(boneName);
        if (boneIt != m_BoneDictionary.end() && rest != m_RestLocalMatrices.end())
            boneIt->second.AnimationMatrix = localPose * rest->second;
    }

    // animatedBoneNames のボーンだけを、前の姿勢から補間する
    // 全身をまとめて混ぜずに対象を限定することで、下半身の接地とルートの移動を別のレイヤーの姿勢のまま保てる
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

//----------------------------------------------------------------------------
//! 2つのクリップをボーンごとに使い分けて合成する。下半身と上半身のレイヤー分け
//----------------------------------------------------------------------------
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

    // どちらのクリップにも含まれないボーンを休止姿勢にするため、全ボーンを休止姿勢から始める
    for (auto& [name, bone] : m_BoneDictionary)
    {
        const auto rest = m_RestLocalMatrices.find(name);
        bone.AnimationMatrix = rest != m_RestLocalMatrices.end()
            ? rest->second
            : Matrix4x4::Identity;
    }

    // 下半身 (ベース) を先に適用し、その上へ上半身 (オーバーレイ) を重ねる
    // 同じボーンが両方の一覧にある場合は、後から書き込むオーバーレイの姿勢になる
    ApplyAnimationToBones(
        baseAnimation, baseFrame, baseFrameFraction, baseBones, loopBaseAnimation,
        baseTranslationBone);
    ApplyAnimationToBones(
        overlayAnimation, overlayFrame, overlayFrameFraction, overlayBones,
        loopOverlayAnimation);

    // どちらのクリップにも含まれないボーンだけ、手続きの回転を休止姿勢へ加えた姿勢で上書きする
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

    // 攻撃の開始時は、下半身の移動を保ったまま、上半身だけを直前の移動の姿勢から攻撃の姿勢へ補間する
    // 全身を混ぜると歩きの側の足まで攻撃のクリップの姿勢へ近づき接地が崩れるため、overlayBones に限定する
    if (overlayBlendFromPose != nullptr && !overlayBlendFromPose->empty())
    {
        const float rate = std::clamp(overlayBlendRate, 0.0f, 1.0f);
        for (const std::string& boneName : overlayBones)
        {
            const auto fromIt = overlayBlendFromPose->find(boneName);
            auto boneIt = m_BoneDictionary.find(boneName);
            if (fromIt == overlayBlendFromPose->end() || boneIt == m_BoneDictionary.end())
                continue;

            // 攻撃のクリップがスケールのキーを持たなくても、補間元のバインド姿勢に含まれるスケールを保ったまま補間する
            // 回転と移動だけで組み立て直すと、攻撃の開始時にプレイヤーが拡大して見えることがある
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
    //----------------------------------------------------------------------------
    //! 行ベクトルの規約で、点 p を中心に rot だけ回転させる行列を返す
    //! @param  [in] p   回転の中心
    //! @param  [in] rot 平行移動を含まない回転の行列
    //! @return p への平行移動、回転、p から戻す平行移動を順に掛けた行列
    //----------------------------------------------------------------------------
    Matrix4x4 RotateAboutPoint(const Vector3& p, const Matrix4x4& rot)
    {
        return Matrix4x4::CreateTranslation(-p) * rot * Matrix4x4::CreateTranslation(p);
    }

    //----------------------------------------------------------------------------
    //! 行ベクトルの規約の行列から、平行移動の成分 (4行目) を取り出す
    //----------------------------------------------------------------------------
    Vector3 MatrixPosition(const Matrix4x4& m)
    {
        return Vector3(m._41, m._42, m._43);
    }

    //----------------------------------------------------------------------------
    //! 浮動小数点の誤差で -1〜1 を少し超えた値でも NaN にならないように、範囲へ制限してから acos を求める
    //----------------------------------------------------------------------------
    float SafeAcos(float value)
    {
        return std::acos(std::clamp(value, -1.0f, 1.0f));
    }

    //----------------------------------------------------------------------------
    //! 目標までの距離を、脚を伸ばしきる長さの手前から滑らかに抑える
    //! @param  [in] distance  目標までの距離
    //! @param  [in] maxLength 抑えた距離の上限
    //! @param  [in] softening maxLength の手前で抑え始める幅
    //! @return maxLength - softening までは distance のまま、それを超えると maxLength へ指数関数で近づく距離
    //! @detail 上限で急に切ると、遠い目標のときに膝が急に伸びきり、棒のような脚になります。
    //----------------------------------------------------------------------------
    float SoftClampDistance(float distance, float maxLength, float softening)
    {
        const float soft = std::max(softening, 0.0001f);
        const float threshold = std::max(maxLength - soft, 0.0f);
        if (distance <= threshold)
            return distance;
        const float over = distance - threshold;
        return threshold + soft * (1.0f - std::exp(-over / soft));
    }
}    // namespace

//----------------------------------------------------------------------------
//! 今の姿勢での骨のモデル空間の位置を返す
//----------------------------------------------------------------------------
bool CAnimationMesh::GetBoneModelPosition(const std::string& boneName, Vector3& outPosition) const
{
    const auto found = m_DebugBoneMatrices.find(boneName);
    if (found == m_DebugBoneMatrices.end())
        return false;
    outPosition = MatrixPosition(found->second);
    return true;
}

//----------------------------------------------------------------------------
//! 今適用しているボーンのローカル行列を返す
//----------------------------------------------------------------------------
bool CAnimationMesh::GetBoneLocalMatrix(const std::string& boneName, Matrix4x4& outMatrix) const
{
    const auto found = m_BoneDictionary.find(boneName);
    if (found == m_BoneDictionary.end())
        return false;
    outMatrix = found->second.AnimationMatrix;
    return true;
}

//----------------------------------------------------------------------------
//! 再生中のクリップの姿勢へ、骨ごとの回転を加える
//----------------------------------------------------------------------------
bool CAnimationMesh::AddBoneLocalRotations(
    const std::unordered_map<std::string, Matrix4x4>& localRotations)
{
    // クリップの適用でこの骨の行列が書き換えられたかを、行列のバイト列が完全に一致するかで判定する
    const auto sameMatrix = [](const Matrix4x4& a, const Matrix4x4& b)
    {
        return std::memcmp(&a, &b, sizeof(Matrix4x4)) == 0;
    };

    bool changed = false;
    //---- 前の呼び出しで加えたぶんの取り消し ----
    // クリップにキーがない骨や、UpdateManualPose のような更新では、前のフレームの姿勢 (前に加えた結果) が残っている
    // そこへさらに加えると回転が積み重なって骨が折れ曲がるため、先に加える前の行列へ戻す
    // クリップの適用で行列が書き換えられていれば、その姿勢が正しいため取り消さない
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

    //---- このフレームの分の加算 ----
    for (const auto& [boneName, rotation] : localRotations)
    {
        auto bone = m_BoneDictionary.find(boneName);
        if (bone == m_BoneDictionary.end())
            continue;
        LayeredBoneRotation layer;
        layer.beforeLayer = bone->second.AnimationMatrix;
        // 行ベクトルの規約では、先に回転を掛けてからクリップのローカルの変換を掛けると、骨の根元を中心に回る
        bone->second.AnimationMatrix = rotation * layer.beforeLayer;
        layer.afterLayer = bone->second.AnimationMatrix;
        m_LayeredBoneRotations.emplace(boneName, layer);
        changed = true;
    }
    return changed;
}

//----------------------------------------------------------------------------
//! IK や回転の加算で書き換えたローカル行列を、親子関係と定数バッファーへ書き込む行列へ反映する
//----------------------------------------------------------------------------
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

namespace
{
    //----------------------------------------------------------------------------
    //! 左右の対になる骨の名前を返す
    //! @param  [in] name 骨の名前
    //! @return 末尾の _L を _R へ、_R を _L へ置き換えた名前。末尾がどちらでもなければ空の文字列
    //----------------------------------------------------------------------------
    std::string MirrorBoneName(const std::string& name)
    {
        if (name.size() < 2 || name[name.size() - 2] != '_')
            return std::string();
        const char side = name.back();
        if (side != 'L' && side != 'R')
            return std::string();
        std::string mirrored = name;
        mirrored.back() = side == 'L' ? 'R' : 'L';
        return mirrored;
    }
}    // namespace

//----------------------------------------------------------------------------
//! 名前の末尾が _L と _R の骨が1組以上あり、MirrorCurrentPose で姿勢を左右反転できるなら true を返す
//----------------------------------------------------------------------------
bool CAnimationMesh::CanMirrorPose() const
{
    for (const auto& [name, bone] : m_BoneDictionary)
    {
        (void)bone;
        const std::string counterpart = MirrorBoneName(name);
        if (!counterpart.empty() && m_BoneDictionary.count(counterpart) > 0)
            return true;
    }
    return false;
}

//----------------------------------------------------------------------------
//! 直前に当てたクリップの姿勢を、体の中心を通る面で左右反転する
//----------------------------------------------------------------------------
bool CAnimationMesh::MirrorCurrentPose(BoneCombMatrix& bonecombarray)
{
    if (m_LastSampledPose.empty())
        return false;

    //--------------------------------------------------------------
    // 反転の基準になる休止姿勢と、反転前の姿勢をモデル空間で求める
    //--------------------------------------------------------------
    // 骨格の範囲は ResetBonesToRestPose と同じく、クリップにキーのある骨が木を上からたどって最初に出てきた所から下とする
    // 骨格より上の節点は休止姿勢へ戻さずに今の行列のまま描画に使われるため、基準の休止姿勢でも今の行列を使う
    // m_RestGlobalMatrices は骨格より上の節点も休止姿勢で掛けているため、描画に使う空間と一致しない
    std::unordered_map<std::string, Matrix4x4> restGlobals;
    std::unordered_map<std::string, Matrix4x4> poseGlobals;
    std::unordered_map<std::string, std::string> parentNames;
    std::vector<std::string> skeletonOrder;    // 親が子より先に並ぶ順。反転後のローカル行列を求めるときに親の結果を先に使う
    const auto walk = [&](auto&& self, const CTreeNode<std::string>* node, const Matrix4x4& parentRest,
        const Matrix4x4& parentPose, const std::string& parentName, bool inSkeleton) -> void
    {
        const std::string& name = node->m_nodedata;
        const bool skeleton = inSkeleton || m_LastSampledPose.count(name) > 0;
        const auto bone = m_BoneDictionary.find(name);
        const Matrix4x4 poseLocal = bone != m_BoneDictionary.end() ? bone->second.AnimationMatrix : Matrix4x4::Identity;
        const Matrix4x4 restLocal = skeleton ? GetRestLocalMatrix(name) : poseLocal;
        const Matrix4x4 restGlobal = restLocal * parentRest;
        const Matrix4x4 poseGlobal = poseLocal * parentPose;
        restGlobals[name] = restGlobal;
        poseGlobals[name] = poseGlobal;
        parentNames[name] = parentName;
        if (skeleton && bone != m_BoneDictionary.end())
            skeletonOrder.push_back(name);
        for (const auto& child : node->m_children)
            self(self, child.get(), restGlobal, poseGlobal, name, skeleton);
    };
    walk(walk, &m_AssimpNodeNameTree, Matrix4x4::Identity, Matrix4x4::Identity, std::string(), false);

    //--------------------------------------------------------------
    // 体の中心を通る面を、左右の骨の組の休止姿勢の位置から求める
    //--------------------------------------------------------------
    // モデルごとに左右の軸の向きと中心の位置が違うため、軸を決め打ちにしない
    // 左右の骨の組ごとに、右から左へ向かう差を足し合わせて面の法線にし、組の中点を法線へ射影した平均を面の位置にする
    const std::unordered_set<std::string> skeletonNames(skeletonOrder.begin(), skeletonOrder.end());
    Vector3 normalSum(0.0f, 0.0f, 0.0f);
    std::vector<std::pair<Vector3, Vector3>> pairPositions;
    for (const std::string& name : skeletonOrder)
    {
        if (name.empty() || name.back() != 'L')
            continue;
        const std::string counterpart = MirrorBoneName(name);
        if (counterpart.empty() || skeletonNames.count(counterpart) == 0)
            continue;
        const Vector3 left = MatrixPosition(restGlobals[name]);
        const Vector3 right = MatrixPosition(restGlobals[counterpart]);
        normalSum += left - right;
        pairPositions.emplace_back(left, right);
    }
    // 中心線上に並ぶ骨の組では差の長さがほぼ 0 になる。全ての組でそうなら面の向きが決まらないため反転しない
    if (pairPositions.empty() || normalSum.LengthSquared() < 1.0e-8f)
        return false;
    Vector3 normal = normalSum;
    normal.Normalize();
    float planeOffset = 0.0f;    // 原点から面までの、法線方向の符号付きの距離（モデルの単位）
    for (const auto& [left, right] : pairPositions)
        planeOffset += ((left + right) * 0.5f).Dot(normal);
    planeOffset /= static_cast<float>(pairPositions.size());

    // 行ベクトル規約の鏡映行列。点 p を p - 2 (p・n - d) n へ移す。2回掛けると単位行列に戻る
    Matrix4x4 reflect = Matrix4x4::Identity;
    reflect._11 = 1.0f - 2.0f * normal.x * normal.x;
    reflect._12 = -2.0f * normal.x * normal.y;
    reflect._13 = -2.0f * normal.x * normal.z;
    reflect._21 = reflect._12;
    reflect._22 = 1.0f - 2.0f * normal.y * normal.y;
    reflect._23 = -2.0f * normal.y * normal.z;
    reflect._31 = reflect._13;
    reflect._32 = reflect._23;
    reflect._33 = 1.0f - 2.0f * normal.z * normal.z;
    reflect._41 = 2.0f * planeOffset * normal.x;
    reflect._42 = 2.0f * planeOffset * normal.y;
    reflect._43 = 2.0f * planeOffset * normal.z;

    //--------------------------------------------------------------
    // 対になる骨の休止姿勢からの変化を鏡映して、自分の骨へ移す
    //--------------------------------------------------------------
    // 骨 c の休止姿勢からの変化は、モデル空間の変換 Inverse(Rest_c) * Pose_c で表される
    // これを鏡映行列で挟むと反対側の骨を鏡に映した動きになるため、骨 b の休止姿勢へ掛けて反転後の姿勢にする
    // 左右の骨で軸の取り方が違っても、休止姿勢を基準にした変化で移すため、軸の違いは打ち消される
    // 鏡映行列を両側から掛けるため行列式は正のまま残り、ローカル行列は回転と拡大と平行移動へ分解できる
    std::unordered_map<std::string, Matrix4x4> mirroredGlobals;
    mirroredGlobals.reserve(skeletonOrder.size());
    for (const std::string& name : skeletonOrder)
    {
        std::string counterpart = MirrorBoneName(name);
        if (counterpart.empty() || skeletonNames.count(counterpart) == 0)
            counterpart = name;
        const Matrix4x4 change = restGlobals[counterpart].Invert() * poseGlobals[counterpart];
        mirroredGlobals[name] = restGlobals[name] * reflect * change * reflect;
    }

    // 骨格より上の親は反転しないため、今の行列を親として使う
    for (const std::string& name : skeletonOrder)
    {
        const std::string& parentName = parentNames[name];
        Matrix4x4 parentGlobal = Matrix4x4::Identity;
        const auto mirroredParent = mirroredGlobals.find(parentName);
        if (mirroredParent != mirroredGlobals.end())
            parentGlobal = mirroredParent->second;
        else if (!parentName.empty())
            parentGlobal = poseGlobals[parentName];
        m_BoneDictionary[name].AnimationMatrix = mirroredGlobals[name] * parentGlobal.Invert();
    }

    // 次のつなぎの開始の姿勢が反転前のままだと、つなぎの最初の1フレームで右の前脚の姿勢へ戻るため、控えの姿勢も書き換える
    for (auto& [name, srtq] : m_LastSampledPose)
    {
        const auto bone = m_BoneDictionary.find(name);
        if (bone == m_BoneDictionary.end() || skeletonNames.count(name) == 0)
            continue;
        Matrix4x4 local = bone->second.AnimationMatrix;
        Vector3 scale;
        Quaternion rotation;
        Vector3 translation;
        if (!local.Decompose(scale, rotation, translation))
            continue;
        srtq.scale = scale;
        srtq.quat = rotation;
        srtq.pos = translation;
    }

    RefreshBoneMatrices(bonecombarray);
    return true;
}

//----------------------------------------------------------------------------
//! 布として揺らす部分の頂点を、付け根の骨から下へ並べた関節の行列へ付け替える
//----------------------------------------------------------------------------
bool CAnimationMesh::SetupCloth(const ClothSetup& setup)
{
    m_clothJoints.clear();
    const auto anchorIt = m_BoneDictionary.find(setup.anchorBone);
    const auto restIt = m_RestGlobalMatrices.find(setup.anchorBone);
    if (anchorIt == m_BoneDictionary.end() || restIt == m_RestGlobalMatrices.end() || setup.jointCount < 1)
        return false;

    // 頂点の座標はメッシュの空間のため、付け根の骨のオフセット行列と休止姿勢の行列で、休止姿勢のモデル空間へ移して高さを比べる
    m_clothAnchorBone = setup.anchorBone;
    m_clothRestMatrix = anchorIt->second.OffsetMatrix * restIt->second;
    m_clothRestInverse = m_clothRestMatrix.Invert();

    std::vector<int> keepIndices;
    int nextIndex = 0;
    for (const auto& [name, bone] : m_BoneDictionary)
    {
        nextIndex = std::max(nextIndex, bone.idx + 1);
        if (std::find(setup.keepBones.begin(), setup.keepBones.end(), name) != setup.keepBones.end())
            keepIndices.push_back(bone.idx);
    }
    const int jointCount = setup.jointCount;
    if (nextIndex + jointCount > MAX_BONE)
        return false;

    // 揺らす頂点と、その休止姿勢での位置を集める
    std::vector<uint32_t> targets;
    std::vector<Vector3> restPositions;
    float bottomHeight = setup.topHeight;
    for (const SUBSET& subset : GetSubsets())
    {
        if (subset.MeshName != setup.meshName)
            continue;
        for (uint32_t index = subset.VertexBase; index < subset.VertexBase + subset.VertexNum && index < m_vertices.size(); ++index)
        {
            const VERTEX_3D& vertex = m_vertices[index];
            bool kept = false;
            for (int slot = 0; slot < 4; ++slot)
            {
                if (vertex.BoneWeight[slot] > 0.0f &&
                    std::find(keepIndices.begin(), keepIndices.end(), vertex.BoneIndex[slot]) != keepIndices.end())
                    kept = true;
            }
            const Vector3 rest = Vector3::Transform(vertex.Position, m_clothRestMatrix);
            if (kept || rest.y >= setup.topHeight)
                continue;
            targets.push_back(index);
            restPositions.push_back(rest);
            bottomHeight = std::min(bottomHeight, rest.y);
        }
    }
    const float length = setup.topHeight - bottomHeight;
    if (targets.empty() || length <= 0.0f)
        return false;

    // 関節は揺れ始める高さから下の端までを等しく分けた高さに置く。前後と左右の位置は、その高さの頂点の平均で、布の面の中に置く
    Vector3 average(0.0f, 0.0f, 0.0f);
    for (const Vector3& rest : restPositions)
        average += rest / static_cast<float>(restPositions.size());
    m_clothJoints.resize(static_cast<size_t>(jointCount));
    for (int joint = 0; joint < jointCount; ++joint)
    {
        const float height = setup.topHeight - length * static_cast<float>(joint) / static_cast<float>(jointCount);
        Vector3 sum(0.0f, 0.0f, 0.0f);
        int count = 0;
        for (const Vector3& rest : restPositions)
        {
            if (std::fabs(rest.y - height) <= length * 0.5f / static_cast<float>(jointCount))
            {
                sum += rest;
                ++count;
            }
        }
        const Vector3 center = count > 0 ? sum / static_cast<float>(count) : average;
        m_clothJoints[joint].pivot = Vector3(center.x, height, center.z);
        m_clothJoints[joint].boneIndex = nextIndex + joint;
    }

    // 頂点の重みを付け替える。関節 j の行列は、付け根から関節 j までの曲げをすべて含む
    // 揺れ始める高さから1つ目の関節の区間までは、元の骨の重みから関節の重みへ少しずつ移す
    for (size_t target = 0; target < targets.size(); ++target)
    {
        VERTEX_3D& vertex = m_vertices[targets[target]];
        const float along = std::clamp((setup.topHeight - restPositions[target].y) / length, 0.0f, 1.0f) * static_cast<float>(jointCount);
        if (along < 1.0f)
        {
            // 重みの最も小さい枠を空け、残りの3本の重みを (1 - along) に縮めて、空けた枠へ1つ目の関節を入れる
            int smallest = 0;
            for (int slot = 1; slot < 4; ++slot)
            {
                if (vertex.BoneWeight[slot] < vertex.BoneWeight[smallest])
                    smallest = slot;
            }
            vertex.BoneWeight[smallest] = 0.0f;
            float kept = 0.0f;
            for (int slot = 0; slot < 4; ++slot)
                kept += vertex.BoneWeight[slot];
            for (int slot = 0; slot < 4; ++slot)
                vertex.BoneWeight[slot] = kept > 0.0f ? vertex.BoneWeight[slot] / kept * (1.0f - along) : 0.0f;
            vertex.BoneIndex[smallest] = m_clothJoints[0].boneIndex;
            vertex.BoneWeight[smallest] = kept > 0.0f ? along : 1.0f;
            continue;
        }
        const int upper = std::min(static_cast<int>(along), jointCount) - 1;
        const int lower = std::min(upper + 1, jointCount - 1);
        const float blend = along - std::floor(along);
        vertex.BoneIndex[0] = m_clothJoints[upper].boneIndex;
        vertex.BoneWeight[0] = 1.0f - blend;
        vertex.BoneIndex[1] = m_clothJoints[lower].boneIndex;
        vertex.BoneWeight[1] = blend;
        for (int slot = 2; slot < 4; ++slot)
        {
            vertex.BoneIndex[slot] = 0;
            vertex.BoneWeight[slot] = 0.0f;
        }
    }
    return true;
}

//----------------------------------------------------------------------------
//! 布の関節の角度を決める
//----------------------------------------------------------------------------
void CAnimationMesh::SetClothJointAngles(int joint, float lift, float sway)
{
    if (joint < 0 || joint >= GetClothJointCount())
        return;
    m_clothJoints[joint].lift = lift;
    m_clothJoints[joint].sway = sway;
}

//----------------------------------------------------------------------------
//! 布の関節の行列を、定数バッファーへ書き込む行列の配列へ書き込む
//----------------------------------------------------------------------------
void CAnimationMesh::WriteClothMatrices(BoneCombMatrix& bonecombarray) const
{
    const auto anchorIt = m_BoneDictionary.find(m_clothAnchorBone);
    if (m_clothJoints.empty() || anchorIt == m_BoneDictionary.end())
        return;
    // 頂点を休止姿勢のモデル空間へ移し、関節で折り曲げてから、付け根の骨の休止姿勢からの動きを加える
    const Matrix4x4 followAnchor = m_clothRestInverse * anchorIt->second.Matrix;
    Matrix4x4 bend = Matrix4x4::Identity;
    for (const ClothJoint& joint : m_clothJoints)
    {
        // モデルは -Z を向いているため、後ろへ持ち上げるのは X 軸まわりの負の回転
        // 行ベクトルの規約のため、下の関節の曲げを先に掛け、上の関節で動いた後の位置で曲げる
        const Matrix4x4 hinge = Matrix4x4::CreateTranslation(-joint.pivot) *
            Matrix4x4::CreateRotationX(-joint.lift) * Matrix4x4::CreateRotationZ(joint.sway) *
            Matrix4x4::CreateTranslation(joint.pivot);
        bend = hinge * bend;
        if (joint.boneIndex >= 0 && joint.boneIndex < MAX_BONE)
            bonecombarray.ConstantBufferMemory.BoneCombMtx[joint.boneIndex] = (m_clothRestMatrix * bend * followAnchor).Transpose();
    }
}

//----------------------------------------------------------------------------
//! つま先を目標の位置へ動かす、脚の2ボーンの IK
//----------------------------------------------------------------------------
bool CAnimationMesh::SolveLegIK(
    const LegIKChain& chain,
    const Vector3& targetToeModelPosition,
    float maxExtensionRatio,
    float softening,
    const Matrix4x4* footModelOrientation,
    const Vector3* bendModelDirection)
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

    // a は股、b は膝、c は足首の位置。t は足首の目標の位置
    // 足の向きを元の姿勢のまま残すため、つま先ではなく足首を目標にする。つま先を目標にして解いてから足の向きを戻すと、そのぶんつま先が目標からずれる
    // 足首の目標は、つま先の目標に、足を置く向きでの足首とつま先の差を足した位置
    const Vector3 a = MatrixPosition(upperGlobal);
    const Vector3 b = MatrixPosition(lowerGlobal);
    const Vector3 c = MatrixPosition(footGlobal);
    // 足首の向きを指定されたときは、その向きで足を置いたときの足首とつま先の差を使う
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

    // 股と膝の今の角度と、余弦定理で求めた、目標へ届くための角度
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

    // 膝の曲がる面の法線。脚が伸びきっていると外積から求められないため、そのときは足首の X 軸を使う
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

    // 股の回転は、膝の角度を合わせる回転と、脚を目標へ向ける回転を、モデル空間で合わせたもの
    Matrix4x4 hipRotation = Matrix4x4::CreateFromAxisAngle(
        bendAxis, desiredHipAngle - currentHipAngle);
    if (hasAim)
        hipRotation = hipRotation * Matrix4x4::CreateFromAxisAngle(aimAxis, aimAngle);
    const Matrix4x4 hipTransform = RotateAboutPoint(a, hipRotation);

    Matrix4x4 upperGlobalNew = upperGlobal * hipTransform;
    const Matrix4x4 lowerGlobalAfterHip = lowerGlobal * hipTransform;
    const Matrix4x4 footGlobalAfterHip = footGlobal * hipTransform;

    // 膝の回転は、股を回した後の膝と足首の位置で決まる面で求める
    const Vector3 bAfter = MatrixPosition(lowerGlobalAfterHip);
    const Vector3 cAfter = MatrixPosition(footGlobalAfterHip);
    Vector3 kneeAxis = (cAfter - a).Cross(bAfter - a);
    if (kneeAxis.Length() < 0.0001f)
        kneeAxis = bendAxis;
    kneeAxis.Normalize();
    const Matrix4x4 kneeTransform = RotateAboutPoint(
        bAfter,
        Matrix4x4::CreateFromAxisAngle(kneeAxis, desiredKneeAngle - currentKneeAngle));

    Matrix4x4 lowerGlobalNew = lowerGlobalAfterHip * kneeTransform;
    const Matrix4x4 footGlobalChain = footGlobalAfterHip * kneeTransform;

    // 膝を向ける向きを指定されたときは、股と足首を結ぶ線を軸に股と膝を回し、膝をその向きへ寄せる。足首の位置は軸の上のため動かない
    if (bendModelDirection != nullptr)
    {
        Vector3 axis = MatrixPosition(footGlobalChain) - a;
        const Vector3 knee = MatrixPosition(lowerGlobalNew) - a;
        if (axis.Length() > 0.0001f)
        {
            axis.Normalize();
            const Vector3 kneeSide = knee - axis * axis.Dot(knee);
            const Vector3 wantedSide = *bendModelDirection - axis * axis.Dot(*bendModelDirection);
            if (kneeSide.Length() > 0.0001f && wantedSide.Length() > 0.0001f)
            {
                Vector3 from = kneeSide;
                Vector3 to = wantedSide;
                from.Normalize();
                to.Normalize();
                const float angle = SafeAcos(from.Dot(to));
                // 回す向きは、回した後の膝が指定の向きにより近くなる方を選ぶ
                const Matrix4x4 plus = Matrix4x4::CreateFromAxisAngle(axis, angle);
                const Matrix4x4 minus = Matrix4x4::CreateFromAxisAngle(axis, -angle);
                const Matrix4x4 swivel = Vector3::Transform(from, plus).Dot(to) >= Vector3::Transform(from, minus).Dot(to) ? plus : minus;
                const Matrix4x4 swivelTransform = RotateAboutPoint(a, swivel);
                upperGlobalNew = upperGlobalNew * swivelTransform;
                lowerGlobalNew = lowerGlobalNew * swivelTransform;
            }
        }
    }

    // 足の裏を地面と平行なまま残すため、足首は元の向き (指定があればその向き) のまま、位置だけを脚に合わせて動かす
    Matrix4x4 footGlobalNew = footOrientation;
    const Vector3 footPosition = MatrixPosition(footGlobalChain);
    footGlobalNew._41 = footPosition.x;
    footGlobalNew._42 = footPosition.y;
    footGlobalNew._43 = footPosition.z;

    // モデル空間の行列をローカル行列へ戻す。股の親の行列は、今のローカル行列の逆行列 × 今のモデル空間の行列
    const Matrix4x4 upperParent = upperIt->second.AnimationMatrix.Invert() * upperGlobal;
    upperIt->second.AnimationMatrix = upperGlobalNew * upperParent.Invert();
    lowerIt->second.AnimationMatrix = lowerGlobalNew * upperGlobalNew.Invert();
    footIt->second.AnimationMatrix = footGlobalNew * lowerGlobalNew.Invert();
    // 膝の骨のほかの子 (翼膜の付け根など) は、足首と同じく向きを元のまま残し、位置だけを脚に合わせて動かす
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

//----------------------------------------------------------------------------
//! 今適用しているボーンのローカル行列を、ボーン名をキーにして控える
//----------------------------------------------------------------------------
std::unordered_map<std::string, Matrix4x4> CAnimationMesh::CaptureCurrentLocalPose() const
{
    std::unordered_map<std::string, Matrix4x4> pose;
    pose.reserve(m_BoneDictionary.size());
    for (const auto& [boneName, bone] : m_BoneDictionary)
        pose.emplace(boneName, bone.AnimationMatrix);
    return pose;
}

//----------------------------------------------------------------------------
//! クリップの姿勢を正規化時間で取り出す。ボーンの行列の状態は変えない
//----------------------------------------------------------------------------
std::unordered_map<std::string, Matrix4x4> CAnimationMesh::SampleLocalPose(
    aiAnimation* animation,
    float normalizedTime,
    const std::vector<std::string>& boneNames)
{
    std::unordered_map<std::string, Matrix4x4> pose;
    if (animation == nullptr)
        return pose;

    // ApplyAnimationToBones はボーン辞書へ直接書き込むため、対象のボーンの今の値を控えてから休止姿勢へ戻し、
    // クリップを適用して読み取ったあと、最後に控えた値へ戻す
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

    // 正規化時間をキーの番号と小数部へ直す。キーの数はチャンネルごとに違うことがあるため、
    // ApplyAnimationToBones と同じく回転のキーの最大数を基準にする
    unsigned int maxRotationKeys = 0;
    for (unsigned int c = 0; c < animation->mNumChannels; ++c)
        maxRotationKeys = std::max(maxRotationKeys, animation->mChannels[c]->mNumRotationKeys);
    const float wrapped = normalizedTime - std::floor(normalizedTime);
    const float keyPosition = maxRotationKeys > 1
        ? wrapped * static_cast<float>(maxRotationKeys - 1)
        : 0.0f;
    const int frame = static_cast<int>(std::floor(keyPosition));
    const float fraction = keyPosition - static_cast<float>(frame);
    // 正規化時間の折り返しは上で済ませているため、ループしない指定で渡す。ループする指定では末尾でキーの番号が 0 へ戻る
    ApplyAnimationToBones(animation, frame, fraction, boneNames, false, std::string());

    for (auto& [name, previous] : saved)
    {
        auto boneIt = m_BoneDictionary.find(name);
        pose.emplace(name, boneIt->second.AnimationMatrix);
        boneIt->second.AnimationMatrix = previous;
    }
    return pose;
}

//----------------------------------------------------------------------------
//! ボーン名をキーにしたローカル行列の姿勢を適用する。姿勢に含まれないボーンは休止姿勢にする
//----------------------------------------------------------------------------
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

    // 手続きの回転は、UpdateAnimationWithManualPose と同じく、姿勢に含まれないボーンだけに休止姿勢への加算として掛ける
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

//----------------------------------------------------------------------------
//! 2つのローカル行列を、スケール・回転・平行移動ごとに補間する。回転は slerp
//----------------------------------------------------------------------------
Matrix4x4 CAnimationMesh::BlendLocalMatrix(const Matrix4x4& from, const Matrix4x4& to, float amount)
{
    return BlendLocalSrt(from, to, amount);
}

namespace
{
    //----------------------------------------------------------------------------
    //! クリップから、指定したボーンのチャンネルを探す
    //! @param  [in] animation クリップ。nullptr のときは見つからない扱い
    //! @param  [in] boneName  ボーン名
    //! @return 見つかったチャンネル。見つからないときは nullptr
    //----------------------------------------------------------------------------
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

    //----------------------------------------------------------------------------
    //! 位置のキーを正規化時間 (0〜1) で線形補間して取り出す。キーがないときは原点
    //----------------------------------------------------------------------------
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

    //----------------------------------------------------------------------------
    //! 回転のキーを正規化時間 (0〜1) で slerp して取り出す。キーがないときは回転なし
    //----------------------------------------------------------------------------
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

    //----------------------------------------------------------------------------
    //! Assimp のクォータニオンを、DirectX の回転行列へ変換する
    //----------------------------------------------------------------------------
    Matrix4x4 QuaternionToMatrix(const aiQuaternion& q)
    {
        Quaternion dx{};
        dx.x = q.x;
        dx.y = q.y;
        dx.z = q.z;
        dx.w = q.w;
        return Matrix4x4::CreateFromQuaternion(dx);
    }
}    // namespace

//----------------------------------------------------------------------------
//! クリップの先頭からの、ボーンの位置の変化量を返す。単位はクリップの単位
//----------------------------------------------------------------------------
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

//----------------------------------------------------------------------------
//! 腰をその場に置いたまま、クリップの腰の高さと回転の変化だけを取り込んだローカル行列を返す
//----------------------------------------------------------------------------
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

    //---- 上下: クリップの腰の高さを、そのままモデルの腰の高さにする ----
    // 脚の角度はクリップの腰の高さを前提に作られているため、高さは変化量ではなく絶対値で合わせる
    // クリップの先頭からの変化量で合わせると、先頭ですでにしゃがんでいるクリップ (腰 41cm、立つと約 92cm) では腰だけが立った高さに残り、足が宙に浮く
    // 前提は、クリップの位置のキーとモデルの腰の休止位置が同じ単位であること (Mixamo はどちらも cm)
    // 高さの軸は、クリップでは Y、モデルの親空間では成分の絶対値が最も大きい軸
    if (channel->mNumPositionKeys > 0)
    {
        const aiVector3D now = SamplePositionKeys(channel, normalizedTime);
        const float ax = std::abs(restPosition.x);
        const float ay = std::abs(restPosition.y);
        const float az = std::abs(restPosition.z);
        const int restAxis = (az >= ax && az >= ay) ? 2 : (ay >= ax ? 1 : 0);
        // クリップの高さの軸。Mixamo のクリップは Y が上で、モデルの親空間 (Z が上) と違うため Y を使う
        // クリップとモデルが同じリグから書き出したもの (どちらも Z が上) なら、同じ軸の値を使う
        // その場合に Y を高さとして読むと、前後の位置を高さとして扱い、腰が床まで沈む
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
        // クリップのバインド姿勢からの回転の変化を、腰自身のローカル空間で休止姿勢へ重ねる
        // 行ベクトルの規約で、変化 = 現在 * 基準の逆行列、結果 = 変化 * 休止姿勢
        // 親空間で重ねる (休止姿勢 * 基準の逆行列 * 現在) と、親の上の軸がクリップと違うモデルでは回転の軸がずれ、
        // 腰のひねりが前後の倒れになってキャラクターが寝転ぶ
        // 基準はクリップのファイル自身のバインド姿勢 (Mixamo のクリップでは腰の回転なし、つまり単位回転)
        // モデルの休止姿勢も同じバインド姿勢のため、クリップの腰の向きがそのままモデルで再現される
        // 攻撃のクリップ自身の先頭を基準にすると、先頭で前かがみやしゃがみのクリップでその傾きが消え、脚の角度と合わない
        // 待機のクリップの先頭を基準にすると、待機の構えの腰の 55度 のひねりのぶん、攻撃中の体が常に斜めを向く
        const Matrix4x4 now = QuaternionToMatrix(SampleRotationKeys(channel, normalizedTime));
        rotation = now * restRotation;
    }
    else if (rotationMode == 2 && channel->mNumRotationKeys > 0)
    {
        rotation = QuaternionToMatrix(SampleRotationKeys(channel, normalizedTime));
    }
    return rotation * Matrix4x4::CreateTranslation(restPosition);
}

//----------------------------------------------------------------------------
//! ローカル行列の平行移動のうち、絶対値が最も大きい成分を符号付きで返す
//----------------------------------------------------------------------------
float CAnimationMesh::DominantAxisComponent(const Matrix4x4& localMatrix)
{
    const float x = localMatrix._41;
    const float y = localMatrix._42;
    const float z = localMatrix._43;
    if (std::abs(z) >= std::abs(x) && std::abs(z) >= std::abs(y))
        return z;
    return std::abs(y) >= std::abs(x) ? y : x;
}

//----------------------------------------------------------------------------
//! 休止姿勢のボーンのローカル行列を返す。見つからなければ単位行列
//----------------------------------------------------------------------------
Matrix4x4 CAnimationMesh::GetRestLocalMatrix(const std::string& boneName) const
{
    const auto rest = m_RestLocalMatrices.find(boneName);
    return rest != m_RestLocalMatrices.end() ? rest->second : Matrix4x4::Identity;
}

//----------------------------------------------------------------------------
//! 骨格のローカル行列を休止姿勢へ戻す。クリップを適用する前に呼ぶ
//----------------------------------------------------------------------------
void CAnimationMesh::ResetBonesToRestPose(
    const std::unordered_map<std::string, SRTQ>& pose,
    const std::unordered_map<std::string, SRTQ>* otherPose)
{
    // 骨格 (クリップで動かす最も上の骨と、その下にある骨) だけを戻す
    // 辞書にはボーンの木をたどるときに作られたシーンのルートやアーマチュアのノードも入っている
    // それらは単位行列のまま使う前提で描画側の向きと接地の補正を合わせてあるため、休止姿勢 (Z 上向きから Y 上向きへの変換などを含む) にすると体全体が回って宙に浮く
    // 木を上からたどり、クリップにキーのある骨が最初に出てきたところ (ドラゴンでは base) から下を骨格とみなす
    // ウェイトを持つ骨で見分ける方法では、ドラゴンの back1 のような中継の骨が含まれず、休止姿勢へ戻らない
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

//----------------------------------------------------------------------------
//! 休止姿勢でのボーンのモデル空間の高さ (Y) を返す
//----------------------------------------------------------------------------
float CAnimationMesh::GetRestBoneModelHeight(const std::string& boneName) const
{
    const auto rest = m_RestGlobalMatrices.find(boneName);
    // 行ベクトルの規約のため、平行移動は4行目にある
    return rest != m_RestGlobalMatrices.end() ? rest->second._42 : 0.0f;
}

//----------------------------------------------------------------------------
//! 休止姿勢へ、指定したボーンのローカルの回転を加えた姿勢を適用する
//----------------------------------------------------------------------------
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
            // 行ベクトルの規約で、ボーンのローカルの回転を先に掛けてから、休止姿勢の変換と親の階層の変換を掛ける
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

//----------------------------------------------------------------------------
//! キャラクターのモデルごとの設定 (武器を付けるボーン、持たせ方、内蔵の武器) を適用する
//----------------------------------------------------------------------------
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
    // 剣はモデルの一部 (weaponBone へスキニングした部品) で、キャラクターと一緒に描画される
    // 読み込みのときに用意した別の剣 (assets/model/Sword.fbx) を使うと二重に描画されるため、使わない
    // 攻撃判定と軌跡は、剣の部品の頂点をスキニングした位置から求める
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
    // 剣の頂点は、体の最下点と太さの計算から除く
    m_groundingIgnoredVertices.assign(m_vertices.size(), false);
    for (const uint32_t index : m_embeddedSwordVertexIndices)
    {
        if (index < m_groundingIgnoredVertices.size())
            m_groundingIgnoredVertices[index] = true;
    }
    m_swordWorldSegmentValid = false;
}

//----------------------------------------------------------------------------
//! ボーン名の木をたどって、子のボーン名をキーに親のボーン名を集める。デバッグ表示用
//! @param [in]  node    たどり始めるノード
//! @param [out] parents 子のボーン名から親のボーン名への対応
//----------------------------------------------------------------------------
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

//----------------------------------------------------------------------------
//! 定数バッファーの行列の番号を持つボーンの名前を返す
//----------------------------------------------------------------------------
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

//----------------------------------------------------------------------------
//! 子のボーン名をキーに、親のボーン名を返す。デバッグ表示用
//----------------------------------------------------------------------------
std::unordered_map<std::string, std::string> CAnimationMesh::GetDebugBoneParentNames() const
{
    std::unordered_map<std::string, std::string> parents;
    CollectDebugBoneParents(&m_AssimpNodeNameTree, parents);
    return parents;
}

//----------------------------------------------------------------------------
//! 現在のボーンの行列でスキニングした頂点の、モデル空間の位置を返す
//----------------------------------------------------------------------------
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
        // GetAnimatedLowestAlong と同じく、剣の頂点は体の太さに含めない
        if (vertexIndex < m_groundingIgnoredVertices.size() && m_groundingIgnoredVertices[vertexIndex])
            continue;
        // スキニングは GetAnimatedLowestAlong とスキニングのシェーダーと同じ式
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
