//----------------------------------------------------------------------------
//! @file   CCharacterAnimator.cpp
//! @brief  プレイヤーの骨の姿勢を、移動・待機・攻撃・回避・被弾・力尽きるモーションから組み立てる
//! @detail 行列は行ベクトル規約で、ローカル行列は「子 × 親」の順に掛けます。
//!         上半身と脚を別々のレイヤーとして合成し、攻撃中も脚は移動・待機の姿勢から作れるようにしています。
//----------------------------------------------------------------------------
#include "CCharacterAnimator.h"
#include "CombatAttackTable.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <initializer_list>
#include <cstdio>
#include <string_view>
#include <vector>

#include "DebugUI.h"
#include "Inputmanager.h"
#include "imgui/imgui.h"

namespace
{

    //----------------------------------------------------------------------------
    //! 区切り記号と大文字小文字の違いを無視して骨の名前を比べるための、正規化した名前を返す
    //! @param  [in] value 骨の名前
    //! @return '_'、'-'、空白を除き、英大文字を小文字にした名前
    //----------------------------------------------------------------------------
    std::string NormalizeBoneName(std::string value)
    {
        std::string normalized;
        normalized.reserve(value.size());
        for (const char c : value)
        {
            if (c == '_' || c == '-' || c == ' ')
                continue;
            normalized.push_back(c >= 'A' && c <= 'Z'
                ? static_cast<char>(c - 'A' + 'a') : c);
        }
        return normalized;
    }

    //----------------------------------------------------------------------------
    //! クリップの腰の位置の変化を、キャラクターから見た前方向の移動量 (クリップの単位) へ変換する
    //! @param  [in] clip   上の軸を見分けるクリップ。nullptr の場合は Y が上として扱う
    //! @param  [in] pelvis 腰の骨の名前
    //! @param  [in] delta  クリップの空間での腰の位置の変化
    //! @return 前方向の移動量。前が正
    //! @detail Mixamo のクリップは Y が上で、左手系へ変換した後は -Z が前です。
    //!         騎士のクリップ (Blender のリグから書き出したもの) はアーマチュアの空間で Z が上、-Y が前です。
    //!         どちらの作りかは、腰の最初の位置で最も大きい成分 (高さ) の軸で見分けます。右はどちらも -X です。
    //----------------------------------------------------------------------------
    float ClipForwardDelta(const aiAnimation* clip, const std::string& pelvis, const Vector3& delta)
    {
        int upAxis = 1;
        if (clip != nullptr)
        {
            for (unsigned int c = 0; c < clip->mNumChannels; ++c)
            {
                const aiNodeAnim* channel = clip->mChannels[c];
                if (channel == nullptr || channel->mNumPositionKeys == 0 || pelvis != channel->mNodeName.C_Str())
                    continue;
                const aiVector3D& first = channel->mPositionKeys[0].mValue;
                const float ax = std::abs(first.x), ay = std::abs(first.y), az = std::abs(first.z);
                upAxis = (az >= ax && az >= ay) ? 2 : (ay >= ax ? 1 : 0);
                break;
            }
        }
        return upAxis == 2 ? -delta.y : -delta.z;
    }

    //----------------------------------------------------------------------------
    //! 別名の候補から、モデルに含まれる骨の名前を探す
    //! @param  [in] boneNames モデルの骨の名前の一覧
    //! @param  [in] aliases   別名の候補。先に書いた候補ほど優先される
    //! @return 見つかった骨の名前。見つからない場合は空の文字列
    //! @detail 正規化した名前の完全一致を全候補で探してから、部分一致を探します。
    //----------------------------------------------------------------------------
    std::string FindBone(
        const std::vector<std::string>& boneNames,
        std::initializer_list<std::string_view> aliases)
    {
        for (const auto alias : aliases)
        {
            const std::string normalizedAlias = NormalizeBoneName(std::string(alias));
            for (const auto& name : boneNames)
                if (NormalizeBoneName(name) == normalizedAlias)
                    return name;
        }

        for (const auto& name : boneNames)
        {
            const std::string normalizedName = NormalizeBoneName(name);
            for (const auto alias : aliases)
                if (normalizedName.find(NormalizeBoneName(std::string(alias))) != std::string::npos)
                    return name;
        }
        return {};
    }

    //----------------------------------------------------------------------------
    //! 実行時に作った別名の一覧から、モデルに含まれる骨の名前を探す
    //! @param  [in] boneNames モデルの骨の名前の一覧
    //! @param  [in] aliases   別名の候補。先に書いた候補ほど優先される
    //! @return 見つかった骨の名前。見つからない場合は空の文字列
    //! @detail 探す順序は initializer_list を受け取る FindBone と同じです。
    //----------------------------------------------------------------------------
    std::string FindBone(
        const std::vector<std::string>& boneNames,
        const std::vector<std::string>& aliases)
    {
        for (const auto& alias : aliases)
        {
            const std::string normalizedAlias = NormalizeBoneName(alias);
            for (const auto& name : boneNames)
                if (NormalizeBoneName(name) == normalizedAlias)
                    return name;
        }
        for (const auto& name : boneNames)
        {
            const std::string normalizedName = NormalizeBoneName(name);
            for (const auto& alias : aliases)
                if (normalizedName.find(NormalizeBoneName(alias)) != std::string::npos)
                    return name;
        }
        return {};
    }

    //----------------------------------------------------------------------------
    //! 骨のローカル行列を姿勢へ設定する。モデルにその骨が無く名前が空の場合は設定しない
    //----------------------------------------------------------------------------
    void SetRotation(
        std::unordered_map<std::string, Matrix4x4>& rotations,
        const std::string& boneName,
        const Matrix4x4& rotation)
    {
        if (!boneName.empty())
            rotations[boneName] = rotation;
    }

    //----------------------------------------------------------------------------
    //! キーフレームの拡大・回転・平行移動から、骨のローカル行列を作る
    //! @detail 回転は X、Y、Z 軸の順に適用します。行ベクトル規約のため、拡大、回転、平行移動の順に掛けます。
    //----------------------------------------------------------------------------
    Matrix4x4 MotionKeyToMatrix(const MotionKeyframe& key)
    {
        return Matrix4x4::CreateScale(key.scale) *
            Matrix4x4::CreateRotationX(key.rotation.x) *
            Matrix4x4::CreateRotationY(key.rotation.y) *
            Matrix4x4::CreateRotationZ(key.rotation.z) *
            Matrix4x4::CreateTranslation(key.position.x, key.position.y, key.position.z);
    }

    //----------------------------------------------------------------------------
    //! 2つのローカル行列を、拡大・回転・平行移動に分けて補間する
    //! @param  [in] from   amount が 0 のときの行列
    //! @param  [in] to     amount が 1 のときの行列
    //! @param  [in] amount 補間の割合。0〜1 の範囲外の値は範囲内に制限される
    //! @return 補間したローカル行列
    //! @detail 回転は四元数の球面線形補間、拡大と平行移動は線形補間で求めます。
    //!         行列の要素を直接補間すると、途中の回転行列が正規直交でなくなり、骨が縮んで見えるためです。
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
            // 拡大率が 0 の骨で 0 による割り算にならないよう、下限を設ける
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
    //! 姿勢の骨1本ぶんのローカル行列を補間する。補間方法は BlendLocalSrt と同じ
    //----------------------------------------------------------------------------
    Matrix4x4 BlendLocalPose(
        const Matrix4x4& from,
        const Matrix4x4& to,
        float amount)
    {
        return BlendLocalSrt(from, to, amount);
    }

    //----------------------------------------------------------------------------
    //! 腰を原点としたときの足首の位置を返す。足運びの位相を測るために使う
    //! @param  [in] mesh     姿勢に無い骨の休止姿勢を読み出すモデル
    //! @param  [in] pose     骨の名前からローカル行列への対応。無い骨は休止姿勢で補う
    //! @param  [in] upperLeg 太ももの骨の名前
    //! @param  [in] knee     膝の骨の名前
    //! @param  [in] foot     足首の骨の名前
    //! @return 腰の空間での足首の位置
    //! @detail 行ベクトル規約なので「子のローカル行列 × 親の行列」の順に掛けます。
    //!         腰から下だけをたどるため、体の向きや位置に関係なく、脚がどれだけ開いているかが分かります。
    //----------------------------------------------------------------------------
    Vector3 FootPositionFromPelvis(
        const CAnimationMesh& mesh,
        const std::unordered_map<std::string, Matrix4x4>& pose,
        const std::string& upperLeg,
        const std::string& knee,
        const std::string& foot)
    {
        const auto pick = [&](const std::string& bone)
        {
            const auto found = pose.find(bone);
            return found != pose.end() ? found->second : mesh.GetRestLocalMatrix(bone);
        };
        const Matrix4x4 matrix = pick(foot) * pick(knee) * pick(upperLeg);
        return Vector3(matrix._41, matrix._42, matrix._43);
    }
}    // namespace

//----------------------------------------------------------------------------
//! モデルの骨の名前から手足と体幹の骨を見つけ、攻撃モーションと待機姿勢のファイルを読み込む
//----------------------------------------------------------------------------
void CCharacterAnimator::Initialize(const CAnimationMesh& mesh)
{
    m_boneNames = mesh.GetBoneNames();
    const std::vector<std::string>& boneNames = m_boneNames;
    // 攻撃姿勢では右腕だけでなく上半身全体で剣を振るため、腰と背骨の骨も見つけておく
    // 骨の名前を固定するのは、.motion ファイルを手作業でも読めるようにするため
    m_pelvis = FindBone(boneNames, { "pelvis", "hips", "mixamorig:Hips" });
    m_spine = FindBone(boneNames, { "spine", "mixamorig:Spine" });
    m_spine01 = FindBone(boneNames, { "spine_01", "spine01", "mixamorig:Spine1" });
    m_spine02 = FindBone(boneNames, { "spine_02", "spine02", "mixamorig:Spine2" });
    // 名前の末尾が D の骨は、MMD 系のモデルの変形用の骨
    // 頂点ウェイトを持たない制御用・IK 用の骨を選ばないよう、別名の候補の先頭に置く
    m_leftArm = FindBone(boneNames, { "左腕D", "mixamorig:LeftArm", "左腕", "leftarm" });
    m_rightArm = FindBone(boneNames, { "右腕D", "mixamorig:RightArm", "右腕", "rightarm" });
    m_leftElbow = FindBone(boneNames, { "左ひじD", "mixamorig:LeftForeArm", "左ひじ", "leftelbow" });
    m_rightElbow = FindBone(boneNames, { "右ひじD", "mixamorig:RightForeArm", "右ひじ", "rightelbow" });
    m_leftHand = FindBone(boneNames, { "左手首D", "mixamorig:LeftHand", "左手首", "lefthand" });
    m_rightHand = FindBone(boneNames, { "右手首D", "mixamorig:RightHand", "右手首", "righthand" });
    m_leftLeg = FindBone(boneNames, { "左足D", "mixamorig:LeftUpLeg", "Bip001 L Thigh", "左足", "leftupleg", "leftthigh" });
    m_rightLeg = FindBone(boneNames, { "右足D", "mixamorig:RightUpLeg", "Bip001 R Thigh", "右足", "rightupleg", "rightthigh" });
    m_leftKnee = FindBone(boneNames, { "左ひざD", "mixamorig:LeftLeg", "Bip001 L Calf", "左ひざ", "leftknee", "leftcalf" });
    m_rightKnee = FindBone(boneNames, { "右ひざD", "mixamorig:RightLeg", "Bip001 R Calf", "右ひざ", "rightknee", "rightcalf" });
    m_leftFoot = FindBone(boneNames, { "左足首D", "mixamorig:LeftFoot", "Bip001 L Foot", "左足首", "leftankle", "leftfoot" });
    m_rightFoot = FindBone(boneNames, { "右足首D", "mixamorig:RightFoot", "Bip001 R Foot", "右足首", "rightankle", "rightfoot" });
    m_leftToe = FindBone(boneNames, { "左つま先D", "mixamorig:LeftToeBase", "Bip001 L Toe0", "左つま先", "lefttoebase", "lefttoe", "toe.l" });
    m_rightToe = FindBone(boneNames, { "右つま先D", "mixamorig:RightToeBase", "Bip001 R Toe0", "右つま先", "righttoebase", "righttoe", "toe.r" });

    // Quaternius の glTF は Blender 形式の .L/.R の骨の名前を使う
    // MMD と Mixamo の別名で見つからなかった骨だけを、この別名で探す
    if (m_leftArm.empty()) m_leftArm = FindBone(boneNames, { "upperarm.l" });
    if (m_rightArm.empty()) m_rightArm = FindBone(boneNames, { "upperarm.r" });
    if (m_leftElbow.empty()) m_leftElbow = FindBone(boneNames, { "lowerarm.l" });
    if (m_rightElbow.empty()) m_rightElbow = FindBone(boneNames, { "lowerarm.r" });
    if (m_leftHand.empty()) m_leftHand = FindBone(boneNames, { "fist.l", "hand.l" });
    if (m_rightHand.empty()) m_rightHand = FindBone(boneNames, { "fist.r", "hand.r" });
    // Sword and Shield Pack は Mixamo の骨の名前をそのまま使う
    if (m_leftArm.empty()) m_leftArm = FindBone(boneNames, { "mixamorig:LeftArm" });
    if (m_rightArm.empty()) m_rightArm = FindBone(boneNames, { "mixamorig:RightArm" });
    if (m_leftElbow.empty()) m_leftElbow = FindBone(boneNames, { "mixamorig:LeftForeArm" });
    if (m_rightElbow.empty()) m_rightElbow = FindBone(boneNames, { "mixamorig:RightForeArm" });
    if (m_leftHand.empty()) m_leftHand = FindBone(boneNames, { "mixamorig:LeftHand" });
    if (m_rightHand.empty()) m_rightHand = FindBone(boneNames, { "mixamorig:RightHand" });
    if (m_leftLeg.empty()) m_leftLeg = FindBone(boneNames, { "upperleg.l" });
    if (m_rightLeg.empty()) m_rightLeg = FindBone(boneNames, { "upperleg.r" });
    if (m_leftKnee.empty()) m_leftKnee = FindBone(boneNames, { "lowerleg.l" });
    if (m_rightKnee.empty()) m_rightKnee = FindBone(boneNames, { "lowerleg.r" });
    if (m_leftFoot.empty()) m_leftFoot = FindBone(boneNames, { "foot.l" });
    if (m_rightFoot.empty()) m_rightFoot = FindBone(boneNames, { "foot.r" });

    m_importedAttackBones.clear();
    m_importedAttackBones.reserve(m_boneNames.size());
    for (const auto& boneName : m_boneNames)
    {
        const std::string normalized = NormalizeBoneName(boneName);
        const bool isGameplayRoot = boneName == m_pelvis ||
            normalized == "root" ||
            normalized == "mixamorig:root" ||
            normalized == "hips" ||
             normalized == "mixamorig:hips" ||
             normalized == "pelvis";
        const bool isFinger = normalized.find("finger") != std::string::npos ||
            normalized.find("index") != std::string::npos ||
            normalized.find("middle") != std::string::npos ||
            normalized.find("ring") != std::string::npos ||
            normalized.find("pinky") != std::string::npos ||
            normalized.find("thumb") != std::string::npos;
        // 剣は専用の骨へ追従させ、当たり判定もその骨から作るため、クリップの剣の骨のキーは取り込まない
        const bool isWeaponBone = normalized.find("sword") != std::string::npos ||
            normalized.find("weapon") != std::string::npos;
        // 脚は取り込まない
        // Mixamo のクリップの脚の回転は、腰も一緒に回転・上下することを前提に作られている
        // CAnimationMesh では骨の平行移動が常に休止姿勢に固定され、腰もゲーム側の向きを保つために除外している
        // そのまま脚だけを取り込むと、腰が沈まないまま脚だけが沈んだ姿勢用の角度になり、座り込んだように脚が横へ開く
        // 腰の平行移動まで正しく扱えるようになるまでは、脚を除外する
        const bool isLeg = normalized.find("leg") != std::string::npos ||
            normalized.find("thigh") != std::string::npos ||
            normalized.find("knee") != std::string::npos ||
            normalized.find("calf") != std::string::npos ||
            normalized.find("foot") != std::string::npos ||
            normalized.find("ankle") != std::string::npos ||
            normalized.find("toe") != std::string::npos;
        // 攻撃モーションは体幹 (背骨・首・頭) と腕へ適用する
        // 腕だけでは体のひねりが出ず、棒立ちで腕を振る動きになるため、体幹まで含める
        // プレイヤーのモデルは攻撃クリップと同じ Sword and Shield Pack の Mixamo のリグで骨格が一致しているため、背骨のキーを取り込んでも姿勢は崩れない
        //
        // 除外するのは次の4種類
        //  - ルートと腰 : ワールドの向きはゲーム側 (SRT) で管理するため
        //  - 脚         : 腰を固定したまま脚だけ動かすと姿勢が崩れるため
        //  - 指         : 剣の握りを崩さないため
        //  - 剣         : 専用の追従処理と当たり判定を壊さないため
        if (!isGameplayRoot && !isFinger && !isWeaponBone && !isLeg)
            m_importedAttackBones.push_back(boneName);
    }

    // 攻撃モーションの候補。前回選ばれていた候補を selected_attack.txt から復元する
    m_motionChoices = {
        "assets/motion/sword_shield_attack_safe.motion",
        "assets/motion/sword_shield_attack.motion",
        "assets/motion/sword_shield_attack_2.motion",
        "assets/motion/sword_shield_attack_3.motion",
        "assets/motion/sword_shield_attack_4.motion",
        "assets/motion/sword_shield_slash.motion",
        "assets/motion/sword_shield_slash_2.motion",
        "assets/motion/sword_shield_slash_3.motion",
        "assets/motion/sword_shield_slash_4.motion",
        "assets/motion/sword_shield_slash_5.motion",
    };
    std::ifstream selectedMotion("assets/motion/selected_attack.txt");
    std::string savedMotion;
    if (selectedMotion >> savedMotion &&
        std::find(m_motionChoices.begin(), m_motionChoices.end(), savedMotion) != m_motionChoices.end())
        m_motionFilename = savedMotion;
    const auto selectedIt = std::find(m_motionChoices.begin(), m_motionChoices.end(), m_motionFilename);
    if (selectedIt != m_motionChoices.end())
        m_selectedMotionIndex = static_cast<int>(std::distance(m_motionChoices.begin(), selectedIt));
    m_attackMotionFilename = m_motionFilename;

    LoadMotionFile(m_motionFilename);
    // 待機姿勢は、モデル自身のバインドポーズ (T ポーズ) を基準にして、sword_shield_idle_safe.motion の上腕の回転だけを重ねる
    // ダウンロードした待機の FBX を基準にすると、しゃがんだ姿勢と単位系の違うルートの移動で足が回転して沈み込み、その上に重ねた攻撃モーションまで崩れるため
    const bool idleLoaded = LoadIdlePose("assets/motion/sword_shield_idle_safe.motion");
    const bool seatedLoaded = LoadSeatedPoseFile("assets/motion/sword_shield_idle.motion");
    std::cout << "[Animator] attack bones=" << m_motionMappedBoneCount
        << " idle bones=" << m_idlePose.size()
        << " seated bones=" << m_seatedPose.size()
        << " idle loaded=" << (idleLoaded ? "yes" : "no")
        << " seated loaded=" << (seatedLoaded ? "yes" : "no") << std::endl;
}

//----------------------------------------------------------------------------
//! 歩きのクリップを設定し、再生位置を先頭へ戻す
//----------------------------------------------------------------------------
void CCharacterAnimator::SetWalkAnimation(aiAnimation* animation)
{
    m_walkAnimation = animation;
    m_walkFrame = 0;
    m_walkFrameAccumulator = 0.0f;
}

//----------------------------------------------------------------------------
//! 歩きと走りのクリップを設定し、再生位置を先頭へ戻す
//----------------------------------------------------------------------------
void CCharacterAnimator::SetLocomotionAnimations(
    aiAnimation* walkAnimation,
    aiAnimation* runAnimation)
{
    m_walkAnimation = walkAnimation;
    m_runAnimation = runAnimation;
    m_walkFrame = 0;
    m_walkFrameAccumulator = 0.0f;
}

//----------------------------------------------------------------------------
//! レイヤー合成で下半身側として扱う骨の一覧を返す
//----------------------------------------------------------------------------
const std::vector<std::string>& CCharacterAnimator::LowerBodyBones() const
{
    // 骨の名前は Initialize で解決済みのため、一覧は初回だけ作り、以降は同じ一覧を返す
    if (m_lowerBodyBonesCache.empty())
    {
        // 腰 (pelvis) は含めない
        // 待機クリップの脚は腰が大きく下がる前提で作られており、腰を平行移動で沈めても安全な範囲では足りず、脚が宙で跳ね上がったような姿勢になる
        // 腰を正しく動かすには、脚の IK で接地を保つ仕組みが要る
        // つま先は脚に含める。含めないと、攻撃クリップでつま先を動かしたまま移動・待機へ戻った瞬間に、つま先だけが休止姿勢へ跳ぶ
        // (実測では、足首は連続していたが、つま先だけが1フレームで0.41モデル単位動いた)
        const std::string* candidates[] = {
            &m_leftLeg, &m_rightLeg, &m_leftKnee, &m_rightKnee,
            &m_leftFoot, &m_rightFoot, &m_leftToe, &m_rightToe,
        };
        for (const std::string* name : candidates)
        {
            if (!name->empty())
                m_lowerBodyBonesCache.push_back(*name);
        }
        for (const std::string& name : m_extraLowerBodyBones)
        {
            if (std::find(m_boneNames.begin(), m_boneNames.end(), name) != m_boneNames.end())
                m_lowerBodyBonesCache.push_back(name);
        }
    }
    return m_lowerBodyBonesCache;
}

//----------------------------------------------------------------------------
//! 待機・移動のクリップを上半身側へ適用する骨の一覧を返す
//----------------------------------------------------------------------------
const std::vector<std::string>& CCharacterAnimator::UpperBodyBones() const
{
    if (m_upperBodyBonesCache.empty())
    {
        if (m_clipsDriveWholeBody)
        {
            // 脚と腰以外のすべての骨 (肩・手首・手・指・首・頭・剣の骨まで)
            // 腰の向きと高さはゲーム側で管理するため入れない
            const std::vector<std::string>& lower = LowerBodyBones();
            for (const std::string& bone : m_skeletonBones)
            {
                if (std::find(lower.begin(), lower.end(), bone) != lower.end())
                    continue;
                m_upperBodyBonesCache.push_back(bone);
            }
        }
        else
        {
            // Sword and Shield Pack のモデルでは背骨と上腕・前腕だけ。手は剣の握りを保つため入れない
            m_upperBodyBonesCache = {
                m_spine, m_spine01, m_spine02,
                m_leftArm, m_rightArm, m_leftElbow, m_rightElbow,
            };
        }
    }
    return m_upperBodyBonesCache;
}

//----------------------------------------------------------------------------
//! ずらし (モーションワープ) の対象にする骨の一覧を返す。脚と腰
//----------------------------------------------------------------------------
const std::vector<std::string>& CCharacterAnimator::WarpBones() const
{
    if (m_warpBonesCache.empty())
    {
        m_warpBonesCache = LowerBodyBones();
        if (!m_pelvis.empty())
            m_warpBonesCache.push_back(m_pelvis);
    }
    return m_warpBonesCache;
}

//----------------------------------------------------------------------------
//! 骨が LowerBodyBones の一覧に入っているかを返す
//----------------------------------------------------------------------------
bool CCharacterAnimator::IsLowerBodyBone(const std::string& boneName) const
{
    const std::vector<std::string>& bones = LowerBodyBones();
    return std::find(bones.begin(), bones.end(), boneName) != bones.end();
}

//----------------------------------------------------------------------------
//! 待機のクリップを設定し、再生位置を先頭へ戻す
//----------------------------------------------------------------------------
void CCharacterAnimator::SetIdleAnimation(aiAnimation* animation)
{
    m_idleAnimation = animation;
    m_idleFrame = 0;
    m_idleFrameAccumulator = 0.0f;
}

//----------------------------------------------------------------------------
//! 弱攻撃と強攻撃の各段のクリップを設定する
//----------------------------------------------------------------------------
void CCharacterAnimator::SetAttackAnimations(
    const std::array<aiAnimation*, 3>& weakAnimations,
    const std::array<aiAnimation*, 3>& heavyAnimations)
{
    m_weakAttackAnimations = weakAnimations;
    m_heavyAttackAnimations = heavyAnimations;
}

//----------------------------------------------------------------------------
//! 移動のブレンドツリーに使う8本のクリップを設定し、1周期で進む距離と足運びの位相を測る
//----------------------------------------------------------------------------
void CCharacterAnimator::SetLocomotionBlendSpace(
    CAnimationMesh& mesh,
    float modelScale,
    const std::array<aiAnimation*, 8>& clips,
    float walkSpeed,
    float runSpeed)
{
    m_blendSpaceWalkSpeed = walkSpeed;
    m_blendSpaceRunSpeed = runSpeed;

    // クリップの腰の位置のキーは、腰の親 (アーマチュア) の空間で書かれている
    // 休止姿勢の腰の、親の空間での高さとモデル空間での高さの比が親の倍率になるため、その比にモデルの表示倍率を掛けて、クリップの単位をゲーム内の単位へ換算する
    // 換算の倍率は休止姿勢から求めるため、モデルを差し替えても求め直される
    //
    // 親の空間で上を向く軸はモデルによって違う。このプレイヤーのモデルは親 (アーマチュア) の Z 軸が上で、腰の休止姿勢の位置は (0.03, 0.47, 95.6) と高さが Z に入っている
    // 一方、クリップは Y 軸が上である。Y 成分を高さと決めて換算すると倍率が約200倍になり、攻撃の踏み込みでプレイヤーが闘技場の外まで飛ぶ
    // そのため、腰の休止位置で最も大きい成分を高さとみなす (腰の高さは他の成分より十分大きい)
    float clipToModel = 1.0f;
    const float restLocalHeight = CAnimationMesh::DominantAxisComponent(mesh.GetRestLocalMatrix(m_pelvis));
    const float restModelHeight = mesh.GetRestBoneModelHeight(m_pelvis);
    if (std::abs(restLocalHeight) > 0.0001f)
        clipToModel = restModelHeight / restLocalHeight;
    const float clipToWorld = std::abs(clipToModel * modelScale);
    m_clipToWorld = clipToWorld;
    std::cout << "[Player] clipToWorld=" << clipToWorld << " (pelvis rest local height=" << restLocalHeight
        << " model height=" << restModelHeight << ")" << std::endl;

    for (size_t index = 0; index < clips.size(); ++index)
    {
        BlendSpaceClip data{};
        data.animation = clips[index];
        if (data.animation != nullptr)
        {
            // assimp の mTicksPerSecond は double 型。値が設定されていないクリップは 30 キー/秒とみなす
            const double ticksPerSecond = data.animation->mTicksPerSecond > 0.0
                ? data.animation->mTicksPerSecond
                : 30.0;
            data.cycleSeconds = std::max(
                0.05f, static_cast<float>(data.animation->mDuration / ticksPerSecond));
            // 腰のチャンネルの先頭と末尾の水平の位置の差を、1周期で進む距離とする
            // MeasureLocomotionFootPhases で足の動きから測り直されるまでの仮の値
            for (unsigned int c = 0; c < data.animation->mNumChannels; ++c)
            {
                const aiNodeAnim* channel = data.animation->mChannels[c];
                if (channel == nullptr || channel->mNumPositionKeys < 2 ||
                    m_pelvis != channel->mNodeName.C_Str())
                    continue;
                const aiVector3D& first = channel->mPositionKeys[0].mValue;
                const aiVector3D& last = channel->mPositionKeys[channel->mNumPositionKeys - 1].mValue;
                const float dx = last.x - first.x;
                const float dz = last.z - first.z;
                data.cycleDistance = std::sqrt(dx * dx + dz * dz) * clipToWorld;
                break;
            }
        }
        m_blendSpaceClips[index] = data;
    }
    // 無いクリップは前向きのクリップで代用するため、前向きの歩きだけは必須にする
    m_blendSpaceReady = m_blendSpaceClips[0].animation != nullptr;

    // 歩き・走りを切り替える速さは、ゲーム側が決めた足の運びの基準の速さ (引数) にする
    // 引数の歩きの速さ以下では歩きクリップだけ、走りの速さ以上では走りクリップだけ、その間は2つを混ぜて再生される
    // 引数が無効な場合だけ、クリップを1倍速で再生したときの速さで代用する
    // ゲーム側の速さが体格に対して速すぎると、歩きクリップを高い倍速で再生することになり、足の動きが不自然に速くなる
    const auto naturalSpeedOf = [](const BlendSpaceClip& clip)
    {
        return clip.cycleSeconds > 0.0f ? clip.cycleDistance / clip.cycleSeconds : 0.0f;
    };
    if (walkSpeed <= 0.0f)
        m_blendSpaceWalkSpeed = std::max(0.1f, naturalSpeedOf(m_blendSpaceClips[0]));
    if (runSpeed <= m_blendSpaceWalkSpeed)
        m_blendSpaceRunSpeed = std::max(m_blendSpaceWalkSpeed + 0.1f, naturalSpeedOf(m_blendSpaceClips[1]));

    MeasureLocomotionFootPhases(mesh);
}

//----------------------------------------------------------------------------
//! クリップごとの足運びの位相のずれと、止まる位相と、1周期で進む距離を測る
//----------------------------------------------------------------------------
void CCharacterAnimator::MeasureLocomotionFootPhases(CAnimationMesh& mesh)
{
    //--------------------------------------------------------------
    // 混ぜたときに左右の足が入れ替わらないよう、前向き歩きに対する各クリップの位相のずれを測る
    //--------------------------------------------------------------
    // クリップは1本ずつ別に作られていて、足を上げる瞬間が揃っていない
    // 揃えずに同じ正規化時間で混ぜると、向きを変えるたびに左右の足が入れ替わって見える
    // 読み込み時に一度だけ測るため、クリップを差し替えても位相のずれは測り直される
    //
    // 手持ちのクリップの実測 (左足の高さの波形の相関。1.0 で足並みが完全に一致)
    //   右歩き  ずれ0.25  相関 -0.41 → 0.93  (逆位相。片方が左足を上げている間、もう片方は着いていた)
    //   左歩き  ずれ0.75  相関  0.10 → 0.81
    //   左走り  ずれ0.23  相関  0.17 → 0.89
    //   後ろ走り ずれ0.16  相関  0.50 → 0.83
    //   後ろ歩き ずれ0.91  相関  0.62 → 0.79
    //   右走り  ずれ0.98  相関  0.95 → 0.97 (もともと揃っていた)
    //   前走り  ずれ0.00  相関  0.87        (もともと揃っていた)
    // ロックオン中の横移動は横歩きのクリップと前歩きを混ぜるため、逆位相の影響が最も大きい
    m_footPhaseMeasured = false;
    m_locomotionStopPhase = 0.0f;
    for (BlendSpaceClip& clip : m_blendSpaceClips)
        clip.phaseOffset = 0.0f;

    if (m_leftLeg.empty() || m_leftKnee.empty() || m_leftFoot.empty() ||
        m_rightLeg.empty() || m_rightKnee.empty() || m_rightFoot.empty())
        return;
    aiAnimation* reference = m_blendSpaceClips[0].animation;
    if (reference == nullptr)
        return;

    const std::vector<std::string> legBones = {
        m_leftLeg, m_leftKnee, m_leftFoot, m_rightLeg, m_rightKnee, m_rightFoot };
    const auto leftFootAt = [&](const std::unordered_map<std::string, Matrix4x4>& pose)
    {
        return FootPositionFromPelvis(mesh, pose, m_leftLeg, m_leftKnee, m_leftFoot);
    };
    const auto rightFootAt = [&](const std::unordered_map<std::string, Matrix4x4>& pose)
    {
        return FootPositionFromPelvis(mesh, pose, m_rightLeg, m_rightKnee, m_rightFoot);
    };

    // 下の向きは骨の初期姿勢の脚から作る。上の軸はモデルによって違うため、固定の軸を使えない
    static const std::unordered_map<std::string, Matrix4x4> emptyPose;
    Vector3 down = leftFootAt(emptyPose) + rightFootAt(emptyPose);
    if (down.Length() < 0.0001f)
        return;
    down.Normalize();

    constexpr int SAMPLES = 64;    // 1周期を等間隔に測る点の数
    // 左足がどれだけ持ち上がっているかの波形。左足の波形が揃えば、もう一方の足も揃う
    std::array<std::array<float, SAMPLES>, 8> lift{};
    for (size_t index = 0; index < m_blendSpaceClips.size(); ++index)
    {
        aiAnimation* animation = m_blendSpaceClips[index].animation;
        if (animation == nullptr)
            continue;
        for (int i = 0; i < SAMPLES; ++i)
        {
            const auto pose = mesh.SampleLocalPose(
                animation, static_cast<float>(i) / static_cast<float>(SAMPLES), legBones);
            lift[index][i] = -leftFootAt(pose).Dot(down);
        }
    }

    // 波形の高さ (平均) と振幅はクリップごとに違う
    // そのまま比べると足の高さの違いの影響が大きく、ずらしても一致の度合いがほとんど変わらないため、平均0・振幅1にそろえてから比べる
    const auto normalize = [](std::array<float, SAMPLES>& wave)
    {
        float mean = 0.0f;
        for (float value : wave)
            mean += value;
        mean /= static_cast<float>(SAMPLES);
        float variance = 0.0f;
        for (float& value : wave)
        {
            value -= mean;
            variance += value * value;
        }
        const float deviation = std::sqrt(variance / static_cast<float>(SAMPLES));
        if (deviation < 0.0001f)
            return 0.0f;
        for (float& value : wave)
            value /= deviation;
        return deviation;
    };
    std::array<float, 8> amplitude{};
    for (size_t index = 0; index < m_blendSpaceClips.size(); ++index)
    {
        if (m_blendSpaceClips[index].animation != nullptr)
            amplitude[index] = normalize(lift[index]);
    }

    // 全位相のずらし量を試し、前向き歩きの波形との相関が最大になるずらし量を選ぶ
    for (size_t index = 1; index < m_blendSpaceClips.size(); ++index)
    {
        if (m_blendSpaceClips[index].animation == nullptr || amplitude[index] <= 0.0f)
            continue;
        float bestCorrelation = -1.0e9f;
        int bestOffset = 0;
        for (int offset = 0; offset < SAMPLES; ++offset)
        {
            float correlation = 0.0f;
            for (int i = 0; i < SAMPLES; ++i)
                correlation += lift[0][i] * lift[index][(i + offset) % SAMPLES];
            if (correlation > bestCorrelation)
            {
                bestCorrelation = correlation;
                bestOffset = offset;
            }
        }
        // 波形が似ていない (足の上げ下げがはっきりしない) クリップは、ずらすとかえって足並みが崩れるため、相関が弱いものはずらさない
        // 正規化した波形どうしの相関は -SAMPLES〜SAMPLES の範囲に収まる
        if (bestCorrelation < 0.35f * static_cast<float>(SAMPLES))
            continue;
        m_blendSpaceClips[index].phaseOffset =
            static_cast<float>(bestOffset) / static_cast<float>(SAMPLES);
    }

    //--------------------------------------------------------------
    // 止まるときと歩き出すときに足が大きく動かないよう、両足が揃う位相を求める
    //--------------------------------------------------------------
    // 立ち姿から歩き出すときの位相は、前向き歩きで両足が揃う瞬間にする。脚を開いた位相から始めると、混ぜ始めに足が大きく動くため
    //
    // この位相の姿勢を、立ち止まった脚の姿勢としてそのまま使うことはできない
    // 実測では、歩きクリップの足は全位相で骨の初期姿勢より4〜12単位高い位置にある (クリップは腰が沈む前提で作られているが、ここでは腰を動かしていない)
    // 立ち姿に使うと、止まるたびにプレイヤーが約1単位浮いて見える
    // 接地の基準は骨の初期姿勢の足なので、止まりきった姿勢は骨の初期姿勢に合わせる
    std::array<Vector3, SAMPLES> footDifference{};
    float closest = 1.0e9f;
    for (int i = 0; i < SAMPLES; ++i)
    {
        const float phase = static_cast<float>(i) / static_cast<float>(SAMPLES);
        const auto pose = mesh.SampleLocalPose(reference, phase, legBones);
        footDifference[i] = leftFootAt(pose) - rightFootAt(pose);
        const float gap = footDifference[i].Length();
        if (gap < closest)
        {
            closest = gap;
            m_locomotionStopPhase = phase;
        }
    }
    m_locomotionStopPhaseAlt = m_locomotionStopPhase;

    // 両足が揃う瞬間は1周期に2回ある (左足が右足を前後に追い越すときと、その逆)
    // 足の間が最も狭い位相だけでは1回しか求まらず、2回目を次に狭い位相で探すと、騎士の歩きでは1回目から0.28周期しか離れていない位相が選ばれる (実測。本来はほぼ半周期離れる)
    //
    // そのため、前後に追い越す瞬間を直接探す
    // 左右の足の差のうち、1周期で最も大きく変わる向きが前後の向きになる (横の開きはほとんど変わらない)。その向きの成分が0をまたぐ位相が追い越す瞬間である
    Vector3 meanDifference(0.0f, 0.0f, 0.0f);
    for (const Vector3& difference : footDifference)
        meanDifference += difference;
    meanDifference /= static_cast<float>(SAMPLES);
    // 差の散らばりが最も大きい向きを、3x3 の共分散行列のべき乗法で求める
    float covariance[3][3] = {};
    for (const Vector3& difference : footDifference)
    {
        const float v[3] = {
            difference.x - meanDifference.x, difference.y - meanDifference.y, difference.z - meanDifference.z };
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c)
                covariance[r][c] += v[r] * v[c];
    }
    Vector3 strideAxis(1.0f, 1.0f, 1.0f);
    for (int iteration = 0; iteration < 32; ++iteration)
    {
        const Vector3 next(
            covariance[0][0] * strideAxis.x + covariance[0][1] * strideAxis.y + covariance[0][2] * strideAxis.z,
            covariance[1][0] * strideAxis.x + covariance[1][1] * strideAxis.y + covariance[1][2] * strideAxis.z,
            covariance[2][0] * strideAxis.x + covariance[2][1] * strideAxis.y + covariance[2][2] * strideAxis.z);
        if (next.Length() < 1.0e-8f)
            break;
        strideAxis = next;
        strideAxis.Normalize();
    }
    std::vector<float> crossings;
    for (int i = 0; i < SAMPLES; ++i)
    {
        const int next = (i + 1) % SAMPLES;
        const float a = (footDifference[i] - meanDifference).Dot(strideAxis);
        const float b = (footDifference[next] - meanDifference).Dot(strideAxis);
        if ((a <= 0.0f && b > 0.0f) || (a >= 0.0f && b < 0.0f))
        {
            const float t = std::fabs(a - b) > 1.0e-8f ? a / (a - b) : 0.0f;
            float phase = (static_cast<float>(i) + t) / static_cast<float>(SAMPLES);
            phase -= std::floor(phase);
            crossings.push_back(phase);
        }
    }
    // 0をまたぐ回数がちょうど2回 (左右1回ずつ) の場合だけ使う。波形が乱れて回数が違うクリップは、足の間が最も狭い位相1つだけにする
    if (crossings.size() == 2)
    {
        m_locomotionStopPhase = crossings[0];
        m_locomotionStopPhaseAlt = crossings[1];
    }
    std::cout << "[Locomotion] stop phases " << m_locomotionStopPhase << " / " << m_locomotionStopPhaseAlt
        << " (crossings " << crossings.size() << ", min gap " << closest << ")" << std::endl;

    //--------------------------------------------------------------
    // 接地している足が地面を滑らないよう、1周期で進む距離を足の動きから測り直す
    //--------------------------------------------------------------
    // 腰の移動キーの先頭と末尾の差は実際の歩幅と合っておらず、その値で再生速度を合わせても接地している足が地面を滑る
    // その滑りを足の固定 (IK) で毎歩打ち消すため、固定が掛かった瞬間に足が跳んで見える
    // (実測では、足首が1フレームで0.15モデル単位動き、前後のフレームでは0.003〜0.02しか動いていなかった)
    //
    // 測るのは、接地している足が体に対して後ろへ動く速さ
    // 地面を踏んでいる間、足は地面に対して止まっているため、体から見るとちょうど移動の速さで後ろへ動く。この速さがクリップ本来の移動速度になる
    //
    // 足が前後に動く幅では測れない
    // 幅は接地している間に進む距離でしかなく、1周期の6割ほどしかないため、歩幅を小さく見積もり、クリップを本来の3.2倍の速さで再生することになる
    //
    // 接地は1周期の半分以上を占めるため、1コマあたりの移動量の中央値を取れば接地中の値が選ばれる (踏み出し中は大きく動くが、数が少ないため中央値には現れない)
    if (m_clipToWorld > 0.0f)
    {
        for (size_t index = 0; index < m_blendSpaceClips.size(); ++index)
        {
            aiAnimation* animation = m_blendSpaceClips[index].animation;
            if (animation == nullptr)
                continue;
            std::vector<Vector3> leftTrack;
            std::vector<Vector3> rightTrack;
            leftTrack.reserve(SAMPLES);
            rightTrack.reserve(SAMPLES);
            for (int i = 0; i < SAMPLES; ++i)
            {
                const auto pose = mesh.SampleLocalPose(
                    animation, static_cast<float>(i) / static_cast<float>(SAMPLES), legBones);
                leftTrack.push_back(leftFootAt(pose));
                rightTrack.push_back(rightFootAt(pose));
            }
            // 1コマあたりの水平の移動量の中央値は、接地中に足が後ろへ動く量に等しい
            const auto medianStep = [&down](const std::vector<Vector3>& track)
            {
                std::vector<float> steps;
                steps.reserve(track.size());
                for (size_t i = 0; i < track.size(); ++i)
                {
                    Vector3 difference = track[(i + 1) % track.size()] - track[i];
                    difference -= down * difference.Dot(down);
                    steps.push_back(difference.Length());
                }
                std::sort(steps.begin(), steps.end());
                return steps.empty() ? 0.0f : steps[steps.size() / 2];
            };
            // 片足だけでは、その足の接地の長さに偏るため、左右の平均を取る
            const float step =
                0.5f * (medianStep(leftTrack) + medianStep(rightTrack));
            // コマ数を掛けて、1周期で体が進む距離 (ゲーム内の単位) へ換算する
            const float measured = step * static_cast<float>(SAMPLES) * m_clipToWorld;
            if (measured > 0.01f)
                m_blendSpaceClips[index].cycleDistance = measured;
        }
    }

    m_footPhaseMeasured = true;

    //--------------------------------------------------------------
    // 攻撃から初めて戻るフレームで処理が重くならないよう、位相合わせに使う足の位置を先に作る
    //--------------------------------------------------------------
    // 位相そのものは変えない。ここで位相を合わせると歩き始めの位相が変わるため
    {
        const float savedPhase = m_blendSpacePhase;
        const std::unordered_map<std::string, Matrix4x4> restPose = {
            { m_leftLeg, mesh.GetRestLocalMatrix(m_leftLeg) } };
        ResyncLocomotionPhase(mesh, restPose);
        m_blendSpacePhase = savedPhase;
    }
}

//----------------------------------------------------------------------------
//! 直前の姿勢とクリップの最初の姿勢から、脚のずらしを作る
//----------------------------------------------------------------------------
void CCharacterAnimator::BuildLegWarp(
    const std::unordered_map<std::string, Matrix4x4>& fromPose,
    const std::unordered_map<std::string, Matrix4x4>& clipPose,
    const std::vector<std::string>& legBones,
    std::unordered_map<std::string, Matrix4x4>& outWarp)
{
    outWarp.clear();
    for (const std::string& bone : legBones)
    {
        const auto from = fromPose.find(bone);
        const auto clip = clipPose.find(bone);
        if (from == fromPose.end() || clip == clipPose.end())
            continue;
        // C = F * L0⁻¹。休止姿勢の平行移動は打ち消し合うため、残るのは回転だけ
        outWarp[bone] = from->second * clip->second.Invert();
    }
}

//----------------------------------------------------------------------------
//! ずらしを、残りの割合 (1 で全部、0 で無し) だけ姿勢へ適用する
//----------------------------------------------------------------------------
void CCharacterAnimator::ApplyLegWarp(
    const std::unordered_map<std::string, Matrix4x4>& warp,
    float amount,
    std::unordered_map<std::string, Matrix4x4>& pose)
{
    if (warp.empty() || amount <= 0.0001f)
        return;
    const float weight = std::clamp(amount, 0.0f, 1.0f);
    for (const auto& [bone, correction] : warp)
    {
        auto target = pose.find(bone);
        if (target == pose.end())
            continue;
        // 単位行列からずらしまでを球面線形補間し、残りの割合が小さいほど回転を弱める
        const Matrix4x4 partial =
            CAnimationMesh::BlendLocalMatrix(Matrix4x4::Identity, correction, weight);
        target->second = partial * target->second;
    }
}

//----------------------------------------------------------------------------
//! 脚のつなぎに何秒かけるかを、足が実際に動く距離から決める
//----------------------------------------------------------------------------
float CCharacterAnimator::LegBlendDurationFor(
    CAnimationMesh& mesh,
    const std::unordered_map<std::string, Matrix4x4>& fromPose,
    const std::unordered_map<std::string, Matrix4x4>& toPose) const
{
    constexpr float SHORTEST = 0.10f;    // 足がほとんど動かない場合のつなぎの秒数
    constexpr float LONGEST = 0.40f;     // 足が脚の長さの6割以上動く場合のつなぎの秒数
    // 脚の骨が揃っていない場合は、最短と最長の中ほどの秒数を使う
    if (m_leftLeg.empty() || m_leftKnee.empty() || m_leftFoot.empty() ||
        m_rightLeg.empty() || m_rightKnee.empty() || m_rightFoot.empty())
        return 0.24f;

    const auto distanceOf = [&](const std::string& leg,
        const std::string& knee, const std::string& foot)
    {
        return (FootPositionFromPelvis(mesh, toPose, leg, knee, foot) -
            FootPositionFromPelvis(mesh, fromPose, leg, knee, foot)).Length();
    };
    const float moved = std::max(
        distanceOf(m_leftLeg, m_leftKnee, m_leftFoot),
        distanceOf(m_rightLeg, m_rightKnee, m_rightFoot));
    // 動く距離は、休止姿勢の腰から足首までの長さに対する割合で見る。モデルを差し替えても同じ基準で判断するため
    static const std::unordered_map<std::string, Matrix4x4> emptyPose;
    const float legLength = std::max(0.001f,
        FootPositionFromPelvis(mesh, emptyPose, m_leftLeg, m_leftKnee, m_leftFoot).Length());
    // 脚の長さの6割以上動く場合は最長、ほとんど動かない場合は最短とし、その間は比例させる
    const float ratio = std::clamp(moved / legLength, 0.0f, 0.6f);
    return SHORTEST + (ratio / 0.6f) * (LONGEST - SHORTEST);
}

//----------------------------------------------------------------------------
//! 攻撃・前転から戻るときの、戻り先の脚の姿勢を返す
//----------------------------------------------------------------------------
std::unordered_map<std::string, Matrix4x4> CCharacterAnimator::LocomotionLegTargetPose(
    CAnimationMesh& mesh,
    const CharacterAnimationState& state)
{
    // 戻り先の脚は、止まっていれば待機クリップ、動いていれば移動クリップの姿勢
    //
    // 止まっているかの判断には、実際の混ぜ具合である移動の姿勢の割合 (m_locomotionPresence) を使う
    // 生の速度は使わない。技には踏み込み (ルートモーション) があり、入力が無くても速度が0にならないため、動いていると誤って判断して戻り先を取り違える
    const bool mostlyIdle = m_locomotionPresence < 0.5f;
    if (mostlyIdle)
    {
        if (m_idleAnimation == nullptr)
            return {};
        unsigned int keys = 0;
        for (unsigned int c = 0; c < m_idleAnimation->mNumChannels; ++c)
            keys = std::max(keys, m_idleAnimation->mChannels[c]->mNumRotationKeys);
        const float normalized = keys > 1
            ? m_idleFrameAccumulator / static_cast<float>(keys - 1)
            : 0.0f;
        return mesh.SampleLocalPose(m_idleAnimation, normalized, LowerBodyBones());
    }
    aiAnimation* reference = m_blendSpaceClips[0].animation;
    if (!m_footPhaseMeasured || reference == nullptr)
        return {};
    return mesh.SampleLocalPose(reference, m_blendSpacePhase, LowerBodyBones());
}

//----------------------------------------------------------------------------
//! 今の脚の姿勢に最も近い位相へ合わせ直す
//----------------------------------------------------------------------------
void CCharacterAnimator::ResyncLocomotionPhase(
    CAnimationMesh& mesh,
    const std::unordered_map<std::string, Matrix4x4>& pose)
{
    // 攻撃や前転の間、足運びの位相は進まない。戻る瞬間の脚と位相が合っていないと、補間の短い時間で足が反対側へ入れ替わる
    // 今の脚に最も近い位相へ合わせ直すと、戻り始めの足の動きが最小になる
    if (!m_footPhaseMeasured || pose.empty())
        return;
    aiAnimation* reference = m_blendSpaceClips[0].animation;
    if (reference == nullptr)
        return;

    constexpr int SAMPLES = 48;    // 1周期を等間隔に比べる位相の数
    if (m_resyncFootSamplesClip != reference || m_resyncFootSamples.size() != SAMPLES)
    {
        // 位相ごとの足の位置はクリップだけで決まるため、初回とクリップが替わったときだけ求める
        const std::vector<std::string> legBones = {
            m_leftLeg, m_leftKnee, m_leftFoot, m_rightLeg, m_rightKnee, m_rightFoot };
        m_resyncFootSamples.clear();
        m_resyncFootSamples.reserve(SAMPLES);
        for (int i = 0; i < SAMPLES; ++i)
        {
            const float phase = static_cast<float>(i) / static_cast<float>(SAMPLES);
            const auto clipPose = mesh.SampleLocalPose(reference, phase, legBones);
            m_resyncFootSamples.emplace_back(
                FootPositionFromPelvis(mesh, clipPose, m_leftLeg, m_leftKnee, m_leftFoot),
                FootPositionFromPelvis(mesh, clipPose, m_rightLeg, m_rightKnee, m_rightFoot));
        }
        m_resyncFootSamplesClip = reference;
    }

    const Vector3 left = FootPositionFromPelvis(mesh, pose, m_leftLeg, m_leftKnee, m_leftFoot);
    const Vector3 right = FootPositionFromPelvis(mesh, pose, m_rightLeg, m_rightKnee, m_rightFoot);

    float best = 1.0e9f;
    float bestPhase = m_blendSpacePhase;
    for (int i = 0; i < SAMPLES; ++i)
    {
        const float phase = static_cast<float>(i) / static_cast<float>(SAMPLES);
        const float distance =
            (m_resyncFootSamples[i].first - left).Length() +
            (m_resyncFootSamples[i].second - right).Length();
        if (distance < best)
        {
            best = distance;
            bestPhase = phase;
        }
    }
    m_blendSpacePhase = bestPhase;
}

//----------------------------------------------------------------------------
//! 方向と歩調に対応するブレンドツリーのクリップを返す。無いクリップは代用のクリップを返す
//----------------------------------------------------------------------------
const CCharacterAnimator::BlendSpaceClip& CCharacterAnimator::BlendSpaceClipOf(
    Anim::LocomotionDirection direction, Anim::LocomotionGait gait) const
{
    const auto indexOf = [](Anim::LocomotionDirection d, Anim::LocomotionGait g)
    {
        return static_cast<size_t>(d) * 2 + static_cast<size_t>(g);
    };
    const BlendSpaceClip& wanted = m_blendSpaceClips[indexOf(direction, gait)];
    if (wanted.animation != nullptr)
        return wanted;
    // 無い方向は同じ歩調の前向きのクリップで代用し、それも無い場合は前向きの歩きで代用する
    const BlendSpaceClip& forward =
        m_blendSpaceClips[indexOf(Anim::LocomotionDirection::Forward, gait)];
    return forward.animation != nullptr ? forward : m_blendSpaceClips[0];
}

//----------------------------------------------------------------------------
//! 移動のブレンドツリーで姿勢を作り、骨の行列へ適用する
//----------------------------------------------------------------------------
bool CCharacterAnimator::UpdateLocomotionBlendSpace(
    CAnimationMesh& mesh,
    BoneCombMatrix& boneComb,
    const CharacterAnimationState& state,
    float deltaSeconds,
    const std::unordered_map<std::string, Matrix4x4>* blendFromPose,
    float blendRate,
    float legBlendRate)
{
    if (!m_blendSpaceReady)
        return false;

    //--------------------------------------------------------------
    // 壁に押し戻されたときなどの1フレームだけの速度の揺れを除くため、移動の速度をなめらかにする
    //--------------------------------------------------------------
    // 体の速さには加減速が付いているため、ここでは1フレームだけの揺れを除く程度に速く追従させる
    // ゆっくり追従させると、この値で進める足運びが体に追いつかず、小刻みに押したときに足が地面を滑る
    const float actualSpeed = std::sqrt(
        state.velocityRight * state.velocityRight + state.velocityForward * state.velocityForward);
    const float follow = 1.0f - std::exp(-deltaSeconds * 25.0f);
    m_smoothedVelocityRight += (state.velocityRight - m_smoothedVelocityRight) * follow;
    m_smoothedVelocityForward += (state.velocityForward - m_smoothedVelocityForward) * follow;
    const float speed = std::sqrt(
        m_smoothedVelocityRight * m_smoothedVelocityRight +
        m_smoothedVelocityForward * m_smoothedVelocityForward);
    constexpr float MOVING_SPEED = 0.5f;    // これより遅い速さは止まっているとみなす (ゲーム内の単位/秒)
    if (speed > MOVING_SPEED)
    {
        m_lastLocomotionRight = m_smoothedVelocityRight / speed;
        m_lastLocomotionForward = m_smoothedVelocityForward / speed;
    }

    // 移動の入力を押していて、実際に進んでいる場合だけ動いているとみなす
    // 壁に向かって押し続けて進んでいない場合は止まる側にし、歩きの途中の姿勢で固まらないようにする
    const bool wantsToMove = state.moveInputKnown ? state.moveInputHeld : actualSpeed > MOVING_SPEED;
    const bool moving = wantsToMove && speed > MOVING_SPEED;

    // 立ち姿から歩き出すときは、両足が揃う位相から始め、1歩目の足を自然に出す
    // 歩きの姿勢がまだ残っているうちに押し直した場合は、前の一歩の続きから歩く。毎回同じ位相へ戻すと、歩きのモーションが毎回最初から始まるように見えるため
    // 揃う位相は2つ (左足が出る側・右足が出る側) あるため、今の位相より先にある方を選ぶ
    // 近い方を選ぶと、小刻みに押すたびに毎回同じ足から歩き出す。先にある方を選ぶと、前回踏み出した足の次の足から出るため、左右が交互になる
    if (moving && m_locomotionPresence <= 0.05f && m_footPhaseMeasured)
    {
        const auto aheadOf = [this](float target)
        {
            float d = target - m_blendSpacePhase;
            return d - std::floor(d);
        };
        m_blendSpacePhase =
            aheadOf(m_locomotionStopPhase) <= aheadOf(m_locomotionStopPhaseAlt)
            ? m_locomotionStopPhase
            : m_locomotionStopPhaseAlt;
    }

    //--------------------------------------------------------------
    // 小刻みに押しても中途半端な姿勢が続かないよう、移動の姿勢の割合を速さではなく入力で決める
    //--------------------------------------------------------------
    // 速さで決めると、小刻みに押したときに速さが上がりきらず、立ち姿と歩きが半分ずつ混ざった中途半端な姿勢が続く
    // 離した後に足を揃える位相まで踏み切ってから立ち姿へ戻すと、体が止まった後も足だけが最大で半周期以上歩き続け、入力していないのに足が動いて見える
    // そのため、足は体が実際に進んだ分だけ動かす (足運びの位相の計算)
    //
    // 切り替えが速すぎると、連打したときに姿勢が細かく行き来して乱れて見える
    // 離してもすぐには立ち姿へ戻さず猶予を置き、その間に押し直せば立ち姿を挟まずに歩き続ける。戻すときもゆっくり戻す
    constexpr float PRESENCE_IN_SECONDS = 0.15f;      // 押してから移動の姿勢になりきるまでの秒数
    constexpr float RELEASE_GRACE_SECONDS = 0.15f;    // 離してから立ち姿へ戻し始めるまでの猶予の秒数
    constexpr float PRESENCE_OUT_SECONDS = 0.25f;     // 立ち姿へ戻しきるまでの秒数
    if (moving)
    {
        m_locomotionReleaseSeconds = 0.0f;
        m_locomotionPresence = std::min(1.0f, m_locomotionPresence + deltaSeconds / PRESENCE_IN_SECONDS);
    }
    else
    {
        m_locomotionReleaseSeconds += deltaSeconds;
        if (m_locomotionReleaseSeconds > RELEASE_GRACE_SECONDS)
            m_locomotionPresence = std::max(0.0f, m_locomotionPresence - deltaSeconds / PRESENCE_OUT_SECONDS);
    }
    // 割合の出し始めと出し終わりの変化をなめらかにするため、smoothstep の曲線を通す
    const float presence = m_locomotionPresence * m_locomotionPresence * (3.0f - 2.0f * m_locomotionPresence);

    // 歩きより遅いときも歩きの姿勢にし、遅さは足運びの速さで表す
    const float gaitSpeed = std::max(speed, m_blendSpaceWalkSpeed);
    Anim::LocomotionWeights weights = Anim::ComputeLocomotionWeights(
        m_lastLocomotionRight * gaitSpeed, m_lastLocomotionForward * gaitSpeed,
        m_blendSpaceWalkSpeed, m_blendSpaceRunSpeed);
    // 移動側の重みの合計を移動の姿勢の割合に合わせ、残りを待機の重みにする
    {
        float movingTotal = 0.0f;
        for (int i = 0; i < weights.movingCount; ++i)
            movingTotal += weights.moving[i].weight;
        for (int i = 0; i < weights.movingCount; ++i)
            weights.moving[i].weight = movingTotal > 0.0001f
                ? weights.moving[i].weight / movingTotal * presence
                : 0.0f;
        weights.idle = 1.0f - presence;
    }

    // 待機では上半身だけをクリップで動かし、脚は骨の初期姿勢のままにする (全身をクリップで動かすモデルを除く)
    // この待機クリップの脚は腰が動く前提で作られており、腰を固定したまま脚を使うと、片脚が上がったままの不自然な立ち姿になる
    // 待機に脚を入れるなら、腰の上下動も一緒に入れる必要がある
    const std::vector<std::string>& upperBones = UpperBodyBones();
    std::vector<std::string> movingBones = upperBones;
    const std::vector<std::string>& lowerBones = LowerBodyBones();
    movingBones.insert(movingBones.end(), lowerBones.begin(), lowerBones.end());
    // 全身をクリップで動かすモデル (騎士) は、腰の回転もクリップから取る。位置は後で休止姿勢へ戻す
    // 騎士の構えは腰を約35度ひねった半身の姿勢で、腰を休止姿勢のままにすると剣が前を向かない
    if (m_clipsDriveWholeBody && !m_pelvis.empty())
        movingBones.push_back(m_pelvis);

    //--------------------------------------------------------------
    // 足が地面を滑らないよう、足運びの位相を実際の速さに合わせて進める
    //--------------------------------------------------------------
    // 全移動クリップで1つの正規化時間を共有する。クリップごとに別の時間で進めると、混ぜたときに右足と左足が同時に前へ出るような姿勢になる
    // 進める速さは、実際の速さを1周期で進む距離で割った値
    // 遅いときも下限を設けない。下限があると、動き出しで足が体より先に進む
    float cyclesPerSecond = 0.0f;
    if (presence > 0.0001f)
    {
        for (int i = 0; i < weights.movingCount; ++i)
        {
            const auto& entry = weights.moving[i];
            const BlendSpaceClip& clip = BlendSpaceClipOf(entry.direction, entry.gait);
            const float naturalRate = 1.0f / clip.cycleSeconds;
            float rate = clip.cycleDistance > 0.01f
                ? speed / clip.cycleDistance
                : naturalRate;
            // 異常値だけを防ぐため、クリップ本来の速さの4倍で打ち切る。上限を低くすると、ダッシュで足が滑る
            rate = std::clamp(rate, 0.0f, naturalRate * 4.0f);
            cyclesPerSecond += (entry.weight / presence) * rate;
        }
    }

    // 位相は体が実際に進んだ分だけ進める。止まりかけでも、足だけを先に進めたり、揃う位相へ戻したりしない
    // 揃う位相へ近い側から近づけると、歩き出しの加速中にも位相が後ろ向きに戻り、小刻みに押すたびに同じ姿勢へ戻る
    // 歩調 (位相を進める速さ) は少し遅れて追従させる。体の速さに完全に合わせると、連打で減速・加速を繰り返すたびに歩調が急に変わり、足の動きが落ち着かなく見える
    // 追従の速さは1秒あたり8 (時定数は約0.12秒)。この遅れの分だけ足はわずかに滑るが、加減速が短いため目立たない
    const float cadenceFollow = 1.0f - std::exp(-deltaSeconds * 8.0f);
    m_smoothedCyclesPerSecond += (cyclesPerSecond - m_smoothedCyclesPerSecond) * cadenceFollow;
    m_blendSpacePhase += m_smoothedCyclesPerSecond * deltaSeconds;
    m_blendSpacePhase -= std::floor(m_blendSpacePhase);

    //--------------------------------------------------------------
    // 待機と各方向のクリップの姿勢を、重み付き平均で1つの姿勢にまとめる
    //--------------------------------------------------------------
    // 2つずつ順に補間する。k本目を混ぜるときの比率を、k本目の重みをそれまでの重みの合計で割った値にすると、全体として重み付き平均になる
    std::unordered_map<std::string, Matrix4x4> result;
    float accumulated = 0.0f;
    const auto blendIn = [&](const std::unordered_map<std::string, Matrix4x4>& pose, float weight)
    {
        if (weight <= 0.0001f)
            return;
        if (accumulated <= 0.0f)
        {
            result = pose;
            for (const std::string& bone : movingBones)
                result.try_emplace(bone, mesh.GetRestLocalMatrix(bone));
            accumulated = weight;
            return;
        }
        const float amount = weight / (accumulated + weight);
        for (const std::string& bone : movingBones)
        {
            const auto to = pose.find(bone);
            const Matrix4x4 target = to != pose.end() ? to->second : mesh.GetRestLocalMatrix(bone);
            result[bone] = CAnimationMesh::BlendLocalMatrix(result[bone], target, amount);
        }
        accumulated += weight;
    };

    // 待機のクリップは移動中も進め続ける。止めておくと、立ち止まるたびに同じ姿勢から始まる
    // m_idlePlaybackRate は 60Hz の1更新あたりのキー数のため、経過秒数に60を掛けて進める
    m_idleFrameAccumulator += m_idlePlaybackRate * deltaSeconds * 60.0f;
    if (weights.idle > 0.0001f)
    {
        std::unordered_map<std::string, Matrix4x4> idlePose;
        if (m_idleAnimation != nullptr)
        {
            unsigned int keys = 0;
            for (unsigned int c = 0; c < m_idleAnimation->mNumChannels; ++c)
                keys = std::max(keys, m_idleAnimation->mChannels[c]->mNumRotationKeys);
            const float normalized = keys > 1
                ? m_idleFrameAccumulator / static_cast<float>(keys - 1)
                : 0.0f;
            // 全身をクリップで動かすモデル (騎士) は、待機の脚もクリップどおりにする (腰を落とした構え)
            // 体の高さは足の骨の位置から接地させるため、腰を固定したままでも足は地面に着く
            idlePose = mesh.SampleLocalPose(m_idleAnimation, normalized,
                m_clipsDriveWholeBody ? movingBones : upperBones);
        }
        blendIn(idlePose, weights.idle);
    }
    for (int i = 0; i < weights.movingCount; ++i)
    {
        const auto& entry = weights.moving[i];
        const BlendSpaceClip& clip = BlendSpaceClipOf(entry.direction, entry.gait);
        // 読み込み時に測った位相のずれを足し、どのクリップを混ぜても足の上げ下げを揃える
        float phase = m_blendSpacePhase + clip.phaseOffset;
        phase -= std::floor(phase);
        blendIn(mesh.SampleLocalPose(clip.animation, phase, movingBones), entry.weight);
    }

    // 移動・待機では、腰の位置は休止姿勢のまま使い、クリップの腰の位置は入れない
    // ただし姿勢の表には腰を入れておく。技から戻るときに、技の腰の位置からなめらかに戻す必要があるため
    // 入れないと腰だけが跳び、腰は脚の親なので、膝・足首・つま先がまとめて同じ量だけ平行移動する
    if (!m_pelvis.empty())
    {
        const Matrix4x4 restPelvis = mesh.GetRestLocalMatrix(m_pelvis);
        const auto [pelvis, inserted] = result.try_emplace(m_pelvis, restPelvis);
        if (!inserted)
        {
            // クリップから取った腰は回転だけを使い、位置は休止姿勢にする (高さは接地の処理で合わせる)
            pelvis->second._41 = restPelvis._41;
            pelvis->second._42 = restPelvis._42;
            pelvis->second._43 = restPelvis._43;
        }
    }

    // 攻撃・前転の終わりから移動・待機へ戻るときは、上半身を直前の姿勢から混ぜる
    // 脚は混ぜず、戻り始めた瞬間のずれを減らしていく。混ぜると、戻っている間だけ歩きの脚の動きが鈍って見えるため
    if (blendFromPose != nullptr && !blendFromPose->empty())
    {
        if (m_locomotionLegWarpPending)
        {
            m_locomotionLegWarpPending = false;
            BuildLegWarp(*blendFromPose, result, WarpBones(), m_locomotionLegWarp);
        }
        if (blendRate < 1.0f)
        {
            for (auto& [bone, matrix] : result)
            {
                // 脚と腰はずらし (ワープ) で扱う
                if (IsLowerBodyBone(bone) || bone == m_pelvis)
                    continue;
                const auto from = blendFromPose->find(bone);
                if (from != blendFromPose->end())
                    matrix = CAnimationMesh::BlendLocalMatrix(from->second, matrix, blendRate);
            }
        }
    }
    ApplyLegWarp(m_locomotionLegWarp, 1.0f - legBlendRate, result);
    if (legBlendRate >= 1.0f)
        m_locomotionLegWarp.clear();

    mesh.ApplyLocalPose(boneComb, result, m_idlePose);
    return true;
}

//----------------------------------------------------------------------------
//! コンボの段の設定 (再生を始める位置・再生速度・終わり) どおりにクリップを再生する
//----------------------------------------------------------------------------
void CCharacterAnimator::PlayImportedComboStep(
    aiAnimation* animation,
    const char* name,
    const Combat::PlayerComboStep& step)
{
    // 補間の開始と各種の状態の初期化は PlayImportedAttackAnimation で行い、ここでは再生位置と速さだけを上書きする
    PlayImportedAttackAnimation(
        animation,
        name,
        step.TotalSeconds(),
        step.WindupSeconds(),
        step.WindupSeconds() + step.ActiveSeconds());

    unsigned int keys = 0;
    for (unsigned int c = 0; c < animation->mNumChannels; ++c)
        keys = std::max(keys, animation->mChannels[c]->mNumRotationKeys);
    // assimp の mTicksPerSecond は double 型。値が設定されていないクリップは 30 キー/秒とみなす
    const double ticksPerSecond = animation->mTicksPerSecond > 0.0 ? animation->mTicksPerSecond : 30.0;
    const float clipSeconds = static_cast<float>(animation->mDuration / ticksPerSecond);
    if (keys < 2 || clipSeconds <= 0.0f)
        return;

    // キーはクリップの長さに等間隔で並んでいるとみなす (CAnimationMesh::ApplyAnimationToBones と同じ前提)
    const float keysPerSecond = static_cast<float>(keys - 1) / clipSeconds;
    m_importedClipKeysPerSecond = keysPerSecond;
    m_importedAnimationFrameAccumulator = step.clipStart * keysPerSecond;
    m_importedAnimationFrame = static_cast<int>(m_importedAnimationFrameAccumulator);
    // 60Hz の1更新あたりに進むキー数。Update で経過時間を掛けて進めるため、フレームレートに依存しない
    m_importedAnimationFrameRate = keysPerSecond * step.playbackRate / 60.0f;
    // 踏み込みは再生を始めた位置から数える。飛ばした溜めの分の移動は足さない
    m_rootMotionPreviousTime = std::clamp(step.clipStart / clipSeconds, 0.0f, 0.9999f);
    m_attackRootMotionScale = step.rootMotionScale;
    m_attackOffHandClipAmount = std::clamp(step.offHandClipAmount, 0.0f, 1.0f);
    m_attackSwordArmClipAmount = std::clamp(step.swordArmClipAmount, 0.0f, 1.0f);
    m_attackHipsReferenceSeconds = step.hipsReferenceSeconds;
    m_attackAnchorsPlantedFoot = step.anchorPlantedFoot;
    // 跳ぶ技は、接地の計算で体を地面へ引き下ろさない
    if (step.leavesGround)
        m_attackLeavesGround = true;
    m_attackLandSeconds = step.landSeconds;
}

//----------------------------------------------------------------------------
//! 腕に使うクリップの割合が1未満の技の間、腕の姿勢を待機の構えと混ぜる
//----------------------------------------------------------------------------
void CCharacterAnimator::DampArmsTowardGuard(CAnimationMesh& mesh, std::unordered_map<std::string, Matrix4x4>& pose)
{
    const bool dampOffHand = m_attackOffHandClipAmount < 0.999f;
    const bool dampSwordArm = m_attackSwordArmClipAmount < 0.999f;
    if ((!dampOffHand && !dampSwordArm) || m_idleAnimation == nullptr)
        return;
    if (!m_armBonesBuilt)
    {
        m_armBonesBuilt = true;
        // 上腕の親 (鎖骨・肩) も入れる。肩がクリップのまま大きく動くと、腕だけ戻しても横へ張り出す
        // ただし親が背骨・胸・首の場合は入れない。入れると体ごと待機の姿勢へ戻る
        const auto parents = mesh.GetDebugBoneParentNames();
        const auto shoulderOf = [&](const std::string& upperArm) -> std::string
        {
            const auto parent = parents.find(upperArm);
            if (parent == parents.end() || parent->second.empty() ||
                parent->second == m_spine || parent->second == m_spine01 || parent->second == m_spine02 ||
                parent->second == m_pelvis)
                return {};
            std::string lowered = parent->second;
            std::transform(lowered.begin(), lowered.end(), lowered.begin(),
                [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (lowered.find("spine") != std::string::npos || lowered.find("chest") != std::string::npos ||
                lowered.find("neck") != std::string::npos)
                return {};
            return parent->second;
        };
        const auto add = [](std::vector<std::string>& bones, const std::string& bone)
        {
            if (!bone.empty())
                bones.push_back(bone);
        };
        // 左腕 (剣を持たない方) は肩から手まで
        add(m_offHandBones, shoulderOf(m_leftArm));
        add(m_offHandBones, m_leftArm);
        add(m_offHandBones, m_leftElbow);
        add(m_offHandBones, m_leftHand);
        // 右腕 (剣を持つ方) は肩と上腕だけ。前腕と手はクリップのままにして、剣の振りを残す
        add(m_swordArmBones, shoulderOf(m_rightArm));
        add(m_swordArmBones, m_rightArm);
        std::cout << "[Animator] off-hand bones:";
        for (const std::string& bone : m_offHandBones)
            std::cout << ' ' << bone;
        std::cout << " / sword-arm root bones:";
        for (const std::string& bone : m_swordArmBones)
            std::cout << ' ' << bone;
        std::cout << std::endl;
    }

    // 待機の構えの腕には、待機クリップの今の再生位置の姿勢を使う。攻撃中は待機クリップが進まないため、技を始めた瞬間の構えになる
    unsigned int keys = 0;
    for (unsigned int c = 0; c < m_idleAnimation->mNumChannels; ++c)
        keys = std::max(keys, m_idleAnimation->mChannels[c]->mNumRotationKeys);
    float normalized = keys > 1 ? m_idleFrameAccumulator / static_cast<float>(keys - 1) : 0.0f;
    normalized -= std::floor(normalized);
    normalized = std::min(normalized, 0.9999f);
    const auto dampBones = [&](const std::vector<std::string>& bones, float clipAmount)
    {
        if (bones.empty())
            return;
        const auto guard = mesh.SampleLocalPose(m_idleAnimation, normalized, bones);
        for (const std::string& bone : bones)
        {
            const auto from = guard.find(bone);
            auto to = pose.find(bone);
            if (from == guard.end() || to == pose.end())
                continue;
            to->second = CAnimationMesh::BlendLocalMatrix(from->second, to->second, clipAmount);
        }
    };
    if (dampOffHand)
        dampBones(m_offHandBones, m_attackOffHandClipAmount);
    if (dampSwordArm)
        dampBones(m_swordArmBones, m_attackSwordArmClipAmount);
}

//----------------------------------------------------------------------------
//! 技の枠に対応する攻撃クリップを返す
//----------------------------------------------------------------------------
aiAnimation* CCharacterAnimator::GetAttackAnimation(Combat::PlayerAttackSlot slot) const
{
    const int index = static_cast<int>(slot);
    if (slot == Combat::PlayerAttackSlot::Dash)
        return m_dashAttackAnimation;
    if (index < 3)
        return m_weakAttackAnimations[index];
    if (index < 6)
        return m_heavyAttackAnimations[index - 3];
    return nullptr;
}

//----------------------------------------------------------------------------
//! 技の枠に対応する攻撃クリップを差し替える
//----------------------------------------------------------------------------
void CCharacterAnimator::SetAttackAnimation(Combat::PlayerAttackSlot slot, aiAnimation* animation)
{
    const int index = static_cast<int>(slot);
    if (slot == Combat::PlayerAttackSlot::Dash)
        m_dashAttackAnimation = animation;
    else if (index < 3)
        m_weakAttackAnimations[index] = animation;
    else if (index < 6)
        m_heavyAttackAnimations[index - 3] = animation;
}

//----------------------------------------------------------------------------
//! 再生中の技が、クリップのどこ (秒) まで進んだかを返す
//----------------------------------------------------------------------------
float CCharacterAnimator::GetPlayingAttackClipSeconds() const
{
    if (m_importedAttackAnimation == nullptr || !m_motionPlaying || m_importedClipKeysPerSecond <= 0.0f)
        return -1.0f;
    return m_importedAnimationFrameAccumulator / m_importedClipKeysPerSecond;
}

//----------------------------------------------------------------------------
//! クリップの長さ (秒) を返す
//----------------------------------------------------------------------------
float CCharacterAnimator::ClipSeconds(const aiAnimation* clip)
{
    if (clip == nullptr)
        return 0.0f;
    // assimp の mTicksPerSecond は double 型。値が設定されていないクリップは 30 キー/秒とみなす
    const double ticksPerSecond = clip->mTicksPerSecond > 0.0 ? clip->mTicksPerSecond : 30.0;
    return static_cast<float>(clip->mDuration / ticksPerSecond);
}

//----------------------------------------------------------------------------
//! 攻撃クリップを、指定した時刻 (クリップの秒) の姿勢にする
//----------------------------------------------------------------------------
bool CCharacterAnimator::PoseAttackClip(
    CAnimationMesh& mesh,
    BoneCombMatrix& boneComb,
    aiAnimation* clip,
    float clipSeconds,
    float referenceClipSeconds)
{
    const float length = ClipSeconds(clip);
    if (clip == nullptr || length <= 0.0f || m_pelvis.empty())
        return false;
    // 1.0 ちょうどを渡すと、SampleLocalPose の巻き戻しで先頭へ戻るため、手前で止める
    const auto normalized = [length](float seconds) {
        return std::clamp(seconds / length, 0.0f, 0.9999f);
    };

    // 骨の選び方は、ゲームで踏み込みのある技を再生するとき (Update) と同じ
    std::vector<std::string> bones;
    bones.reserve(m_importedAttackBones.size() + 8);
    for (const std::string& bone : m_importedAttackBones)
    {
        if (bone != m_pelvis)
            bones.push_back(bone);
    }
    for (const std::string& bone : LowerBodyBones())
    {
        if (std::find(bones.begin(), bones.end(), bone) == bones.end())
            bones.push_back(bone);
    }
    std::unordered_map<std::string, Matrix4x4> pose =
        mesh.SampleLocalPose(clip, normalized(clipSeconds), bones);
    Matrix4x4 pelvis = mesh.SampleHipsInPlace(
        clip, normalized(clipSeconds), m_pelvis, m_attackHipsRotationMode);

    // 腰の高さは、技の始まりの高さを立ち姿 (休止姿勢) へそろえ、そこからの上下動だけを残す
    const Matrix4x4 restPelvis = mesh.GetRestLocalMatrix(m_pelvis);
    const Matrix4x4 startPelvis = mesh.SampleHipsInPlace(
        clip, normalized(referenceClipSeconds), m_pelvis, m_attackHipsRotationMode);
    const float components[3] = { restPelvis._41, restPelvis._42, restPelvis._43 };
    int axis = 0;
    for (int i = 1; i < 3; ++i)
        if (std::abs(components[i]) > std::abs(components[axis]))
            axis = i;
    const auto heightOf = [axis](const Matrix4x4& matrix) {
        return axis == 0 ? matrix._41 : (axis == 1 ? matrix._42 : matrix._43);
    };
    const float offset = heightOf(restPelvis) - heightOf(startPelvis);
    if (axis == 0) pelvis._41 += offset;
    else if (axis == 1) pelvis._42 += offset;
    else pelvis._43 += offset;
    pose[m_pelvis] = pelvis;

    static const std::unordered_map<std::string, Matrix4x4> noManualPose;
    mesh.ApplyLocalPose(boneComb, pose, noManualPose);
    return true;
}

//----------------------------------------------------------------------------
//! クリップの腰の水平移動 (踏み込み) を、キャラクターから見た右・前の移動量で返す
//----------------------------------------------------------------------------
bool CCharacterAnimator::SampleRootMotion(
    const CAnimationMesh& mesh,
    aiAnimation* clip,
    float fromSeconds,
    float toSeconds,
    float scale,
    float& right,
    float& forward) const
{
    right = 0.0f;
    forward = 0.0f;
    const float length = ClipSeconds(clip);
    if (clip == nullptr || length <= 0.0f || m_pelvis.empty() || m_clipToWorld <= 0.0f)
        return false;
    const auto normalized = [length](float seconds) {
        return std::clamp(seconds / length, 0.0f, 0.9999f);
    };
    // ゲームの踏み込み (Update) と同じく、-Z が前、-X が右
    const Vector3 from = mesh.SampleBonePositionOffset(clip, normalized(fromSeconds), m_pelvis);
    const Vector3 to = mesh.SampleBonePositionOffset(clip, normalized(toSeconds), m_pelvis);
    forward = ClipForwardDelta(clip, m_pelvis, to - from) * m_clipToWorld * scale;
    right = -(to.x - from.x) * m_clipToWorld * scale;
    return true;
}

//----------------------------------------------------------------------------
//! ダッシュ攻撃 (走りながらの弱攻撃) を再生する
//----------------------------------------------------------------------------
void CCharacterAnimator::PlayDashAttackMotion()
{
    // クリップが無い場合は通常の弱攻撃の1段目で代用する
    if (m_dashAttackAnimation == nullptr)
    {
        PlayAttackMotion(1);
        return;
    }
    PlayImportedComboStep(
        m_dashAttackAnimation,
        "External dash attack / advancing leap slash",
        Combat::PlayerDashAttackStep());
    // 踏み切って跳ぶ技のため、接地の計算で足を地面の高さへ合わせない
    // 合わせると、脚を抱えた分だけ体が下がり、膝が地面につく
    m_attackLeavesGround = true;
}

//----------------------------------------------------------------------------
//! 前回取り出してから今までの踏み込みの移動量を返し、内部の値を0へ戻す
//----------------------------------------------------------------------------
bool CCharacterAnimator::ConsumeRootMotion(float& right, float& forward)
{
    right = m_pendingRootMotionRight;
    forward = m_pendingRootMotionForward;
    m_pendingRootMotionRight = 0.0f;
    m_pendingRootMotionForward = 0.0f;
    return right != 0.0f || forward != 0.0f;
}

//----------------------------------------------------------------------------
//! 被弾したときの上体ののけぞりのクリップを設定する
//----------------------------------------------------------------------------
void CCharacterAnimator::SetImpactAnimation(aiAnimation* animation)
{
    m_impactAnimation = animation;
}

//----------------------------------------------------------------------------
//! 被弾したときの上体ののけぞりを再生する
//----------------------------------------------------------------------------
void CCharacterAnimator::PlayImpactMotion()
{
    if (m_impactAnimation == nullptr)
        return;
    // 攻撃クリップと同じ上半身レイヤーの経路で再生する
    // 予兆・判定の区間は使わないため0にする。剣の軌跡と攻撃判定は戦闘システム側の攻撃状態で決まり、このモーションには関わらない
    PlayImportedAttackAnimation(m_impactAnimation, "Impact", 0.60f, 0.0f, 0.0f);
}

//----------------------------------------------------------------------------
//! 力尽きるモーションを再生し、最後の姿勢のまま止める
//----------------------------------------------------------------------------
void CCharacterAnimator::PlayDeathMotion()
{
    if (m_deathAnimation == nullptr)
        return;
    // 攻撃クリップと同じ全身の経路で再生する。脚・腰もクリップから取り、腰の水平移動は位置の移動にする
    // 被弾ののけぞりと違い、脚まで動かさないと立ったまま上体だけが倒れる
    PlayImportedAttackAnimation(m_deathAnimation, "Death", ClipSeconds(m_deathAnimation), 0.0f, 0.0f);
    m_attackRootMotionScale = m_deathRootMotionScale;
    m_hitStopSeconds = 0.0f;
    m_holdImportedLastPose = true;
}

//----------------------------------------------------------------------------
//! 弱攻撃の1段目を再生する
//----------------------------------------------------------------------------
void CCharacterAnimator::PlayAttackMotion()
{
    PlayAttackMotion(1);
}

//----------------------------------------------------------------------------
//! 弱攻撃の指定した段を再生する
//----------------------------------------------------------------------------
void CCharacterAnimator::PlayAttackMotion(int comboStep)
{
    const int profileIndex = std::clamp(comboStep, 1, 3) - 1;
    if (m_weakAttackAnimations[profileIndex] != nullptr)
    {
        static constexpr const char* names[] = {
            "External weak 1 / simple grounded slash",
            "External weak 2 / simple grounded slash",
            "External weak 3 / simple grounded slash",
        };
        // クリップ本来の長さを保ち、段ごとの再生位置・速さで再生する
        PlayImportedComboStep(
            m_weakAttackAnimations[profileIndex],
            names[profileIndex],
            Combat::PlayerComboStepOf(false, comboStep));
        return;
    }

    // 外部のクリップが無い段は、.motion ファイルの攻撃モーションを0.95秒へ詰めて使う。ファイルが無い場合は手続きで組んだモーションを使う
    BeginAttackBlend();
    struct WeakProfile
    {
        const char* name;
        const char* clip;
        float yaw;
        float pitch;
        bool overhead;
    };
    static constexpr WeakProfile profiles[] = {
        { "Weak 1 / diagonal lead", "assets/motion/sword_shield_slash.motion", -0.15f, 0.04f, false },
        { "Weak 2 / reverse cut", "assets/motion/sword_shield_slash_3.motion", -0.30f, 0.02f, false },
        { "Weak 3 / advancing finisher", "assets/motion/sword_shield_slash_4.motion", -0.10f, -0.08f, false },
    };
    const WeakProfile& profile = profiles[std::clamp(comboStep, 1, 3) - 1];
    if (LoadMotionFile(profile.clip))
    {
        NormalizeMotionTiming(0.95f);
        ApplyAttackMotionDesign(profile.name, 0.16f, 0.54f, profile.yaw, profile.pitch, profile.overhead);
    }
    else
    {
        BuildFallbackAttackComboMotion(comboStep);
        NormalizeMotionTiming(0.95f);
        ApplyAttackMotionDesign(profile.name, 0.16f, 0.54f, profile.yaw, profile.pitch, profile.overhead);
    }
    m_motionTime = 0.0f;
    m_motionLoop = false;
    m_motionPlaying = !m_motionKeys.empty();
    m_useCustomMotion = m_motionPlaying;
}

//----------------------------------------------------------------------------
//! 名前からの推測で骨を見つけた後、モデルの骨の対応表で手足と体幹の骨を決め直す
//----------------------------------------------------------------------------
void CCharacterAnimator::Initialize(const CAnimationMesh& mesh, const CharacterModelProfile& profile)
{
    Initialize(mesh);
    const auto resolve = [this, &profile](CanonicalJoint joint) {
        return FindBone(m_boneNames,
            profile.canonicalAliases[static_cast<size_t>(joint)]);
    };
    m_pelvis = resolve(CanonicalJoint::Hips);
    m_spine = resolve(CanonicalJoint::Spine);
    m_spine02 = resolve(CanonicalJoint::Chest);
    m_leftArm = resolve(CanonicalJoint::LeftUpperArm);
    m_leftElbow = resolve(CanonicalJoint::LeftLowerArm);
    m_leftHand = resolve(CanonicalJoint::LeftHand);
    m_rightArm = resolve(CanonicalJoint::RightUpperArm);
    m_rightElbow = resolve(CanonicalJoint::RightLowerArm);
    m_rightHand = resolve(CanonicalJoint::RightHand);
    m_leftLeg = resolve(CanonicalJoint::LeftUpperLeg);
    m_leftKnee = resolve(CanonicalJoint::LeftLowerLeg);
    m_leftFoot = resolve(CanonicalJoint::LeftFoot);
    m_rightLeg = resolve(CanonicalJoint::RightUpperLeg);
    m_rightKnee = resolve(CanonicalJoint::RightLowerLeg);
    m_rightFoot = resolve(CanonicalJoint::RightFoot);
    // 次の骨は、対応表に別名が書かれているモデルだけ決め直す。書かれていないモデルは Initialize(mesh) の名前からの推測のまま
    const auto resolveIfListed = [&resolve, &profile](CanonicalJoint joint, std::string& bone) {
        if (profile.canonicalAliases[static_cast<size_t>(joint)].empty())
            return;
        const std::string found = resolve(joint);
        if (!found.empty())
            bone = found;
    };
    resolveIfListed(CanonicalJoint::Spine1, m_spine01);
    resolveIfListed(CanonicalJoint::LeftToe, m_leftToe);
    resolveIfListed(CanonicalJoint::RightToe, m_rightToe);

    // クリップを適用する骨の一覧は、骨の名前が決まってから作り直す
    m_clipsDriveWholeBody = profile.clipsDriveWholeBody;
    m_extraLowerBodyBones = profile.extraLowerBodyBones;
    m_lowerBodyBonesCache.clear();
    m_upperBodyBonesCache.clear();
    m_warpBonesCache.clear();
    m_skeletonBones.clear();
    // 履歴の骨の名前も、決め直した背骨の骨から作り直す
    m_trunkHistory.clear();
    m_trunkHistoryCount = 0;
    if (m_clipsDriveWholeBody && !m_pelvis.empty())
    {
        // 骨の一覧 (GetBoneNames) には、骨以外のノード (RootNode・Armature・メッシュのノード) も入っている
        // それらへクリップの姿勢を入れると、クリップに無いノードが単位行列になり、アーマチュアの倍率 (FBX のセンチメートルからの100倍) が消えて体が1/100へ縮む
        // そのため、腰 (pelvis) の子孫だけを骨とみなす
        const std::unordered_map<std::string, std::string> parents = mesh.GetDebugBoneParentNames();
        for (const std::string& bone : m_boneNames)
        {
            std::string current = bone;
            for (int depth = 0; depth < 64 && !current.empty(); ++depth)
            {
                if (current == m_pelvis)
                {
                    if (bone != m_pelvis)
                        m_skeletonBones.push_back(bone);
                    break;
                }
                const auto parent = parents.find(current);
                current = parent != parents.end() ? parent->second : std::string();
            }
        }
    }
    if (m_clipsDriveWholeBody)
    {
        // 攻撃クリップも、脚と腰以外のすべての骨へ適用する
        // 名前の部分一致で脚・指・剣を外す方法は Mixamo の命名に合わせたもので、ほかのリグでは脚の付け根や指を外し損ねるため
        m_importedAttackBones = UpperBodyBones();
        std::cout << "[Player] whole-body clips: upper=" << UpperBodyBones().size()
            << " lower=" << LowerBodyBones().size() << " (";
        for (const std::string& bone : UpperBodyBones())
            std::cout << bone << ' ';
        std::cout << ")" << std::endl;
    }
    if (!profile.useLegacyMotionFiles)
    {
        // Sword and Shield Pack 用の姿勢ファイルは、骨格が違うモデルでは崩れた姿勢になるため使わない
        m_idlePose.clear();
        m_seatedPose.clear();
    }
    // 骨の役割は名前から決めているため、別のリグに差し替えたときに確かめられるよう、決まった骨の名前をログへ出力する
    std::cout << "[Player] bones pelvis=" << m_pelvis << " spine=" << m_spine << "/" << m_spine01 << "/" << m_spine02
        << " armR=" << m_rightArm << "/" << m_rightElbow << "/" << m_rightHand
        << " armL=" << m_leftArm << "/" << m_leftElbow << "/" << m_leftHand
        << " legL=" << m_leftLeg << "/" << m_leftKnee << "/" << m_leftFoot << "/" << m_leftToe
        << " legR=" << m_rightLeg << "/" << m_rightKnee << "/" << m_rightFoot << "/" << m_rightToe << std::endl;
}

//----------------------------------------------------------------------------
//! 強攻撃の1段目を再生する
//----------------------------------------------------------------------------
void CCharacterAnimator::PlayHeavyAttackMotion()
{
    PlayHeavyAttackMotion(1);
}

//----------------------------------------------------------------------------
//! 強攻撃の指定した段を再生する
//----------------------------------------------------------------------------
void CCharacterAnimator::PlayHeavyAttackMotion(int comboStep)
{
    const int profileIndex = std::clamp(comboStep, 1, 3) - 1;
    if (m_heavyAttackAnimations[profileIndex] != nullptr)
    {
        static constexpr const char* names[] = {
            "External heavy 1 / simple grounded heavy slash",
            "External heavy 2 / simple grounded heavy slash",
            "External heavy 3 / simple grounded heavy slash",
        };
        // クリップ本来の長さを保ち、段ごとの再生位置・速さで再生する
        PlayImportedComboStep(
            m_heavyAttackAnimations[profileIndex],
            names[profileIndex],
            Combat::PlayerComboStepOf(true, comboStep));
        return;
    }

    // 外部のクリップが無い段は、.motion ファイルの攻撃モーションを1.10秒へ詰めて使う。ファイルが無い場合は手続きで組んだモーションを使う
    BeginAttackBlend();
    struct HeavyProfile
    {
        const char* name;
        const char* clip;
        float yaw;
        float pitch;
        bool overhead;
    };
    static constexpr HeavyProfile profiles[] = {
        { "Heavy 1 / overhead chop", "assets/motion/sword_shield_attack.motion", -0.15f, 0.34f, true },
        { "Heavy 2 / committed sweep", "assets/motion/sword_shield_attack_2.motion", -0.35f, 0.14f, false },
        { "Heavy 3 / finishing cleave", "assets/motion/sword_shield_attack_3.motion", -0.15f, 0.42f, true },
    };
    const HeavyProfile& profile = profiles[std::clamp(comboStep, 1, 3) - 1];
    if (LoadMotionFile(profile.clip))
    {
        NormalizeMotionTiming(1.10f);
        ApplyAttackMotionDesign(profile.name, 0.20f, 0.62f, profile.yaw, profile.pitch, profile.overhead);
    }
    else
    {
        BuildFallbackHeavyComboMotion(comboStep);
        NormalizeMotionTiming(1.10f);
        ApplyAttackMotionDesign(profile.name, 0.20f, 0.62f, profile.yaw, profile.pitch, profile.overhead);
    }
    m_motionTime = 0.0f;
    m_motionLoop = false;
    m_motionPlaying = !m_motionKeys.empty();
    m_useCustomMotion = m_motionPlaying;
}

//----------------------------------------------------------------------------
//! 攻撃が当たったときにモーションを止める時間を設定する
//----------------------------------------------------------------------------
void CCharacterAnimator::TriggerHitStop(float seconds)
{
    // 長いほうを残し、1回で止める時間は0.20秒までにする
    m_hitStopSeconds = std::max(m_hitStopSeconds, std::clamp(seconds, 0.0f, 0.20f));
}

//----------------------------------------------------------------------------
//! 直前の姿勢から攻撃の姿勢へつなぐ準備をする
//----------------------------------------------------------------------------
void CCharacterAnimator::BeginAttackBlend()
{
    // 脚のつなぎの長さと腰の高さのずらし量は、クリップの最初の姿勢を見てから決める
    m_attackLegBlendPending = true;
    m_attackHipsOffsetPending = true;
    m_attackLowerBodyPending = true;
    // 既定は地面を離れない技。離れる技 (ダッシュ攻撃) だけ、この後で true にする
    m_attackAnchorsPlantedFoot = false;
    m_attackLeavesGround = false;
    m_attackLandSeconds = -1.0f;
    m_attackBlendFromPose = m_lastRenderedPose;
    m_attackBlendTime = 0.0f;
    m_locomotionBlendActive = false;
    // 前転の途中で次の技や被弾のモーションへ移ったときに、前転へ引き継いだ勢いを持ち越さない
    m_dodgeInertiaPending = false;
    m_dodgeInertiaVelocities.clear();
    // PlayAttackMotion の時点では mesh を受け取れないため、実際の今の姿勢は次の Update で取得する
    // 次の Update で取得すると、歩行中の上半身の姿勢を補間の開始側として正確に使える
    m_attackBlendPending = true;
}

//----------------------------------------------------------------------------
//! 読み込んだクリップを攻撃の経路で再生する
//----------------------------------------------------------------------------
void CCharacterAnimator::PlayImportedAttackAnimation(
    aiAnimation* animation,
    const char* name,
    float duration,
    float windupEnd,
    float activeEnd)
{
    BeginAttackBlend();
    m_holdImportedLastPose = false;
    m_importedForceFullBody = false;
    m_importedAttackAnimation = animation;
    // 次の値は、技 (コンボの段) として再生するときだけ PlayImportedComboStep で設定し直される
    m_importedClipKeysPerSecond = 0.0f;
    m_attackOffHandClipAmount = 1.0f;
    m_attackSwordArmClipAmount = 1.0f;
    m_attackHipsReferenceSeconds = -1.0f;
    m_attackAnchorsPlantedFoot = false;
    // 踏み込みはクリップの先頭から数える。前の攻撃の残りは持ち越さない
    m_rootMotionPreviousTime = 0.0f;
    m_pendingRootMotionRight = 0.0f;
    m_pendingRootMotionForward = 0.0f;
    m_importedAnimationFrame = 0;
    m_importedAnimationFrameAccumulator = 0.0f;
    unsigned int maxRotationKeys = 0;
    for (unsigned int channel = 0; channel < animation->mNumChannels; ++channel)
        maxRotationKeys = std::max(
            maxRotationKeys,
            animation->mChannels[channel]->mNumRotationKeys);
    // 60Hz の1更新あたりに進むキー数。クリップ全体を duration 秒で再生する速さにする
    if (maxRotationKeys > 1 && duration > 0.0f)
    {
        m_importedAnimationFrameRate = static_cast<float>(maxRotationKeys - 1) /
            (duration * 60.0f);
    }
    else
    {
        m_importedAnimationFrameRate = 0.0f;
    }
    m_motionTime = 0.0f;
    m_motionDuration = duration;
    m_attackWindupEnd = windupEnd;
    m_attackActiveEnd = activeEnd;
    m_attackMotionName = name;
    m_attackMotionFilename = name;
    m_motionLoop = false;
    m_motionPlaying = true;
    // 読み込んだクリップでも、歩行の姿勢から攻撃の姿勢へ0.10秒でクロスフェードする
    m_attackBlendDuration = 0.10f;
    // 読み込んだクリップは名前の一致する Mixamo の骨へ直接適用し、手作業で作る .motion の姿勢のレイヤーは通さない
    m_useCustomMotion = false;
    m_importedAttackPose = false;
}

//----------------------------------------------------------------------------
//! 回避の前転を再生する
//----------------------------------------------------------------------------
void CCharacterAnimator::PlayDodgeMotion()
{
    // 攻撃クリップを解除すると、技の途中だったかが分からなくなるため、先に調べる
    const bool interruptsAttack = GetPlayingAttackClipSeconds() >= 0.0f;
    // 回避は読み込んだ攻撃クリップの再生を中断できる
    // 攻撃クリップを先に解除し、攻撃の再生の処理で回避モーションが上書きされないようにする
    m_importedAttackAnimation = nullptr;
    m_importedAnimationFrame = 0;
    m_importedAnimationFrameAccumulator = 0.0f;
    // 取り出されていない踏み込みを回避へ持ち越さない。持ち越すと回避の移動に足される
    m_pendingRootMotionRight = 0.0f;
    m_pendingRootMotionForward = 0.0f;
    m_attackBlendPending = false;
    m_locomotionBlendActive = false;
    if (m_dodgeAnimation != nullptr)
    {
        // 前転のクリップを、力尽きるモーションと同じ経路で全身へ再生する
        // クリップはその場で回る形で、回避の移動はゲーム側で行うため、腰の水平移動は位置の移動にしない
        // 跳び込む前転で体が地面から離れるため、接地の計算で体を地面の高さへ合わせない (m_attackLeavesGround)
        m_dodgeMotion = false;
        m_hitStopSeconds = 0.0f;
        PlayImportedAttackAnimation(
            m_dodgeAnimation, "Dodge", Combat::Tuning::PLAYER_DODGE_CLIP_SECONDS, 0.0f, 0.0f);
        m_attackRootMotionScale = 0.0f;
        m_attackLeavesGround = true;
        m_attackLandSeconds = -1.0f;
        // 腰の高さは、立ち姿で始まるクリップの先頭を基準にする
        // 始めた瞬間の高さを基準にすると、起き上がる前のしゃがんだ姿勢から次の前転へ移ったときに前転全体が下がり、続けるたびに下がり幅が積み重なる
        // 下がった分は接地の計算で体ごと持ち上げて補われるため、腰の高さが戻る前転の後に、体が持ち上げた分だけ床から浮く
        m_attackHipsReferenceSeconds = 0.0f;
        m_importedForceFullBody = true;
        // 移動からの前転には引き継がない。歩き・走りの胴体の揺れは足運びに合わせた往復の動きで、前転へ続く勢いではないため
        m_dodgeInertiaPending = interruptsAttack;
        return;
    }
    BuildFallbackDodgeMotion();
    // 回避を始めた瞬間の姿勢 (腕の構え) は、mesh を受け取れる次の Update で保存する
    m_dodgeBasePosePending = true;
    m_motionTime = 0.0f;
    m_motionLoop = false;
    m_motionPlaying = !m_motionKeys.empty();
    m_useCustomMotion = m_motionPlaying;
}

//----------------------------------------------------------------------------
//! 最後に表示した胴体の姿勢を履歴へ加える。骨の行列を書き換える前に呼ぶ
//----------------------------------------------------------------------------
void CCharacterAnimator::RecordTrunkPose(const CAnimationMesh& mesh, float deltaSeconds)
{
    // 時間が進まない更新では姿勢も変わらない。履歴へ加えると、動いている途中でも角速度が 0 になる
    if (deltaSeconds <= 0.0001f)
        return;
    if (m_trunkHistory.empty())
    {
        for (const std::string& bone : { m_spine, m_spine01, m_spine02 })
        {
            const bool duplicated = std::any_of(m_trunkHistory.begin(), m_trunkHistory.end(),
                [&bone](const TrunkBoneHistory& entry) { return entry.bone == bone; });
            if (!bone.empty() && !duplicated)
                m_trunkHistory.push_back({ bone });
        }
    }
    for (TrunkBoneHistory& entry : m_trunkHistory)
    {
        entry.older = entry.latest;
        mesh.GetBoneLocalMatrix(entry.bone, entry.latest);
    }
    m_trunkIntervalSeconds = m_trunkLastStepSeconds;
    m_trunkLastStepSeconds = deltaSeconds;
    m_trunkHistoryCount = std::min(m_trunkHistoryCount + 1, 2);
}

//----------------------------------------------------------------------------
//! .motion ファイルの攻撃モーションを読み込む。読み込めない場合は手続きで組んだ攻撃モーションにする
//----------------------------------------------------------------------------
bool CCharacterAnimator::LoadMotionFile(const std::string& filename)
{
    m_motionFilename = filename;
    const bool loaded = LoadMotion(filename);
    if (!loaded)
    {
        m_importedAttackPose = false;
        BuildFallbackAttackMotion();
    }
    return loaded;
}

//----------------------------------------------------------------------------
//! 状態に合わせてモーションを進め、骨の行列を更新する
//----------------------------------------------------------------------------
void CCharacterAnimator::Update(
    CAnimationMesh& mesh,
    BoneCombMatrix& boneComb,
    const CharacterAnimationState& state)
{
    const float deltaSeconds = std::clamp(state.deltaSeconds, 0.0f, 0.1f);
    const float frameScale = deltaSeconds * 60.0f;    // 60Hz の1更新を1とした経過時間

    // ヒットストップの間も記録する。止まって見えている姿勢から前転へ移るときに、止まる前の勢いを使わないため
    RecordTrunkPose(mesh, deltaSeconds);

    //--------------------------------------------------------------
    // 剣が当たった瞬間が分かるよう、ヒットストップの間は姿勢を止める
    //--------------------------------------------------------------
    if (m_hitStopSeconds > 0.0f)
    {
        // 数回の固定更新の間、姿勢を完全に止め、剣がすり抜けて見えず接触の瞬間が分かるようにする
        m_hitStopSeconds = std::max(0.0f, m_hitStopSeconds - deltaSeconds);
        if (m_useCustomMotion && !m_motionKeys.empty())
        {
            std::unordered_map<std::string, Matrix4x4> deltas;
            EvaluateCustomMotion(m_motionTime, deltas);
            const bool useIdleBase = !m_importedAttackPose;
            std::unordered_map<std::string, Matrix4x4> pose =
                useIdleBase ? m_idlePose : std::unordered_map<std::string, Matrix4x4>{};
            for (const auto& [boneName, delta] : deltas)
            {
                if (useIdleBase)
                {
                    const auto idle = m_idlePose.find(boneName);
                    pose[boneName] = idle != m_idlePose.end()
                        ? delta * idle->second
                        : delta;
                }
                else
                    pose[boneName] = delta;
            }
            // 読み込んだ攻撃クリップで、隠している装備が表示されないようにする
            // 剣だけで戦う設定では待機の姿勢で盾を隠しているため、攻撃の姿勢にも同じ指定を引き継ぐ
            if (m_importedAttackPose)
            {
                for (const auto& [boneName, hiddenPose] : m_idlePose)
                {
                    if (NormalizeBoneName(boneName).find("shield") != std::string::npos)
                        pose[boneName] = hiddenPose;
                }
            }
            mesh.UpdateManualPose(boneComb, pose);
        }
        return;
    }

    //--------------------------------------------------------------
    // 読み込んだクリップ (攻撃・被弾・回避・力尽きる) を、上半身と脚に分けて再生する
    //--------------------------------------------------------------
    if (m_importedAttackAnimation != nullptr)
    {
        if (m_motionPlaying && (m_motionTime < m_motionDuration || m_holdImportedLastPose))
        {
            if (m_attackBlendPending)
            {
                // 直前の Update で確定した歩行・走行のローカル姿勢を保存する
                // 補間の開始側には上半身の姿勢だけを使い、下半身はこのフレームの移動クリップをそのまま適用して、歩行の接地を崩さない
                m_attackBlendFromPose = mesh.CaptureCurrentLocalPose();
                m_attackBlendPending = false;
                m_attackBlendTime = 0.0f;
                if (m_dodgeInertiaPending && m_trunkHistoryCount >= 2)
                {
                    for (const TrunkBoneHistory& entry : m_trunkHistory)
                        m_dodgeInertiaVelocities[entry.bone] = DodgeInertia::AngularVelocity(
                            entry.older, entry.latest, m_trunkIntervalSeconds);
                }
                m_dodgeInertiaPending = false;
            }

            // 外部のクリップはプレイヤーと同じ Mixamo の骨格を使うため、名前の一致する体のチャンネルを適用する。移動はゲーム側で管理するため、ルートの平行移動は取り込まない
            // 攻撃クリップは1秒前後に30キー程度しか無く、補間しないとキーの切り替わりがそのまま段差として見えるため、累積値の小数部を渡してキー間を補間する
            const float attackFrameFraction = m_importedAnimationFrameAccumulator -
                std::floor(m_importedAnimationFrameAccumulator);

            // 上半身に攻撃、下半身に移動のクリップを重ねる (レイヤー合成)
            //
            // 攻撃クリップの脚をそのまま使うと、腰 (hips) を固定しているため、脚が開いて座り込んだ姿勢になる
            // 脚を除外すると、攻撃中ずっと棒立ちになる
            // そのため、移動中の攻撃では脚を移動クリップから取る。移動クリップは腰の上下が小さく姿勢が崩れないため、脚が動き続けたまま上半身だけが攻撃になり、歩きながらの攻撃も表現できる
            // 待機クリップの脚は腰が大きく沈む前提で作られていて、腰を固定したまま適用すると宙に浮いた姿勢になるため、下半身には使わない
            // 脚の取り方は技の初めに決めて、終わるまで変えない
            //
            // 技には踏み込みがあり、その移動でキャラクターが歩いていると判定される瞬間がある
            // 毎フレーム state.walking で判断すると、脚の取り方が攻撃クリップから歩きクリップへ1フレームだけ入れ替わり、足がその場で跳ぶ
            // (実測では、技の最後のフレームで足首が0.41モデル単位動き、前後のフレームでは0.01〜0.02しか動いていなかった)
            if (m_attackLowerBodyPending)
            {
                m_attackLowerBodyPending = false;
                // 力尽きるモーションと回避の前転 (m_importedForceFullBody) は、脚もクリップから取る
                // 歩きを重ねると、歩きながら倒れたり転がったりするため
                m_attackLowerBodyFromLocomotion = state.walking && !m_holdImportedLastPose && !m_importedForceFullBody;
            }
            const bool useRunForAttack = state.running && m_runAnimation != nullptr;
            aiAnimation* lowerBodyAnimation = m_attackLowerBodyFromLocomotion
                ? (useRunForAttack ? m_runAnimation : m_walkAnimation)
                : nullptr;
            if (m_attackLowerBodyFromLocomotion)
            {
                m_walkFrameAccumulator += (useRunForAttack
                    ? m_runPlaybackRate
                    : m_walkPlaybackRate) * frameScale;
                m_walkFrame = static_cast<int>(m_walkFrameAccumulator);
            }
            const int lowerBodyFrame = m_walkFrame;
            const float lowerBodyFraction =
                m_walkFrameAccumulator - std::floor(m_walkFrameAccumulator);
            // 脚のつなぎの長さは、この後で攻撃クリップの最初の姿勢を見てから決まる (最長0.40秒)
            // そのため経過時間は長めの上限まで数え、実際の進み具合はつなぎの長さで割って求める
            const float attackBlendLimit = std::max(m_attackBlendDuration, 0.40f);
            float attackBlendRate = 1.0f;
            float attackLegBlendRate = 1.0f;
            if (m_attackBlendTime < attackBlendLimit)
            {
                m_attackBlendTime += deltaSeconds;
                const auto smoothRate = [this](float duration)
                {
                    const float linear = std::clamp(
                        m_attackBlendTime / std::max(duration, 0.001f), 0.0f, 1.0f);
                    return linear * linear * (3.0f - 2.0f * linear);
                };
                attackBlendRate = smoothRate(m_attackBlendDuration);
                attackLegBlendRate = smoothRate(m_attackLegBlendDuration);
            }

            //---- 立ち止まって攻撃するときに踏み込めるよう、クリップの腰の前進分だけキャラクターを前へ出す ----
            // 脚と腰の沈み込みも攻撃クリップから取る。脚を外して腰も固定すると、攻撃中は棒立ちのまま腕を振るだけで、その場から一歩も動かない
            // 脚を入れて座り込んだ姿勢になるのは、腰を固定したまま、腰が沈む前提の脚の角度だけを使う場合である
            // ここでは腰の沈み込み (割合で換算・制限なし) と回転の変化を取り込み、前後左右の移動はキャラクターの位置の移動にする。移動を腰にも残すと二重に進んで足が滑る
            const bool useRootMotion = lowerBodyAnimation == nullptr &&
                !m_pelvis.empty() && m_clipToWorld > 0.0f;
            if (useRootMotion)
            {
                unsigned int attackKeys = 0;
                for (unsigned int c = 0; c < m_importedAttackAnimation->mNumChannels; ++c)
                    attackKeys = std::max(attackKeys, m_importedAttackAnimation->mChannels[c]->mNumRotationKeys);
                // 1.0 ちょうどを渡すと、SampleLocalPose の巻き戻しで先頭へ戻るため、手前で止める
                const float attackTime = attackKeys > 1
                    ? std::clamp(m_importedAnimationFrameAccumulator / static_cast<float>(attackKeys - 1),
                        0.0f, 0.9999f)
                    : 0.0f;

                std::vector<std::string> attackBones;
                attackBones.reserve(m_importedAttackBones.size() + 8);
                for (const std::string& bone : m_importedAttackBones)
                {
                    if (bone != m_pelvis)
                        attackBones.push_back(bone);
                }
                for (const std::string& bone : LowerBodyBones())
                {
                    if (std::find(attackBones.begin(), attackBones.end(), bone) == attackBones.end())
                        attackBones.push_back(bone);
                }

                std::unordered_map<std::string, Matrix4x4> attackPose =
                    mesh.SampleLocalPose(m_importedAttackAnimation, attackTime, attackBones);
                attackPose[m_pelvis] = mesh.SampleHipsInPlace(
                    m_importedAttackAnimation, attackTime, m_pelvis, m_attackHipsRotationMode);
                DampArmsTowardGuard(mesh, attackPose);

                // 攻撃中の腰の高さは、技を始めた瞬間の高さへそろえる。クリップの中での腰の上下動 (踏み切って跳ぶ・沈み込む) はそのまま残す
                // クリップの腰の高さをそのまま使うと、クリップごとに高さの基準が違うため、攻撃に入った1フレーム目で体が3.8単位跳ね上がる (実測)
                // 高さを立ち姿に固定すると、クリップの上下動まで消え、ダッシュ攻撃が跳ばずに膝が地面につく
                // そのため、始めた瞬間の差だけを引く。基準のずれは消え、跳ぶ動きは残る
                {
                    // 高さの軸はモデルによって違うため、腰の休止姿勢で最も大きい成分を高さとみなす (このプレイヤーは親の Z 軸が上)
                    const Matrix4x4 restPelvis = mesh.GetRestLocalMatrix(m_pelvis);
                    const float components[3] = {
                        restPelvis._41, restPelvis._42, restPelvis._43 };
                    int axis = 0;
                    for (int i = 1; i < 3; ++i)
                        if (std::abs(components[i]) > std::abs(components[axis]))
                            axis = i;
                    const auto heightOf = [axis](const Matrix4x4& matrix)
                    {
                        return axis == 0 ? matrix._41 : (axis == 1 ? matrix._42 : matrix._43);
                    };
                    Matrix4x4& pelvis = attackPose[m_pelvis];
                    if (m_attackHipsOffsetPending)
                    {
                        m_attackHipsOffsetPending = false;
                        // 直前の姿勢 (歩き・待機) の腰の高さに合わせる
                        const auto previous = m_attackBlendFromPose.find(m_pelvis);
                        const float standing = previous != m_attackBlendFromPose.end()
                            ? heightOf(previous->second)
                            : heightOf(restPelvis);
                        m_attackHipsHeightOffset = standing - heightOf(pelvis);
                        m_attackHipsTransitionOffset = 0.0f;
                        m_attackHipsTransitionElapsed = 0.0f;
                        if (m_attackHipsReferenceSeconds >= 0.0f)
                        {
                            // 基準の時刻 (クリップの立ち姿) の腰を、休止姿勢の腰の高さへそろえる
                            // 技の間はクリップ本来の上下動 (跳ぶ・沈む) がそのまま出る
                            // 直前の姿勢とのつなぎ目の差は別に持ち、短い時間で 0 へ戻す (始めた瞬間に腰が跳ばない)
                            const float clipSeconds = ClipSeconds(m_importedAttackAnimation);
                            const float referenceTime = clipSeconds > 0.0f
                                ? std::clamp(m_attackHipsReferenceSeconds / clipSeconds, 0.0f, 0.9999f)
                                : 0.0f;
                            const float referenceHeight = heightOf(mesh.SampleHipsInPlace(
                                m_importedAttackAnimation, referenceTime, m_pelvis, m_attackHipsRotationMode));
                            const float clipOffset = heightOf(restPelvis) - referenceHeight;
                            m_attackHipsTransitionOffset = m_attackHipsHeightOffset - clipOffset;
                            m_attackHipsHeightOffset = clipOffset;
                        }
                    }
                    // つなぎ目の差を 0.25 秒で 0 へ戻す (なめらかに)
                    constexpr float HIPS_TRANSITION_SECONDS = 0.25f;
                    const float transitionRate = std::clamp(
                        m_attackHipsTransitionElapsed / HIPS_TRANSITION_SECONDS, 0.0f, 1.0f);
                    const float transitionLeft =
                        1.0f - transitionRate * transitionRate * (3.0f - 2.0f * transitionRate);
                    m_attackHipsTransitionElapsed += deltaSeconds;
                    const float hipsOffset = m_attackHipsHeightOffset + m_attackHipsTransitionOffset * transitionLeft;
                    if (axis == 0) pelvis._41 += hipsOffset;
                    else if (axis == 1) pelvis._42 += hipsOffset;
                    else pelvis._43 += hipsOffset;
                }

                // 攻撃の出だしは直前の姿勢 (歩き・待機) から短く補間する
                // 攻撃に入る最初のフレームで足がどれだけ動くかを測り、脚のつなぎの長さを決める
                if (m_attackLegBlendPending)
                {
                    m_attackLegBlendPending = false;
                    m_attackLegBlendDuration = m_attackBlendFromPose.empty()
                        ? 0.24f
                        : LegBlendDurationFor(mesh, m_attackBlendFromPose, attackPose);
                    // 脚は混ぜず、始めた瞬間のずれを覚えて後で減らす
                    BuildLegWarp(
                        m_attackBlendFromPose, attackPose, WarpBones(), m_attackLegWarp);
                }
                // 上半身は直前の姿勢から短く混ぜる
                if (attackBlendRate < 1.0f && !m_attackBlendFromPose.empty())
                {
                    for (auto& [bone, matrix] : attackPose)
                    {
                        // 脚と腰はずらし (ワープ) で扱う。ここで混ぜると二重に補間される
                        if (IsLowerBodyBone(bone) || bone == m_pelvis)
                            continue;
                        const auto from = m_attackBlendFromPose.find(bone);
                        if (from == m_attackBlendFromPose.end())
                            continue;
                        Matrix4x4 start = from->second;
                        // 攻撃を切り上げた前転では、胴体の開始側を直前の角速度で回し続ける。止めたままだと、剣を振る勢いが最初のフレームで消える
                        const auto velocity = m_dodgeInertiaVelocities.find(bone);
                        if (m_dodgeInertiaSettings.enabled && velocity != m_dodgeInertiaVelocities.end())
                            start = DodgeInertia::Advance(
                                start, velocity->second, m_attackBlendTime, m_dodgeInertiaSettings);
                        matrix = CAnimationMesh::BlendLocalMatrix(start, matrix, attackBlendRate);
                    }
                }
                // 脚はずらしを減らしていく。クリップの動きは最初から全部出る
                ApplyLegWarp(m_attackLegWarp, 1.0f - attackLegBlendRate, attackPose);
                if (attackLegBlendRate >= 1.0f)
                    m_attackLegWarp.clear();
                static const std::unordered_map<std::string, Matrix4x4> noManualPose;
                mesh.ApplyLocalPose(boneComb, attackPose, noManualPose);

                // 前回からの腰の水平移動を、キャラクターから見た右・前の移動量に換算して溜める
                // Mixamo のクリップは元は +Z が前、-X が右だが、読み込み時の aiProcess_ConvertToLeftHanded で Z が反転するため、ゲーム内では -Z が前、右は -X のまま
                // +Z を前として足すと、踏み込む攻撃がすべて後ろへ下がる
                // 別のプログラムで腰の移動を測るときも、同じ読み込みフラグでないと前後が逆に見える
                const Vector3 previous = mesh.SampleBonePositionOffset(
                    m_importedAttackAnimation, m_rootMotionPreviousTime, m_pelvis);
                const Vector3 current = mesh.SampleBonePositionOffset(
                    m_importedAttackAnimation, attackTime, m_pelvis);
                // 騎士のクリップは前後の軸が違うため、ClipForwardDelta で前方向の量を求める
                m_pendingRootMotionForward +=
                    ClipForwardDelta(m_importedAttackAnimation, m_pelvis, current - previous) *
                    m_clipToWorld * m_attackRootMotionScale;
                m_pendingRootMotionRight +=
                    -(current.x - previous.x) * m_clipToWorld * m_attackRootMotionScale;
                m_rootMotionPreviousTime = attackTime;
            }
            else if (lowerBodyAnimation != nullptr)
            {
                mesh.UpdateLayeredAnimation(
                    boneComb,
                    lowerBodyAnimation, lowerBodyFrame, lowerBodyFraction,
                    LowerBodyBones(), true,
                    m_importedAttackAnimation, m_importedAnimationFrame,
                    attackFrameFraction, m_importedAttackBones, false,
                    m_idlePose,
                    std::string(),
                    &m_attackBlendFromPose,
                    attackBlendRate);
            }
            else
            {
                // 下半身に使うクリップが無い場合は、上半身だけを適用する
                static const std::unordered_map<std::string, Matrix4x4> noManualPose;
                mesh.UpdateAnimationWithManualPose(
                    boneComb,
                    m_importedAttackAnimation,
                    m_importedAnimationFrame,
                    noManualPose,
                    m_importedAttackBones,
                    false,
                    attackFrameFraction,
                    &m_attackBlendFromPose,
                    attackBlendRate);
            }
            m_motionTime += deltaSeconds;
            m_importedAnimationFrameAccumulator +=
                m_importedAnimationFrameRate * frameScale;
            m_importedAnimationFrame = static_cast<int>(m_importedAnimationFrameAccumulator);
            return;
        }

        m_importedAttackAnimation = nullptr;
        m_importedAnimationFrame = 0;
        m_importedAnimationFrameAccumulator = 0.0f;
        m_attackBlendPending = false;
        // 攻撃の最後の姿勢も保存し、次の待機・歩行へ戻るときにクロスフェードする
        // 開始時だけ滑らかでも、終了時に姿勢が瞬時に切り替わると、一連の動きとして不自然になるため
        m_locomotionBlendFromPose = mesh.CaptureCurrentLocalPose();
        m_locomotionBlendTime = 0.0f;
        m_locomotionBlendActive = true;
        // 戻り先の足運びの位相を今の脚に最も近い位相へ合わせ、足の入れ替わりを防ぐ
        ResyncLocomotionPhase(mesh, m_locomotionBlendFromPose);
        // 戻りにかける時間も、足が実際に動く距離で決める
        // 技によって最後の足の開き方が違うため、一律にすると、大きく開いた技から戻るときだけ足が跳んで見える
        m_locomotionLegBlendDuration = LegBlendDurationFor(
            mesh, m_locomotionBlendFromPose, LocomotionLegTargetPose(mesh, state));
        // 戻りの脚もずらしで扱う。戻り先の姿勢はこのフレームの後半で作られるため、そのときにずらしを作る
        m_locomotionLegWarpPending = true;
        m_motionPlaying = false;
    }

    //--------------------------------------------------------------
    // 可変フレームでも再生速度と判定のタイミングがずれないよう、手続きのモーションを実時間で進める
    //--------------------------------------------------------------
    if (m_motionPlaying)
    {
        // 1/60 秒に固定して進めると、可変フレームのときに攻撃の再生速度と判定のタイミングがずれる
        m_motionTime += deltaSeconds;
        if (m_motionTime > m_motionDuration)
        {
            if (m_motionLoop)
                m_motionTime = std::fmod(m_motionTime, std::max(m_motionDuration, 0.001f));
            else
            {
                m_motionTime = m_motionDuration;
                m_motionPlaying = false;
                if (m_dodgeMotion)
                {
                    // 前転の最後の姿勢から待機・移動へ補間して戻す。戻さないと起き上がりの瞬間に姿勢が跳ぶ
                    m_locomotionBlendFromPose = mesh.CaptureCurrentLocalPose();
                    m_locomotionBlendTime = 0.0f;
                    m_locomotionBlendActive = true;
                    ResyncLocomotionPhase(mesh, m_locomotionBlendFromPose);
                    m_locomotionLegBlendDuration = LegBlendDurationFor(
                        mesh, m_locomotionBlendFromPose, LocomotionLegTargetPose(mesh, state));
                    m_locomotionLegWarpPending = true;
                }
            }
        }
    }

    //--------------------------------------------------------------
    // 攻撃・前転の終わりから移動・待機へ段差なく戻すため、戻りの補間の進み具合を求める
    //--------------------------------------------------------------
    float locomotionBlendRate = 1.0f;
    float locomotionLegBlendRate = 1.0f;
    const std::unordered_map<std::string, Matrix4x4>* locomotionBlendFromPose = nullptr;
    if (m_locomotionBlendActive)
    {
        m_locomotionBlendTime += deltaSeconds;
        const auto smoothRate = [this](float duration)
        {
            const float linear = std::clamp(
                m_locomotionBlendTime / std::max(duration, 0.001f), 0.0f, 1.0f);
            return linear * linear * (3.0f - 2.0f * linear);
        };
        locomotionBlendRate = smoothRate(m_locomotionBlendDuration);
        locomotionLegBlendRate = smoothRate(m_locomotionLegBlendDuration);
        locomotionBlendFromPose = &m_locomotionBlendFromPose;
        // 脚の補間のほうが長いため、脚の補間が終わるまで続ける
        if (locomotionLegBlendRate >= 1.0f && locomotionBlendRate >= 1.0f)
            m_locomotionBlendActive = false;
    }

    //--------------------------------------------------------------
    // 外部のクリップが無い攻撃と前転は、手続きで組んだモーションを一度だけ再生する
    //--------------------------------------------------------------
    if (m_useCustomMotion && m_motionPlaying && !m_motionKeys.empty())
    {
        std::unordered_map<std::string, Matrix4x4> deltas;
        EvaluateCustomMotion(m_motionTime, deltas);
        const bool useIdleBase = !m_importedAttackPose;
        std::unordered_map<std::string, Matrix4x4> customPose =
            useIdleBase ? m_idlePose : std::unordered_map<std::string, Matrix4x4>{};
        for (const auto& [boneName, delta] : deltas)
        {
            if (useIdleBase)
            {
                const auto idle = m_idlePose.find(boneName);
                customPose[boneName] = idle != m_idlePose.end()
                    ? delta * idle->second
                    : delta;
            }
        else
            customPose[boneName] = delta;
        }
        if (m_importedAttackPose)
        {
            for (const auto& [boneName, hiddenPose] : m_idlePose)
            {
                if (NormalizeBoneName(boneName).find("shield") != std::string::npos)
                    customPose[boneName] = hiddenPose;
            }
        }
        if (m_dodgeMotion && m_motionPlaying)
        {
            if (m_dodgeBasePosePending)
            {
                // 回避を始めた瞬間の姿勢。前転の出だしはこの姿勢から補間する
                // UpdateManualPose は休止姿勢からの差を受け取る (差 × 休止姿勢) ため、保存したローカル行列から休止姿勢を外して差へ変換する
                // そのまま渡すと休止姿勢が二重に掛かる
                m_dodgeBasePose.clear();
                for (const auto& [boneName, local] : mesh.CaptureCurrentLocalPose())
                    m_dodgeBasePose[boneName] = local * mesh.GetRestLocalMatrix(boneName).Invert();
                m_attackBlendFromPose = m_dodgeBasePose;
                m_attackBlendTime = 0.0f;
                m_dodgeBasePosePending = false;
            }
            // 肩から先は構えたまま転がる
            // 前転のキーの腕の値は休止姿勢 (T ポーズ) からの差のため、使うと両腕を横へ広げた形になる
            for (const auto& [boneName, basePose] : m_dodgeBasePose)
            {
                const std::string normalized = NormalizeBoneName(boneName);
                // 全身をクリップで動かすモデル (騎士) は、前転のキーが無い骨をすべて構えのまま保つ
                // 名前で選ぶと、手首 (wristr、剣の骨の親)・鎖骨 (chestR)・指が漏れて休止姿勢へ戻り、剣の向きが崩れて丸めた体の中へ埋まる
                const bool holdForWholeBody = m_clipsDriveWholeBody &&
                    std::find(m_skeletonBones.begin(), m_skeletonBones.end(), boneName) != m_skeletonBones.end() &&
                    m_motionKeys.find(boneName) == m_motionKeys.end();
                if (holdForWholeBody ||
                    normalized.find("shoulder") != std::string::npos ||
                    normalized.find("arm") != std::string::npos ||
                    normalized.find("hand") != std::string::npos)
                {
                    customPose[boneName] = basePose;
                }
            }
        }
        if (m_motionPlaying && m_attackBlendTime < m_attackBlendDuration)
        {
            m_attackBlendTime += deltaSeconds;
            const float linearBlend = std::clamp(
                m_attackBlendTime / std::max(m_attackBlendDuration, 0.001f),
                0.0f,
                1.0f);
            const float blend = linearBlend * linearBlend * (3.0f - 2.0f * linearBlend);
            for (auto& [boneName, targetPose] : customPose)
            {
                const auto from = m_attackBlendFromPose.find(boneName);
                if (from != m_attackBlendFromPose.end())
                    targetPose = BlendLocalPose(from->second, targetPose, blend);
            }
        }
        m_lastRenderedPose = customPose;
        mesh.UpdateManualPose(boneComb, customPose);
        return;
    }

    //--------------------------------------------------------------
    // 移動のブレンドツリーが使える場合は、待機と移動のクリップを速度に応じて混ぜる
    //--------------------------------------------------------------
    // 待機・歩き・走りと、ロックオン中の横歩き・後ろ歩きを混ぜる。ブレンドツリーが設定されていない場合は、この後の歩き・走りの切り替えを使う
    if (!state.jumping &&
        UpdateLocomotionBlendSpace(
            mesh, boneComb, state, deltaSeconds, locomotionBlendFromPose,
            locomotionBlendRate, locomotionLegBlendRate))
    {
        return;
    }

    //--------------------------------------------------------------
    // ブレンドツリーが無い場合は、歩きと走りのクリップを切り替えて再生する
    //--------------------------------------------------------------
    const bool useRunAnimation = state.running && m_runAnimation != nullptr;
    aiAnimation* locomotionAnimation = useRunAnimation ? m_runAnimation : m_walkAnimation;
    if (state.walking && locomotionAnimation != nullptr)
    {
        // ダウンロードした移動クリップはプレイヤーと同じ Mixamo の骨格を使う
        // 脚に加えて背骨と腕も適用するが、Hips・手・指は除外する。Hips には元データのルートの移動が含まれ、手はプレイヤー側の剣の握りを保つため
        const std::vector<std::string>& walkUpperBones = UpperBodyBones();
        m_walkFrameAccumulator += (useRunAnimation
            ? m_runPlaybackRate
            : m_walkPlaybackRate) * frameScale;
        m_walkFrame = static_cast<int>(m_walkFrameAccumulator);
        // 歩き・走りも1キーずつ切り替えると動きが途切れて見えるため、キー間を補間する
        const float walkFrameFraction =
            m_walkFrameAccumulator - std::floor(m_walkFrameAccumulator);
        // 歩行・走行は1本のクリップで上半身と下半身を動かす
        // 腰の平行移動は取り込まない。歩行クリップは腰の上下が小さく、取り込まなくても姿勢が崩れないため
        std::vector<std::string> walkBones = walkUpperBones;
        const std::vector<std::string>& walkLowerBones = LowerBodyBones();
        walkBones.insert(
            walkBones.end(), walkLowerBones.begin(), walkLowerBones.end());
        mesh.UpdateAnimationWithManualPose(
            boneComb, locomotionAnimation, m_walkFrame, m_idlePose, walkBones,
            true, walkFrameFraction, locomotionBlendFromPose, locomotionBlendRate);
        return;
    }
    if (!state.walking)
    {
        m_walkFrame = 0;
        m_walkFrameAccumulator = 0.0f;
    }

    //--------------------------------------------------------------
    // 腕を下げた棒立ちに見えないよう、立ち止まっている間は待機クリップを再生する
    //--------------------------------------------------------------
    // 静止姿勢に背骨の呼吸を加えるだけでは棒立ちに見えるため、専用のクリップで構えと重心の揺れがある待機にする
    // ジャンプ中はこの後の手続きの姿勢 (腕を上げるなど) を使うため対象外
    if (!state.walking && !state.jumping && m_idleAnimation != nullptr)
    {
        const std::vector<std::string>& idleBones = UpperBodyBones();
        m_idleFrameAccumulator += m_idlePlaybackRate * frameScale;
        m_idleFrame = static_cast<int>(m_idleFrameAccumulator);
        const float idleFrameFraction =
            m_idleFrameAccumulator - std::floor(m_idleFrameAccumulator);
        // 待機中は脚を動かさず、上半身だけへ待機クリップを適用する
        // 待機クリップの脚は腰が大きく沈む前提で作られており、腰を固定したまま脚だけ適用すると、宙に浮いて足をばたつかせたように見える
        mesh.UpdateAnimationWithManualPose(
            boneComb, m_idleAnimation, m_idleFrame, m_idlePose, idleBones,
            true, idleFrameFraction, locomotionBlendFromPose, locomotionBlendRate);
        return;
    }

    //--------------------------------------------------------------
    // クリップが無い場合とジャンプ中は、手続きで組んだ姿勢を使う
    //--------------------------------------------------------------
    const float phase = std::sinf(state.motionTime * 7.0f);
    // パラディンは重い鎧のキャラクターのため、腰の大きな振りと膝・足首のねじりを抑え、ウェイト付きのマントや装甲が裂けて見えないようにする
    // 足どうしが離れる範囲は残し、歩幅は読み取りやすくする
    const float armSwing = state.walking ? phase * 0.30f : 0.0f;
    const float legSwing = state.walking ? -phase * 0.38f : 0.0f;
    const float leftKneeSwing = state.walking ? std::max(0.0f, phase) * 0.24f : 0.0f;
    const float rightKneeSwing = state.walking ? std::max(0.0f, -phase) * 0.24f : 0.0f;
    const float footSwing = state.walking ? phase * 0.20f : (state.jumping ? -0.2f : 0.0f);
    const float armRaise = state.jumping ? 0.75f : 0.0f;
    // 待機の姿勢は控えめにする。バインドポーズの下半身が安定しているため、背骨に小さな呼吸だけを加え、脚や足を回すキーは使わない
    const float idleBreath = (!state.walking && !state.jumping)
        ? std::sinf(state.motionTime * 2.2f) * 0.018f
        : 0.0f;
    std::unordered_map<std::string, Matrix4x4> deltas;
    SetRotation(deltas, m_spine, Matrix4x4::CreateRotationX(idleBreath));
    SetRotation(deltas, m_spine01, Matrix4x4::CreateRotationX(idleBreath * 0.65f));

    const float leftArmSwing = armSwing + armRaise;
    const float rightArmSwing = armSwing - armRaise;
    SetRotation(deltas, m_leftArm,
        Matrix4x4::CreateRotationY(leftArmSwing) * Matrix4x4::CreateRotationZ(leftArmSwing * 0.2f));
    SetRotation(deltas, m_rightArm,
        Matrix4x4::CreateRotationY(rightArmSwing) * Matrix4x4::CreateRotationZ(rightArmSwing * 0.2f));
    SetRotation(deltas, m_leftElbow, Matrix4x4::CreateRotationZ(state.walking ? -phase * 0.10f : 0.0f));
    SetRotation(deltas, m_rightElbow, Matrix4x4::CreateRotationZ(state.walking ? phase * 0.10f : 0.0f));
    SetRotation(deltas, m_leftHand, Matrix4x4::CreateRotationZ(-armSwing * 0.25f));
    SetRotation(deltas, m_rightHand, Matrix4x4::CreateRotationZ(armSwing * 0.25f));
    SetRotation(deltas, m_leftLeg, Matrix4x4::CreateRotationZ(legSwing * 0.25f) * Matrix4x4::CreateRotationX(legSwing));
    SetRotation(deltas, m_rightLeg, Matrix4x4::CreateRotationZ(-legSwing * 0.25f) * Matrix4x4::CreateRotationX(-legSwing));
    SetRotation(deltas, m_leftKnee, Matrix4x4::CreateRotationX(leftKneeSwing));
    SetRotation(deltas, m_rightKnee, Matrix4x4::CreateRotationX(rightKneeSwing));
    SetRotation(deltas, m_leftFoot, Matrix4x4::CreateRotationX(footSwing));
    SetRotation(deltas, m_rightFoot, Matrix4x4::CreateRotationX(-footSwing));

    std::unordered_map<std::string, Matrix4x4> pose = m_idlePose;
    for (const auto& [boneName, delta] : deltas)
    {
        const auto idle = m_idlePose.find(boneName);
        pose[boneName] = idle != m_idlePose.end()
            ? delta * idle->second
            : delta;
    }
    m_lastRenderedPose = pose;
    mesh.UpdateManualPose(boneComb, pose);
}

//----------------------------------------------------------------------------
//! 座った姿勢を、割合 (0 で立ち姿、1 で座りきった姿勢) に合わせて適用する
//----------------------------------------------------------------------------
void CCharacterAnimator::UpdateSeatedPose(
    CAnimationMesh& mesh,
    BoneCombMatrix& boneComb,
    float amount)
{
    amount = std::clamp(amount, 0.0f, 1.0f);
    // 座りきった後は、ファイルから読み込んだ座った姿勢を腰・背骨・脚へ適用する
    if (amount >= 0.999f && !m_seatedPose.empty())
    {
        std::unordered_map<std::string, Matrix4x4> pose = m_idlePose;
        static constexpr const char* seatedBones[] = {
            "mixamorig:Hips", "mixamorig:Spine", "mixamorig:Spine1", "mixamorig:Spine2",
            "mixamorig:LeftUpLeg", "mixamorig:LeftLeg", "mixamorig:LeftFoot",
            "mixamorig:RightUpLeg", "mixamorig:RightLeg", "mixamorig:RightFoot"
        };
        for (const char* boneName : seatedBones)
        {
            const auto seated = m_seatedPose.find(boneName);
            if (seated != m_seatedPose.end())
                pose[boneName] = seated->second;
        }
        mesh.UpdateManualPose(boneComb, pose);
        return;
    }

    // 座る途中は、手続きで組んだ座った姿勢 (角度はラジアン) を割合に比例させて重ねる
    std::unordered_map<std::string, Matrix4x4> deltas;
    SetRotation(deltas, m_pelvis,
        Matrix4x4::CreateRotationX(0.62f * amount) *
        Matrix4x4::CreateTranslation(0.0f, -0.72f * amount, 0.0f));
    SetRotation(deltas, m_leftLeg,
        Matrix4x4::CreateRotationZ(-0.18f * amount) * Matrix4x4::CreateRotationX(-1.62f * amount));
    SetRotation(deltas, m_rightLeg,
        Matrix4x4::CreateRotationZ(0.18f * amount) * Matrix4x4::CreateRotationX(-1.62f * amount));
    SetRotation(deltas, m_leftKnee, Matrix4x4::CreateRotationX(2.55f * amount));
    SetRotation(deltas, m_rightKnee, Matrix4x4::CreateRotationX(2.55f * amount));
    SetRotation(deltas, m_leftFoot, Matrix4x4::CreateRotationX(-0.62f * amount));
    SetRotation(deltas, m_rightFoot, Matrix4x4::CreateRotationX(-0.62f * amount));
    SetRotation(deltas, m_spine, Matrix4x4::CreateRotationX(-0.34f * amount));
    SetRotation(deltas, m_spine01, Matrix4x4::CreateRotationX(-0.22f * amount));
    SetRotation(deltas, m_leftArm, Matrix4x4::CreateRotationZ(1.05f * amount));
    SetRotation(deltas, m_rightArm, Matrix4x4::CreateRotationZ(-1.05f * amount));

    std::unordered_map<std::string, Matrix4x4> pose = m_idlePose;
    for (const auto& [boneName, delta] : deltas)
    {
        const auto idle = m_idlePose.find(boneName);
        pose[boneName] = idle != m_idlePose.end()
            ? delta * idle->second
            : delta;
    }
    mesh.UpdateManualPose(boneComb, pose);
}

//----------------------------------------------------------------------------
//! タイトル画面で契約書を受け取り、抜刀して歩き出す姿勢を適用する
//----------------------------------------------------------------------------
void CCharacterAnimator::UpdateTitleContractPose(
    CAnimationMesh& mesh,
    BoneCombMatrix& boneComb,
    float reachAmount,
    float sheatheAmount,
    float drawAmount,
    float walkTime,
    aiAnimation* walkAnimation,
    int walkFrame)
{
    reachAmount = std::clamp(reachAmount, 0.0f, 1.0f);
    sheatheAmount = std::clamp(sheatheAmount, 0.0f, 1.0f);
    drawAmount = std::clamp(drawAmount, 0.0f, 1.0f);

    // タイトル画面のモデルでは、左手を自由な手として契約書へ伸ばし、右腕を鞘へ下げる
    // 抜刀を始めたら肘を引き、契約書を胸の前ではなく脇へ下げる
    // 受け渡しを分かりやすくしつつ、戦闘へ向かう動きに見せるため
    const float carryAmount = drawAmount;
    const float reachPose = reachAmount * (1.0f - carryAmount);
    std::unordered_map<std::string, Matrix4x4> deltas;
    SetRotation(deltas, m_leftArm,
        Matrix4x4::CreateRotationZ(0.72f * reachPose + 0.20f * carryAmount) *
        Matrix4x4::CreateRotationX(-0.42f * reachPose + 0.10f * carryAmount) *
        Matrix4x4::CreateRotationY(-0.22f * reachPose - 0.08f * carryAmount));
    SetRotation(deltas, m_leftElbow,
        Matrix4x4::CreateRotationX(-1.05f * reachPose - 0.48f * carryAmount));
    SetRotation(deltas, m_leftHand,
        Matrix4x4::CreateRotationZ(-0.28f * reachPose + 0.08f * carryAmount));

    // まず剣を持つ手を腰まで下げ、契約書を受け取った後に、抜刀して構える姿勢へ切り替える
    SetRotation(deltas, m_rightArm,
        Matrix4x4::CreateRotationZ(-0.82f * sheatheAmount) *
        Matrix4x4::CreateRotationX(0.28f * sheatheAmount) *
        Matrix4x4::CreateRotationZ(1.05f * drawAmount) *
        Matrix4x4::CreateRotationX(-0.32f * drawAmount));
    SetRotation(deltas, m_rightElbow,
        Matrix4x4::CreateRotationX(-0.72f * sheatheAmount +
            0.98f * drawAmount));
    SetRotation(deltas, m_rightHand,
        Matrix4x4::CreateRotationZ(-0.24f * sheatheAmount +
            0.26f * drawAmount));

    // 下半身には引数の歩きクリップを使う
    // 歩きクリップが無い場合だけ、手続きで組んだ控えめな歩幅で代用する
    if (walkAnimation == nullptr)
    {
        const float walkBlend = drawAmount * drawAmount * (3.0f - 2.0f * drawAmount);
        const float phase = std::sinf(walkTime * 7.0f) * walkBlend;
        const float legSwing = -phase * 0.38f;
        const float leftKneeSwing = std::max(0.0f, phase) * 0.24f;
        const float rightKneeSwing = std::max(0.0f, -phase) * 0.24f;
        const float footSwing = phase * 0.20f;
        SetRotation(deltas, m_leftLeg,
            Matrix4x4::CreateRotationZ(legSwing * 0.25f) *
            Matrix4x4::CreateRotationX(legSwing));
        SetRotation(deltas, m_rightLeg,
            Matrix4x4::CreateRotationZ(-legSwing * 0.25f) *
            Matrix4x4::CreateRotationX(-legSwing));
        SetRotation(deltas, m_leftKnee, Matrix4x4::CreateRotationX(leftKneeSwing));
        SetRotation(deltas, m_rightKnee, Matrix4x4::CreateRotationX(rightKneeSwing));
        SetRotation(deltas, m_leftFoot, Matrix4x4::CreateRotationX(footSwing));
        SetRotation(deltas, m_rightFoot, Matrix4x4::CreateRotationX(-footSwing));
    }

    std::unordered_map<std::string, Matrix4x4> pose = m_idlePose;
    for (const auto& [boneName, delta] : deltas)
    {
        const auto idle = m_idlePose.find(boneName);
        pose[boneName] = idle != m_idlePose.end()
            ? delta * idle->second
            : delta;
    }
    if (walkAnimation != nullptr)
    {
        const std::vector<std::string> lowerBodyBones = {
            // FBX の Hips の回転は取り込まない
            // このクリップは違う正面の軸で作られているため、Sword and Shield Pack のモデルへ適用すると、タイトル画面のキャラクター全体が上下反転する
            m_leftLeg, m_rightLeg, m_leftKnee, m_rightKnee,
            m_leftFoot, m_rightFoot,
        };
        mesh.UpdateAnimationWithManualPose(
            boneComb, walkAnimation, walkFrame, pose, lowerBodyBones);
    }
    else
    {
        mesh.UpdateManualPose(boneComb, pose);
    }
}

//----------------------------------------------------------------------------
//! .motion ファイルから、各骨の最初のキーの回転を座った姿勢として読み込む
//----------------------------------------------------------------------------
bool CCharacterAnimator::LoadSeatedPoseFile(const std::string& filename)
{
    std::ifstream file(filename);
    if (!file)
        return false;

    std::string token;
    std::string currentBone;
    std::unordered_map<std::string, bool> captured;
    m_seatedPose.clear();
    while (file >> token)
    {
        if (token == "bone")
        {
            std::string requestedBone;
            file >> std::quoted(requestedBone);
            currentBone = FindBone(m_boneNames, { std::string_view(requestedBone) });
            if (currentBone.empty())
                currentBone = requestedBone;
            captured[currentBone] = false;
        }
        else if (token == "key" && !currentBone.empty())
        {
            MotionKeyframe key;
            file >> key.time
                >> key.rotation.x >> key.rotation.y >> key.rotation.z
                >> key.position.x >> key.position.y >> key.position.z
                >> key.scale.x >> key.scale.y >> key.scale.z;
            // 骨ごとに最初のキーの回転だけを使い、平行移動と拡大は捨てる
            if (!captured[currentBone])
            {
                key.position = Vector3(0.0f, 0.0f, 0.0f);
                key.scale = Vector3(1.0f, 1.0f, 1.0f);
                m_seatedPose[currentBone] = MotionKeyToMatrix(key);
                captured[currentBone] = true;
            }
        }
        else if (token == "endbone")
            currentBone.clear();
    }
    return !m_seatedPose.empty();
}

//----------------------------------------------------------------------------
//! キーを時刻の昇順に並べる
//----------------------------------------------------------------------------
void CCharacterAnimator::SortKeys(BoneKeys& keys)
{
    std::sort(keys.begin(), keys.end(), [](const MotionKeyframe& a, const MotionKeyframe& b) {
        return a.time < b.time;
    });
}

//----------------------------------------------------------------------------
//! .motion ファイルが無い場合に使う、手続きで組んだ攻撃モーションを作る
//----------------------------------------------------------------------------
void CCharacterAnimator::BuildFallbackAttackMotion()
{
    m_importedAttackPose = false;
    m_motionKeys.clear();
    m_dodgeMotion = false;
    m_motionDuration = 0.95f;
    const auto addKeys = [this](const std::string& boneName, const std::vector<Vector3>& rotations) {
        if (boneName.empty())
            return;
        BoneKeys& keys = m_motionKeys[boneName];
        const float times[] = { 0.0f, 0.12f, 0.28f, 0.42f, 0.56f, 0.75f, 0.95f };
        for (size_t i = 0; i < rotations.size() && i < 7; ++i)
        {
            MotionKeyframe key;
            key.time = times[i];
            key.rotation = rotations[i];
            keys.push_back(key);
        }
    };
    // この代わりの姿勢のキーの時刻は、基準のモーションをリターゲットした攻撃の姿勢と揃えてある。回転はラジアン
    // 編集できる .motion ファイルが無い場合と、解析できない場合に使う
    addKeys(m_pelvis, { {}, {0.0f, -0.08f, 0.02f}, {0.0f, -0.18f, 0.04f}, {0.0f, 0.22f, -0.03f}, {0.0f, 0.12f, -0.02f}, {0.0f, 0.04f, 0.0f}, {} });
    addKeys(m_spine, { {}, {-0.04f, -0.10f, 0.03f}, {-0.08f, -0.20f, 0.04f}, {0.16f, 0.18f, -0.03f}, {0.10f, 0.10f, -0.02f}, {0.02f, 0.03f, 0.0f}, {} });
    addKeys(m_spine01, { {}, {-0.05f, -0.14f, 0.04f}, {-0.10f, -0.26f, 0.06f}, {0.20f, 0.26f, -0.04f}, {0.14f, 0.14f, -0.03f}, {0.03f, 0.04f, 0.0f}, {} });
    addKeys(m_spine02, { {}, {-0.08f, -0.18f, 0.06f}, {-0.16f, -0.32f, 0.08f}, {0.24f, 0.32f, -0.06f}, {0.16f, 0.18f, -0.04f}, {0.04f, 0.05f, 0.0f}, {} });
    addKeys(m_rightArm, { {}, {-0.55f, 0.15f, -0.45f}, {-0.95f, 0.25f, -0.75f}, {0.85f, -0.50f, 0.70f}, {0.65f, -0.42f, 0.58f}, {0.18f, -0.12f, 0.16f}, {} });
    addKeys(m_rightElbow, { {}, {-0.45f, 0.0f, 0.0f}, {-0.95f, 0.0f, 0.0f}, {0.25f, 0.0f, 0.0f}, {0.35f, 0.0f, 0.0f}, {0.10f, 0.0f, 0.0f}, {} });
    addKeys(m_rightHand, { {}, {0.0f, 0.0f, -0.15f}, {0.0f, 0.0f, -0.25f}, {0.0f, 0.0f, 0.35f}, {0.0f, 0.0f, 0.25f}, {0.0f, 0.0f, 0.08f}, {} });
    addKeys(m_leftArm, { {}, {0.16f, 0.0f, 0.18f}, {0.28f, 0.0f, 0.32f}, {-0.24f, 0.0f, -0.20f}, {-0.18f, 0.0f, -0.15f}, {-0.06f, 0.0f, -0.05f}, {} });
    addKeys(m_leftElbow, { {}, {0.12f, 0.0f, 0.0f}, {0.22f, 0.0f, 0.0f}, {-0.18f, 0.0f, 0.0f}, {-0.12f, 0.0f, 0.0f}, {-0.04f, 0.0f, 0.0f}, {} });
    addKeys(m_leftLeg, { {}, {0.08f, 0.0f, 0.06f}, {0.14f, 0.0f, 0.10f}, {-0.18f, 0.0f, -0.08f}, {-0.10f, 0.0f, -0.05f}, {-0.04f, 0.0f, 0.0f}, {} });
    addKeys(m_rightLeg, { {}, {-0.08f, 0.0f, -0.06f}, {-0.14f, 0.0f, -0.10f}, {0.18f, 0.0f, 0.08f}, {0.10f, 0.0f, 0.05f}, {0.04f, 0.0f, 0.0f}, {} });
    addKeys(m_leftKnee, { {}, {0.0f, 0.0f, 0.08f}, {0.0f, 0.0f, 0.12f}, {0.16f, 0.0f, 0.0f}, {0.10f, 0.0f, 0.0f}, {0.03f, 0.0f, 0.0f}, {} });
    addKeys(m_rightKnee, { {}, {0.0f, 0.0f, -0.06f}, {0.0f, 0.0f, -0.10f}, {0.12f, 0.0f, 0.0f}, {0.08f, 0.0f, 0.0f}, {0.03f, 0.0f, 0.0f}, {} });
    addKeys(m_leftFoot, { {}, {0.0f, 0.0f, -0.04f}, {0.0f, 0.0f, -0.08f}, {-0.08f, 0.0f, 0.0f}, {-0.05f, 0.0f, 0.0f}, {-0.02f, 0.0f, 0.0f}, {} });
    addKeys(m_rightFoot, { {}, {0.0f, 0.0f, 0.04f}, {0.0f, 0.0f, 0.08f}, {-0.08f, 0.0f, 0.0f}, {-0.05f, 0.0f, 0.0f}, {-0.02f, 0.0f, 0.0f}, {} });
    m_motionTime = 0.0f;
    m_motionPlaying = false;
    m_useCustomMotion = true;
    m_motionFileLoaded = false;
    m_motionMappedBoneCount = static_cast<int>(m_motionKeys.size());
}

//----------------------------------------------------------------------------
//! キーの時刻を伸縮して、モーション全体の長さを targetDuration 秒にする
//----------------------------------------------------------------------------
void CCharacterAnimator::NormalizeMotionTiming(float targetDuration)
{
    const float sourceDuration = std::max(m_motionDuration, 0.001f);
    const float timeScale = targetDuration / sourceDuration;
    for (auto& [boneName, keys] : m_motionKeys)
    {
        for (auto& key : keys)
        {
            key.time *= timeScale;
            // ダウンロードしたクリップには FBX の単位でルートの移動が含まれている
            // プレイヤーの移動はゲーム側で行うため、そのまま使うと二重に移動したり、モデルが沈み込んだりする
            key.position = Vector3(0.0f, 0.0f, 0.0f);
        }
    }
    m_motionDuration = targetDuration;
}

//----------------------------------------------------------------------------
//! .motion の攻撃モーションから、背骨と腕以外の骨のキーを取り除く
//----------------------------------------------------------------------------
void CCharacterAnimator::StripAttackLowerBody()
{
    for (auto it = m_motionKeys.begin(); it != m_motionKeys.end();)
    {
        // 攻撃のモーションは背骨と武器を持つ腕のチェーンだけを動かす
        // 首・頭・腰・脚・顔・出力用の補助の骨は対象のモデルの初期姿勢に残し、リグの不一致でコンボの切り替え中に全身が折れ曲がるのを防ぐ
        const bool mappedDriverBone =
            it->first == m_spine || it->first == m_spine01 || it->first == m_spine02 ||
            it->first == m_leftArm || it->first == m_rightArm ||
            it->first == m_leftElbow || it->first == m_rightElbow ||
            it->first == m_leftHand || it->first == m_rightHand;
        // 指、肩の補助の骨、独立した剣の骨は、標準の腕のチェーンから姿勢を継承する
        // 出力形式に固有の子の骨を個別に動かすと、手首のねじれ、武器の浮き、全身の崩れが起こりやすいため
        const bool driverBone = mappedDriverBone;
        if (!driverBone)
            it = m_motionKeys.erase(it);
        else
            ++it;
    }
}

//----------------------------------------------------------------------------
//! .motion の攻撃モーションへ、振りかぶり・接触・振り切り・戻りの時間設計を加える
//----------------------------------------------------------------------------
void CCharacterAnimator::ApplyAttackMotionDesign(
    const char* name,
    float windupEnd,
    float activeEnd,
    float torsoYaw,
    float torsoPitch,
    bool overhead)
{
    // 前の技との体幹の角度 (ラジアン) の差が大きいほど、つなぎを0.05〜0.15秒の範囲で長くする
    const float yawDelta = std::abs(torsoYaw - m_lastAttackTorsoYaw);
    const float pitchDelta = std::abs(torsoPitch - m_lastAttackTorsoPitch);
    const float poseDelta = std::clamp(yawDelta + pitchDelta, 0.0f, 0.75f);
    m_attackBlendDuration = std::clamp(0.05f + (poseDelta / 0.75f) * 0.10f, 0.05f, 0.15f);

    // 読み込んだモーションは手・前腕・肩の軌道を細かく持つ
    // ここでは FBX 単体に無いゲーム用の時間設計として、振りかぶり、接触時の加速、振り切り、構えへの戻りを加える
    // 脚は足の IK が整うまで、接地を優先して除外する
    StripAttackLowerBody();
    m_attackMotionName = name ? name : "Attack";
    m_attackWindupEnd = std::clamp(windupEnd, 0.0f, m_motionDuration);
    m_attackActiveEnd = std::clamp(activeEnd, m_attackWindupEnd, m_motionDuration);

    const float duration = std::max(m_motionDuration, 0.001f);
    // 腰のキーが無いモーションには、体幹のひねりを足せるよう、回転の無い腰のキーを背骨のキーと同じ時刻に作る
    if (!m_pelvis.empty() && m_motionKeys.find(m_pelvis) == m_motionKeys.end())
    {
        const auto makeNeutralKey = [](float time) {
            MotionKeyframe key{};
            key.time = time;
            key.rotation = Vector3(0.0f, 0.0f, 0.0f);
            key.position = Vector3(0.0f, 0.0f, 0.0f);
            key.scale = Vector3(1.0f, 1.0f, 1.0f);
            return key;
        };
        BoneKeys pelvisKeys;
        const auto spineIt = m_motionKeys.find(m_spine);
        if (!m_spine.empty() && spineIt != m_motionKeys.end() && !spineIt->second.empty())
        {
            pelvisKeys.reserve(spineIt->second.size());
            for (const auto& spineKey : spineIt->second)
                pelvisKeys.push_back(makeNeutralKey(spineKey.time));
        }
        else
        {
            pelvisKeys = {
                makeNeutralKey(0.0f),
                makeNeutralKey(duration * 0.3f),
                makeNeutralKey(duration * 0.6f),
                makeNeutralKey(duration),
            };
        }
        m_motionKeys.emplace(m_pelvis, pelvisKeys);
    }

    // 振りかぶり・接触・振り切りの各区間で、0 から 1 へ上がって 0 へ戻る重みを作り、体幹と腕の回転に足す
    // 時刻はモーション全体を1とした割合
    const float windup = std::clamp(m_attackWindupEnd / duration, 0.02f, 0.90f);
    const float active = std::clamp(m_attackActiveEnd / duration, windup + 0.03f, 0.98f);
    const auto smooth = [](float value) {
        value = std::clamp(value, 0.0f, 1.0f);
        return value * value * (3.0f - 2.0f * value);
    };
    const auto pulse = [&smooth](float time, float start, float peak, float end) {
        if (time <= start || time >= end)
            return 0.0f;
        if (time < peak)
            return smooth((time - start) / std::max(peak - start, 0.001f));
        return 1.0f - smooth((time - peak) / std::max(end - peak, 0.001f));
    };

    for (auto& [boneName, keys] : m_motionKeys)
    {
        for (auto& key : keys)
        {
            const float time = std::clamp(key.time / duration, 0.0f, 1.0f);
            const float anticipation = pulse(time, 0.0f, windup * 0.62f, windup);
            const float strike = pulse(
                time,
                windup * 0.72f,
                std::min(active - 0.10f, windup + 0.20f),
                std::min(active + 0.04f, 0.98f));
            const float followThrough = pulse(
                time,
                std::max(active - 0.02f, 0.0f),
                std::min(active + 0.08f, 0.96f),
                0.98f);
            const float turn = torsoYaw *
                (-0.55f * anticipation + 0.85f * strike + 0.28f * followThrough);
            const float pitch = torsoPitch *
                (0.85f * anticipation - 0.90f * strike + 0.22f * followThrough);

            if (boneName == m_spine)
            {
                key.rotation.x += pitch;
                key.rotation.y += turn;
                key.rotation.z += torsoYaw * 0.08f * anticipation;
            }
            else if (boneName == m_spine01)
            {
                key.rotation.x += pitch * 0.82f;
                key.rotation.y += turn * 0.92f;
            }
            else if (boneName == m_spine02)
            {
                key.rotation.x += pitch * 0.58f;
                key.rotation.y += turn * 0.72f;
            }
            else if (boneName == m_pelvis)
            {
                key.rotation.x += pitch * 0.20f;
            }
            else if (boneName == m_rightArm)
            {
                key.rotation.x += (overhead ? -0.16f : -0.07f) * anticipation;
                key.rotation.y += turn * 0.18f;
            }
            else if (boneName == m_rightElbow)
            {
                key.rotation.x += (overhead ? -0.20f : -0.10f) * anticipation;
                key.rotation.x += (overhead ? 0.10f : 0.06f) * followThrough;
            }
            else if (boneName == m_leftArm)
            {
                // 盾側の腕を逆方向へ少し回し、剣を持つ腕だけが浮かず、胸と一体に見えるようにする
                key.rotation.y -= turn * 0.24f;
                key.rotation.x += pitch * 0.20f;
            }
            else if (boneName == m_leftElbow)
            {
                key.rotation.x -= pitch * 0.16f;
            }
        }
    }

    // 数値として正しいクリップでも、対象のモデルの関節の軸に対して大きすぎる場合がある
    // 作成者のタイミングは保ちつつ、ローカルの回転の範囲 (ラジアン) を制限して、1つの軸のリターゲットの誤りで胴体全体が折れないようにする
    const auto clampRotation = [](Vector3& rotation,
        float xLimit, float yLimit, float zLimit)
    {
        rotation.x = std::clamp(rotation.x, -xLimit, xLimit);
        rotation.y = std::clamp(rotation.y, -yLimit, yLimit);
        rotation.z = std::clamp(rotation.z, -zLimit, zLimit);
    };
    for (auto& [boneName, keys] : m_motionKeys)
    {
        for (auto& key : keys)
        {
            if (boneName == m_spine)
                clampRotation(key.rotation, 0.42f, 0.42f, 0.28f);
            else if (boneName == m_spine01)
                clampRotation(key.rotation, 0.34f, 0.34f, 0.24f);
            else if (boneName == m_spine02)
                clampRotation(key.rotation, 0.28f, 0.28f, 0.20f);
            else if (boneName == m_pelvis)
                clampRotation(key.rotation, 0.12f, 0.12f, 0.12f);
            else if (boneName == m_leftArm || boneName == m_rightArm)
                clampRotation(key.rotation, 1.35f, 1.20f, 1.25f);
            else if (boneName == m_leftElbow || boneName == m_rightElbow)
                clampRotation(key.rotation, 1.25f, 0.90f, 0.90f);
            else if (boneName == m_leftHand || boneName == m_rightHand)
                clampRotation(key.rotation, 0.45f, 0.45f, 0.45f);
        }
    }

    m_lastAttackTorsoYaw = torsoYaw;
    m_lastAttackTorsoPitch = torsoPitch;
}

//----------------------------------------------------------------------------
//! .motion ファイルが無い場合に使う、手続きで組んだ強攻撃のモーションを作る
//----------------------------------------------------------------------------
void CCharacterAnimator::BuildFallbackHeavyAttackMotion()
{
    // 弱攻撃の代わりの姿勢を基準にし、同じ骨の空間で強攻撃専用の振り下ろしの姿勢を作る。回転はラジアン
    // キーの時刻は、弱攻撃の長さ0.95秒から強攻撃の長さへ伸ばす
    BuildFallbackAttackMotion();
    m_motionDuration = 1.10f;
    for (auto& [boneName, keys] : m_motionKeys)
    {
        for (auto& key : keys)
            key.time *= (m_motionDuration / 0.95f);
    }
    const auto setRotations = [this](const std::string& boneName, const std::vector<Vector3>& rotations)
    {
        auto it = m_motionKeys.find(boneName);
        if (it == m_motionKeys.end()) return;
        for (size_t i = 0; i < rotations.size() && i < it->second.size(); ++i)
            it->second[i].rotation = rotations[i];
    };
    setRotations(m_spine, {
        {}, {-0.10f, -0.12f, 0.02f}, {-0.30f, -0.30f, 0.05f},
        {0.28f, 0.30f, -0.04f}, {0.18f, 0.18f, -0.02f}, {0.04f, 0.04f, 0.0f}, {}
    });
    setRotations(m_spine01, {
        {}, {-0.12f, -0.16f, 0.03f}, {-0.38f, -0.38f, 0.06f},
        {0.34f, 0.38f, -0.05f}, {0.22f, 0.22f, -0.03f}, {0.05f, 0.05f, 0.0f}, {}
    });
    setRotations(m_rightArm, {
        {}, {-0.70f, 0.25f, -0.55f}, {-1.20f, 0.35f, -0.95f},
        {1.15f, -0.65f, 0.95f}, {0.82f, -0.50f, 0.70f}, {0.20f, -0.15f, 0.18f}, {}
    });
    setRotations(m_rightElbow, {
        {}, {-0.55f, 0.0f, 0.0f}, {-1.15f, 0.0f, 0.0f},
        {0.35f, 0.0f, 0.0f}, {0.42f, 0.0f, 0.0f}, {0.12f, 0.0f, 0.0f}, {}
    });
    setRotations(m_leftArm, {
        {}, {0.25f, 0.0f, 0.25f}, {0.42f, 0.0f, 0.42f},
        {-0.32f, 0.0f, -0.28f}, {-0.22f, 0.0f, -0.20f}, {-0.07f, 0.0f, -0.06f}, {}
    });
    m_motionTime = 0.0f;
    m_motionPlaying = false;
    m_useCustomMotion = true;
    m_motionFileLoaded = false;
    m_motionMappedBoneCount = static_cast<int>(m_motionKeys.size());
}

//----------------------------------------------------------------------------
//! .motion ファイルが無い場合に使う、弱攻撃の指定した段の手続きのモーションを作る
//----------------------------------------------------------------------------
void CCharacterAnimator::BuildFallbackAttackComboMotion(int comboStep)
{
    BuildFallbackAttackMotion();
    if (comboStep <= 1)
        return;

    const auto setRotations = [this](const std::string& boneName, const std::vector<Vector3>& rotations)
    {
        auto it = m_motionKeys.find(boneName);
        if (it == m_motionKeys.end()) return;
        for (size_t i = 0; i < rotations.size() && i < it->second.size(); ++i)
            it->second[i].rotation = rotations[i];
    };
    if (comboStep == 2)
    {
        // 2段目は逆方向の横薙ぎにする
        // 骨盤と脚を反対へ回し、腕だけでなく体ごと向きを変える攻撃に見せる
        setRotations(m_pelvis, { {}, {0.0f, -0.12f, 0.12f}, {0.0f, -0.28f, 0.24f}, {0.0f, 0.30f, -0.20f}, {0.0f, 0.18f, -0.10f}, {0.0f, 0.04f, 0.0f}, {} });
        setRotations(m_spine, { {}, {-0.05f, -0.16f, 0.10f}, {-0.12f, -0.32f, 0.18f}, {0.18f, 0.34f, -0.16f}, {0.10f, 0.18f, -0.08f}, {0.02f, 0.04f, 0.0f}, {} });
        setRotations(m_rightArm, { {}, {-0.42f, 0.20f, -0.36f}, {-0.85f, 0.35f, -0.70f}, {0.98f, -0.72f, 0.86f}, {0.68f, -0.52f, 0.62f}, {0.16f, -0.12f, 0.14f}, {} });
        setRotations(m_rightElbow, { {}, {-0.35f, 0.0f, 0.0f}, {-0.85f, 0.0f, 0.0f}, {0.30f, 0.0f, 0.0f}, {0.38f, 0.0f, 0.0f}, {0.10f, 0.0f, 0.0f}, {} });
        setRotations(m_leftArm, { {}, {0.24f, 0.0f, 0.24f}, {0.46f, 0.0f, 0.45f}, {-0.38f, 0.0f, -0.34f}, {-0.24f, 0.0f, -0.20f}, {-0.07f, 0.0f, -0.06f}, {} });
        setRotations(m_leftLeg, { {}, {0.12f, 0.0f, 0.10f}, {0.22f, 0.0f, 0.16f}, {-0.22f, 0.0f, -0.10f}, {-0.12f, 0.0f, -0.05f}, {-0.03f, 0.0f, 0.0f}, {} });
        setRotations(m_rightLeg, { {}, {-0.12f, 0.0f, -0.10f}, {-0.22f, 0.0f, -0.16f}, {0.22f, 0.0f, 0.10f}, {0.12f, 0.0f, 0.05f}, {0.03f, 0.0f, 0.0f}, {} });
    }
    else
    {
        // 3段目は深くしゃがみながら体重を前へ移す振り下ろしの締めの技にし、2回の横薙ぎと明確に違う動きにする
        // キーの時刻は、1段目の長さ0.95秒から1.05秒へ伸ばす
        m_motionDuration = 1.05f;
        for (auto& [boneName, keys] : m_motionKeys)
            for (auto& key : keys)
                key.time *= (m_motionDuration / 0.95f);
        setRotations(m_pelvis, { {}, {0.12f, 0.08f, 0.0f}, {0.30f, 0.12f, 0.0f}, {-0.24f, -0.10f, 0.0f}, {-0.14f, -0.05f, 0.0f}, {-0.03f, 0.0f, 0.0f}, {} });
        setRotations(m_spine, { {}, {0.10f, 0.08f, 0.0f}, {0.30f, 0.14f, 0.0f}, {-0.34f, -0.12f, 0.0f}, {-0.20f, -0.06f, 0.0f}, {-0.04f, 0.0f, 0.0f}, {} });
        setRotations(m_spine01, { {}, {0.14f, 0.10f, 0.0f}, {0.38f, 0.18f, 0.0f}, {-0.40f, -0.16f, 0.0f}, {-0.24f, -0.08f, 0.0f}, {-0.05f, 0.0f, 0.0f}, {} });
        setRotations(m_rightArm, { {}, {-1.05f, 0.20f, -0.65f}, {-1.65f, 0.25f, -1.00f}, {1.25f, -0.55f, 0.90f}, {0.84f, -0.38f, 0.62f}, {0.20f, -0.10f, 0.14f}, {} });
        setRotations(m_rightElbow, { {}, {-0.70f, 0.0f, 0.0f}, {-1.35f, 0.0f, 0.0f}, {0.42f, 0.0f, 0.0f}, {0.48f, 0.0f, 0.0f}, {0.14f, 0.0f, 0.0f}, {} });
        setRotations(m_leftArm, { {}, {0.38f, 0.0f, 0.28f}, {0.62f, 0.0f, 0.48f}, {-0.46f, 0.0f, -0.30f}, {-0.28f, 0.0f, -0.18f}, {-0.08f, 0.0f, -0.04f}, {} });
    }
    m_motionTime = 0.0f;
    m_motionPlaying = false;
    m_useCustomMotion = true;
    m_motionFileLoaded = false;
    m_motionMappedBoneCount = static_cast<int>(m_motionKeys.size());
}

//----------------------------------------------------------------------------
//! .motion ファイルが無い場合に使う、強攻撃の指定した段の手続きのモーションを作る
//----------------------------------------------------------------------------
void CCharacterAnimator::BuildFallbackHeavyComboMotion(int comboStep)
{
    BuildFallbackHeavyAttackMotion();
    if (comboStep <= 1)
        return;
    const auto setRotations = [this](const std::string& boneName, const std::vector<Vector3>& rotations)
    {
        auto it = m_motionKeys.find(boneName);
        if (it == m_motionKeys.end()) return;
        for (size_t i = 0; i < rotations.size() && i < it->second.size(); ++i)
            it->second[i].rotation = rotations[i];
    };
    if (comboStep == 2)
    {
        setRotations(m_pelvis, { {}, {0.10f, -0.10f, 0.10f}, {0.25f, -0.20f, 0.22f}, {-0.20f, 0.20f, -0.18f}, {-0.12f, 0.10f, -0.08f}, {-0.03f, 0.02f, 0.0f}, {} });
        setRotations(m_spine, { {}, {-0.16f, -0.18f, 0.10f}, {-0.42f, -0.32f, 0.20f}, {0.36f, 0.36f, -0.18f}, {0.22f, 0.20f, -0.08f}, {0.04f, 0.04f, 0.0f}, {} });
        setRotations(m_rightArm, { {}, {-0.85f, 0.28f, -0.60f}, {-1.45f, 0.40f, -1.00f}, {1.35f, -0.75f, 1.05f}, {0.95f, -0.55f, 0.75f}, {0.22f, -0.12f, 0.18f}, {} });
        setRotations(m_rightElbow, { {}, {-0.62f, 0.0f, 0.0f}, {-1.35f, 0.0f, 0.0f}, {0.42f, 0.0f, 0.0f}, {0.52f, 0.0f, 0.0f}, {0.16f, 0.0f, 0.0f}, {} });
    }
    else
    {
        // 3段目はキーの時刻を、1段目の長さ1.10秒から1.25秒へ伸ばす
        m_motionDuration = 1.25f;
        for (auto& [boneName, keys] : m_motionKeys)
            for (auto& key : keys)
                key.time *= (m_motionDuration / 1.10f);
        setRotations(m_pelvis, { {}, {0.20f, 0.0f, 0.0f}, {0.42f, 0.0f, 0.0f}, {-0.30f, 0.0f, 0.0f}, {-0.18f, 0.0f, 0.0f}, {-0.04f, 0.0f, 0.0f}, {} });
        setRotations(m_spine, { {}, {0.18f, 0.0f, 0.0f}, {0.52f, 0.0f, 0.0f}, {-0.46f, 0.0f, 0.0f}, {-0.26f, 0.0f, 0.0f}, {-0.05f, 0.0f, 0.0f}, {} });
        setRotations(m_rightArm, { {}, {-1.10f, 0.20f, -0.70f}, {-1.90f, 0.25f, -1.15f}, {1.55f, -0.65f, 1.10f}, {1.00f, -0.45f, 0.78f}, {0.24f, -0.10f, 0.18f}, {} });
        setRotations(m_rightElbow, { {}, {-0.85f, 0.0f, 0.0f}, {-1.60f, 0.0f, 0.0f}, {0.48f, 0.0f, 0.0f}, {0.58f, 0.0f, 0.0f}, {0.18f, 0.0f, 0.0f}, {} });
    }
    m_motionTime = 0.0f;
    m_motionPlaying = false;
    m_useCustomMotion = true;
    m_motionFileLoaded = false;
    m_motionMappedBoneCount = static_cast<int>(m_motionKeys.size());
}

//----------------------------------------------------------------------------
//! 前転のクリップが無い場合に使う、手続きで組んだ前転のモーションを作る
//----------------------------------------------------------------------------
void CCharacterAnimator::BuildFallbackDodgeMotion()
{
    m_importedAttackPose = false;
    m_motionKeys.clear();
    m_dodgeMotion = true;
    // 前転の長さはプレイヤーの移動と同じ定数を使う。モーションだけ先に終わると、滑りながら立ち上がって見える
    m_motionDuration = Combat::Tuning::PLAYER_DODGE_SECONDS;
    const auto addKeys = [this](const std::string& boneName, const std::vector<Vector3>& rotations) {
        if (boneName.empty()) return;
        BoneKeys& keys = m_motionKeys[boneName];
        // キーの時刻は0.4秒の回避で作った割合のまま、前転の長さに合わせて伸ばす
        // 中間のキーの角度の差を意図して π より大きくし、Quaternion::Slerp で立ち姿勢への最短経路ではなく、前転の1回転全体が補間されるようにする
        const float times[] = { 0.00f, 0.05f, 0.12f, 0.20f, 0.29f, 0.36f, 0.40f };
        const float timeScale = m_motionDuration / 0.40f;
        for (size_t i = 0; i < rotations.size() && i < 7; ++i)
        {
            MotionKeyframe key;
            key.time = times[i] * timeScale;
            key.rotation = rotations[i];
            keys.push_back(key);
        }
    };
    const auto addPositions = [this](const std::string& boneName, const std::vector<Vector3>& positions) {
        auto it = m_motionKeys.find(boneName);
        if (it == m_motionKeys.end()) return;
        for (size_t i = 0; i < positions.size() && i < it->second.size(); ++i)
            it->second[i].position = positions[i];
    };

    // 腰を前方向へ1回転させる。このモデルのローカルの軸では X の負の方向の回転が前転で、正の方向では後転に見える
    // 0 から -2π (ラジアン) まで連続した値にして、Slerp で前転の1回転を補間する
    addKeys(m_pelvis, {
        {}, { -0.45f, 0.0f, 0.0f }, { -1.25f, 0.0f, 0.0f },
        { -3.10f, 0.0f, 0.0f }, { -4.80f, 0.0f, 0.0f },
        { -6.00f, 0.0f, 0.0f }, { -6.2831853f, 0.0f, 0.0f }
    });
    // 前転中に腰を上下へ移動させない
    // 腰を Y の負の方向へ動かすとルートの高さが変わって体が浮き沈みするため、しゃがみは脚の回転だけで作る
    addPositions(m_pelvis, { {}, {}, {}, {}, {}, {}, {} });

    // 逆さになったときも鎧の胴体がまとまって見えるよう、腰に対して背骨を少し丸める
    // 1つの関節だけが極端に曲がらないよう、曲げる角度を背骨のチェーンへ分ける
    addKeys(m_spine, {
        {}, { -0.12f, 0.0f, 0.0f }, { -0.28f, 0.0f, 0.0f },
        { -0.42f, 0.0f, 0.0f }, { -0.30f, 0.0f, 0.0f },
        { -0.12f, 0.0f, 0.0f }, {}
    });
    addKeys(m_spine01, {
        {}, { -0.18f, 0.0f, 0.0f }, { -0.38f, 0.0f, 0.0f },
        { -0.56f, 0.0f, 0.0f }, { -0.40f, 0.0f, 0.0f },
        { -0.16f, 0.0f, 0.0f }, {}
    });
    addKeys(m_spine02, {
        {}, { -0.22f, 0.0f, 0.0f }, { -0.46f, 0.0f, 0.0f },
        { -0.68f, 0.0f, 0.0f }, { -0.48f, 0.0f, 0.0f },
        { -0.20f, 0.0f, 0.0f }, {}
    });

    // 両腿を引き込み、膝を折り、着地に向けて徐々に伸ばす
    // 左右対称の値を使い、足が別々に振られないようにする
    addKeys(m_leftLeg, {
        {}, { -0.72f, 0.0f, -0.05f }, { -1.10f, 0.0f, -0.08f },
        { -0.48f, 0.0f, -0.05f }, { 0.38f, 0.0f, 0.0f },
        { 0.24f, 0.0f, 0.0f }, {}
    });
    addKeys(m_rightLeg, {
        {}, { -0.72f, 0.0f, 0.05f }, { -1.10f, 0.0f, 0.08f },
        { -0.48f, 0.0f, 0.05f }, { 0.38f, 0.0f, 0.0f },
        { 0.24f, 0.0f, 0.0f }, {}
    });
    addKeys(m_leftKnee, {
        {}, { 1.30f, 0.0f, 0.0f }, { 2.20f, 0.0f, 0.0f },
        { 2.65f, 0.0f, 0.0f }, { 2.10f, 0.0f, 0.0f },
        { 0.92f, 0.0f, 0.0f }, {}
    });
    addKeys(m_rightKnee, {
        {}, { 1.30f, 0.0f, 0.0f }, { 2.20f, 0.0f, 0.0f },
        { 2.65f, 0.0f, 0.0f }, { 2.10f, 0.0f, 0.0f },
        { 0.92f, 0.0f, 0.0f }, {}
    });
    addKeys(m_leftFoot, {
        {}, { -0.32f, 0.0f, 0.0f }, { -0.68f, 0.0f, 0.0f },
        { -0.82f, 0.0f, 0.0f }, { -0.52f, 0.0f, 0.0f },
        { -0.22f, 0.0f, 0.0f }, {}
    });
    addKeys(m_rightFoot, {
        {}, { -0.32f, 0.0f, 0.0f }, { -0.68f, 0.0f, 0.0f },
        { -0.82f, 0.0f, 0.0f }, { -0.52f, 0.0f, 0.0f },
        { -0.22f, 0.0f, 0.0f }, {}
    });

    // 肘を胴体へ近づける。手のキーは意図して作らず、前転中も剣と盾を持つ姿勢を安定させる
    addKeys(m_leftArm, {
        {}, { -0.30f, 0.0f, 0.24f }, { -0.64f, 0.0f, 0.42f },
        { -0.78f, 0.0f, 0.50f }, { -0.56f, 0.0f, 0.34f },
        { -0.22f, 0.0f, 0.14f }, {}
    });
    addKeys(m_rightArm, {
        {}, { -0.30f, 0.0f, -0.24f }, { -0.64f, 0.0f, -0.42f },
        { -0.78f, 0.0f, -0.50f }, { -0.56f, 0.0f, -0.34f },
        { -0.22f, 0.0f, -0.14f }, {}
    });
    addKeys(m_leftElbow, {
        {}, { 0.68f, 0.0f, 0.0f }, { 1.22f, 0.0f, 0.0f },
        { 1.48f, 0.0f, 0.0f }, { 1.18f, 0.0f, 0.0f },
        { 0.58f, 0.0f, 0.0f }, {}
    });
    addKeys(m_rightElbow, {
        {}, { 0.68f, 0.0f, 0.0f }, { 1.22f, 0.0f, 0.0f },
        { 1.48f, 0.0f, 0.0f }, { 1.18f, 0.0f, 0.0f },
        { 0.58f, 0.0f, 0.0f }, {}
    });
    m_motionTime = 0.0f;
    m_motionPlaying = false;
    m_useCustomMotion = true;
    m_motionFileLoaded = false;
    m_motionMappedBoneCount = static_cast<int>(m_motionKeys.size());
}

//----------------------------------------------------------------------------
//! 手続きのモーションの、指定した時刻の各骨のローカル行列を求める
//----------------------------------------------------------------------------
void CCharacterAnimator::EvaluateCustomMotion(
    float time,
    std::unordered_map<std::string, Matrix4x4>& rotations) const
{
    for (const auto& [boneName, keys] : m_motionKeys)
    {
        if (keys.empty())
            continue;

        MotionKeyframe pose = keys.front();
        Quaternion interpolatedRotation = Quaternion::Identity;
        bool hasInterpolatedRotation = false;
        if (time >= keys.back().time)
            pose = keys.back();
        else if (time > keys.front().time)
        {
            for (size_t i = 1; i < keys.size(); ++i)
            {
                if (time <= keys[i].time)
                {
                    const MotionKeyframe& a = keys[i - 1];
                    const MotionKeyframe& b = keys[i];
                    const float span = std::max(b.time - a.time, 0.0001f);
                    const float linearT = std::clamp((time - a.time) / span, 0.0f, 1.0f);
                    // smoothstep で、溜めから当たる瞬間までは加速し、斬り抜けた直後は減速させる
                    // 等速で補間すると、腕をゆっくり往復するだけに見えるため
                    float t = linearT * linearT * (3.0f - 2.0f * linearT);
                    const Matrix4x4 rotationA =
                        Matrix4x4::CreateRotationX(a.rotation.x) *
                        Matrix4x4::CreateRotationY(a.rotation.y) *
                        Matrix4x4::CreateRotationZ(a.rotation.z);
                    const Matrix4x4 rotationB =
                        Matrix4x4::CreateRotationX(b.rotation.x) *
                        Matrix4x4::CreateRotationY(b.rotation.y) *
                        Matrix4x4::CreateRotationZ(b.rotation.z);
                    // オイラー角を直接補間すると ±π の境界で遠回りの回転になるため、回転は四元数の球面線形補間でつなぐ
                    interpolatedRotation = Quaternion::Slerp(
                        Quaternion::CreateFromRotationMatrix(rotationA),
                        Quaternion::CreateFromRotationMatrix(rotationB), t);
                    hasInterpolatedRotation = true;
                    pose.position = a.position + (b.position - a.position) * t;
                    pose.scale = a.scale + (b.scale - a.scale) * t;
                    break;
                }
            }
        }

        const Matrix4x4 rotation = hasInterpolatedRotation
            ? Matrix4x4::CreateFromQuaternion(interpolatedRotation)
            : Matrix4x4::CreateRotationX(pose.rotation.x) *
              Matrix4x4::CreateRotationY(pose.rotation.y) *
              Matrix4x4::CreateRotationZ(pose.rotation.z);
        const Matrix4x4 localPose = Matrix4x4::CreateScale(pose.scale) * rotation *
            Matrix4x4::CreateTranslation(pose.position.x, pose.position.y, pose.position.z);
        if (m_importedAttackPose)
        {
            // ダウンロードしたクリップは、独自のバインド姿勢と構えの姿勢を基準に作られている
            // 絶対の回転を対象のモデルの初期姿勢へ直接適用すると1フレーム目が T ポーズへ跳ねるため、最初のキーを基準にした差だけを今の戦闘の構えへ重ねる
            const Matrix4x4 sourceStart = MotionKeyToMatrix(keys.front());
            const Matrix4x4 sourceDelta = localPose * sourceStart.Invert();
            const auto guard = m_idlePose.find(boneName);
            rotations[boneName] = sourceDelta *
                (guard != m_idlePose.end() ? guard->second : Matrix4x4::Identity);
        }
        else
        {
            rotations[boneName] = localPose;
        }
    }
}

//----------------------------------------------------------------------------
//! 手続きのモーションを .motion ファイルへ保存する
//----------------------------------------------------------------------------
bool CCharacterAnimator::SaveMotion(const std::string& filename) const
{
    const std::filesystem::path path(filename);
    if (path.has_parent_path())
        std::filesystem::create_directories(path.parent_path());
    std::ofstream file(filename, std::ios::trunc);
    if (!file)
        return false;

    file << "DX11_MOTION 1\n";
    // float を文字列にして読み戻しても同じ値になるよう、有効桁数を9桁にする
    file << std::setprecision(9) << "duration " << m_motionDuration << "\n";
    for (const auto& [boneName, keys] : m_motionKeys)
    {
        file << "bone " << std::quoted(boneName) << "\n";
        for (const auto& key : keys)
        {
            file << "key " << key.time << ' '
                << key.rotation.x << ' ' << key.rotation.y << ' ' << key.rotation.z << ' '
                << key.position.x << ' ' << key.position.y << ' ' << key.position.z << ' '
                << key.scale.x << ' ' << key.scale.y << ' ' << key.scale.z << "\n";
        }
        file << "endbone\n";
    }
    return true;
}

//----------------------------------------------------------------------------
//! .motion ファイルを手続きのモーションとして読み込む
//----------------------------------------------------------------------------
bool CCharacterAnimator::LoadMotion(const std::string& filename)
{
    std::ifstream file(filename);
    if (!file)
        return false;

    std::string token;
    std::string currentBone;
    std::unordered_map<std::string, BoneKeys> loadedKeys;
    float loadedDuration = 1.0f;
    // Sword and Shield Pack から書き出した攻撃のファイル (待機と _safe を除く) は、バインド姿勢が違うため後で補正する
    const bool isImportedSwordAttack =
        filename.find("sword_shield_") != std::string::npos &&
        filename.find("_safe") == std::string::npos &&
        filename.find("idle") == std::string::npos;
    while (file >> token)
    {
        if (token == "DX11_MOTION")
        {
            int version = 0;
            file >> version;
        }
        else if (token == "duration")
            file >> loadedDuration;
        else if (token == "bone")
        {
            std::string requestedBone;
            file >> std::quoted(requestedBone);
            currentBone = FindBone(m_boneNames, { std::string_view(requestedBone) });
            // エディターの変形用の骨の名前「右腕D」と、PMX 本体の「右腕」のどちらで保存されていても、同じ骨へ割り当てる
            if (currentBone.empty() && !requestedBone.empty() && requestedBone.back() == 'D')
            {
                const std::string withoutDeformSuffix = requestedBone.substr(0, requestedBone.size() - 1);
                currentBone = FindBone(m_boneNames, { std::string_view(withoutDeformSuffix) });
            }
            if (currentBone.empty())
            {
                const std::string withDeformSuffix = requestedBone + "D";
                currentBone = FindBone(m_boneNames, { std::string_view(withDeformSuffix) });
            }
            if (currentBone.empty())
                currentBone = requestedBone;
            loadedKeys[currentBone];
        }
        else if (token == "key" && !currentBone.empty())
        {
            MotionKeyframe key;
            file >> key.time
                >> key.rotation.x >> key.rotation.y >> key.rotation.z
                >> key.position.x >> key.position.y >> key.position.z
                >> key.scale.x >> key.scale.y >> key.scale.z;
            loadedKeys[currentBone].push_back(key);
        }
        else if (token == "endbone")
            currentBone.clear();
    }

    for (auto& [name, keys] : loadedKeys)
    {
        SortKeys(keys);
        for (auto& key : keys)
        {
            // 壊れた数値 (無限大と NaN) を含むキーは、回転の無い既定のキーに置き換える
            const auto finite = [](float value) { return std::isfinite(value); };
            if (!finite(key.time) ||
                !finite(key.rotation.x) || !finite(key.rotation.y) || !finite(key.rotation.z) ||
                !finite(key.position.x) || !finite(key.position.y) || !finite(key.position.z) ||
                !finite(key.scale.x) || !finite(key.scale.y) || !finite(key.scale.z))
            {
                key.time = 0.0f;
                key.rotation = Vector3(0.0f, 0.0f, 0.0f);
                key.position = Vector3(0.0f, 0.0f, 0.0f);
                key.scale = Vector3(1.0f, 1.0f, 1.0f);
            }
            if (isImportedSwordAttack)
            {
                const std::string normalized = NormalizeBoneName(name);
                // 元のパックはバインド姿勢が違うため、腕の大きな軌道は残しつつ胴体の回転の範囲 (ラジアン) を制限し、誤ったキーで全身が180度折れないようにする
                if (normalized.find("spine") != std::string::npos)
                {
                    key.rotation.x = std::clamp(key.rotation.x, -1.20f, 1.20f);
                    key.rotation.y = std::clamp(key.rotation.y, -1.20f, 1.20f);
                    key.rotation.z = std::clamp(key.rotation.z, -0.90f, 0.90f);
                }
                else if (normalized.find("shoulder") != std::string::npos)
                {
                    key.rotation.x = std::clamp(key.rotation.x, -1.60f, 1.60f);
                    key.rotation.y = std::clamp(key.rotation.y, -1.60f, 1.60f);
                    key.rotation.z = std::clamp(key.rotation.z, -1.60f, 1.60f);
                }
                key.scale = Vector3(1.0f, 1.0f, 1.0f);
                key.position = Vector3(0.0f, 0.0f, 0.0f);
            }
        }
    }
    if (isImportedSwordAttack)
    {
        // ダウンロードしたクリップは下半身のバインド姿勢が違う
        // 太もも・すね・足首の回転を対象の GLB へ直接適用すると脚が折れて揺れるため、下半身のキーは取り除き、接地した下半身は対象のモデル側で管理する
        for (auto it = loadedKeys.begin(); it != loadedKeys.end();)
        {
            const std::string normalized = NormalizeBoneName(it->first);
            const bool lowerBody =
                normalized.find("hips") != std::string::npos ||
                normalized.find("pelvis") != std::string::npos ||
                normalized == "root" ||
                normalized.find("upleg") != std::string::npos ||
                normalized.find("thigh") != std::string::npos ||
                normalized.find("leftleg") != std::string::npos ||
                normalized.find("rightleg") != std::string::npos ||
                normalized.find("lowerleg") != std::string::npos ||
                normalized.find("calf") != std::string::npos ||
                normalized.find("foot") != std::string::npos ||
                normalized.find("ankle") != std::string::npos ||
                normalized.find("toe") != std::string::npos;
            if (lowerBody)
                it = loadedKeys.erase(it);
            else
                ++it;
        }
    }
    m_motionKeys = std::move(loadedKeys);
    m_dodgeMotion = false;
    m_importedAttackPose = isImportedSwordAttack;
    if (isImportedSwordAttack)
        StripAttackLowerBody();
    m_motionDuration = std::max(loadedDuration, 0.01f);
    m_motionTime = 0.0f;
    m_motionPlaying = false;
    m_useCustomMotion = true;
    m_motionFileLoaded = true;
    m_motionMappedBoneCount = 0;
    for (const auto& [name, keys] : m_motionKeys)
    {
        if (std::find(m_boneNames.begin(), m_boneNames.end(), name) != m_boneNames.end() && !keys.empty())
            ++m_motionMappedBoneCount;
    }
    if (m_motionMappedBoneCount == 0)
    {
        m_importedAttackPose = false;
        BuildFallbackAttackMotion();
    }
    return true;
}

//----------------------------------------------------------------------------
//! .motion ファイルから各骨の最初のキーの回転を待機の姿勢として読み込み、右手の指に剣の握りを加える
//----------------------------------------------------------------------------
bool CCharacterAnimator::LoadIdlePose(const std::string& filename)
{
    std::ifstream file(filename);
    if (!file)
    {
        m_idlePose.clear();
        return false;
    }

    std::string token;
    std::string currentBone;
    std::unordered_map<std::string, bool> captured;
    m_idlePose.clear();
    while (file >> token)
    {
        if (token == "bone")
        {
            std::string requestedBone;
            file >> std::quoted(requestedBone);
            currentBone = FindBone(m_boneNames, { std::string_view(requestedBone) });
            if (currentBone.empty())
                currentBone = requestedBone;
            captured[currentBone] = false;
        }
        else if (token == "key" && !currentBone.empty())
        {
            MotionKeyframe key;
            file >> key.time
                >> key.rotation.x >> key.rotation.y >> key.rotation.z
                >> key.position.x >> key.position.y >> key.position.z
                >> key.scale.x >> key.scale.y >> key.scale.z;
            if (!captured[currentBone])
            {
                // 待機の FBX には、読み込み元の単位での絶対位置とルートの移動 (例: Hips の Y が -15) が含まれる
                // 対象の GLB は正しい初期位置を持っており、この値をコピーすると、倍率を変えた後のキャラクターが地面へ沈み、リターゲットが元データの単位系に依存する
                // そのため、ローカルの回転だけを使い、実際の頂点の範囲から接地させる
                key.position = Vector3(0.0f, 0.0f, 0.0f);
                key.scale = Vector3(1.0f, 1.0f, 1.0f);
                // この GLB では盾の関節 (Shield_joint) が兜の接続にも使われるため、関節の拡大率を0にして盾を隠すことはできない
                // 関節は等倍のままにし、盾のメッシュの部分だけを非表示にする
                if (NormalizeBoneName(currentBone).find("shield") != std::string::npos)
                    key.scale = Vector3(1.0f, 1.0f, 1.0f);
                m_idlePose[currentBone] = MotionKeyToMatrix(key);
                captured[currentBone] = true;
            }
        }
        else if (token == "endbone")
            currentBone.clear();
    }
    // ダウンロードした待機の姿勢では、右手が開いた T ポーズになる
    // 剣は Sword_joint へスキニングされているため、握りを見せるには指だけをローカルの X 軸で曲げればよい
    // 手のひらと手首の動きを崩さず、m_idlePose を攻撃の基準にする全クリップへこの握りを引き継ぐ
    const auto addGripCurl = [this](const char* finger, float proximal, float middle, float distal)
    {
        const float curls[] = { proximal, middle, distal };
        for (int segment = 1; segment <= 3; ++segment)
        {
            const std::string boneName =
                std::string("mixamorig:RightHand") + finger + std::to_string(segment);
            const std::string resolved = FindBone(m_boneNames, { std::string_view(boneName) });
            if (!resolved.empty())
                m_idlePose[resolved] = Matrix4x4::CreateRotationX(curls[segment - 1]);
        }
    };
    // この Mixamo の手の骨のローカルの軸では、X の負の方向が握り込む方向 (角度はラジアン)
    addGripCurl("Index", -0.85f, -1.05f, -0.80f);
    addGripCurl("Middle", -0.90f, -1.10f, -0.85f);
    addGripCurl("Ring", -0.90f, -1.10f, -0.85f);
    addGripCurl("Pinky", -0.95f, -1.15f, -0.90f);
    const std::string thumb1 = FindBone(m_boneNames, { "mixamorig:RightHandThumb1" });
    if (!thumb1.empty())
        m_idlePose[thumb1] = Matrix4x4::CreateRotationZ(0.45f) * Matrix4x4::CreateRotationX(-0.55f);
    return !m_idlePose.empty();
}

