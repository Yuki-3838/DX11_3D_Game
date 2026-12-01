//----------------------------------------------------------------------------
//! @file   CharacterModelProfile.h
//! @brief  プレイヤーのモデルごとの違い（メッシュ、骨の名前、クリップ、剣の扱い）の表と、使うモデルの選択
//! @detail 騎士のモデル (assets/model/Knight) は購入したアセットで、リポジトリには含みません。
//!         騎士のモデルが置いてあれば騎士を使い、無ければ Sword and Shield Pack のモデルを使います。
//!         dev_settings.ini の player_model=paladin で Sword and Shield Pack のモデルに固定できます。
//----------------------------------------------------------------------------
#pragma once

#include <array>
#include <filesystem>
#include <string>
#include <vector>

#include <SimpleMath.h>

#include "CombatAttackTable.h"

using DirectX::SimpleMath::Vector3;

//--------------------------------------------------------------
//! モデルに依存しない骨の呼び名。モデルごとの骨の名前は CharacterModelProfile::canonicalAliases で対応付ける
//! @detail この並びの番号を添字にした表があるため、骨を足すときは並びを変えずに Count の直前へ足します。
//--------------------------------------------------------------
enum class CanonicalJoint : unsigned char
{
    Root, Hips, Spine, Chest, Neck, Head,
    LeftUpperArm, LeftLowerArm, LeftHand,
    RightUpperArm, RightLowerArm, RightHand,
    LeftUpperLeg, LeftLowerLeg, LeftFoot,
    RightUpperLeg, RightLowerLeg, RightFoot,
    Spine1, LeftToe, RightToe,
    Count
};

//--------------------------------------------------------------
//! 移動のブレンドツリーのクリップの並び
//! @detail 前、右、後、左の方向ごとに、歩きと走りの2つを並べます。並びは CCharacterAnimator の移動のクリップの表と一致させてください。
//--------------------------------------------------------------
enum class LocomotionClipSlot : unsigned char
{
    WalkForward, RunForward,
    WalkRight, RunRight,
    WalkBackward, RunBackward,
    WalkLeft, RunLeft,
    Count
};

//  dev_settings.ini で移動のクリップを差し替えるときのキーを返す
//! @param  [in] slot 移動のクリップの並びの位置
//! @return キーの文字列。並びは LocomotionClipSlot と同じ
inline const char* LocomotionClipKey(LocomotionClipSlot slot)
{
    static const char* keys[static_cast<size_t>(LocomotionClipSlot::Count)] = {
        "walk_forward", "run_forward", "walk_right", "run_right",
        "walk_backward", "run_backward", "walk_left", "run_left" };
    return keys[static_cast<size_t>(slot)];
}

//--------------------------------------------------------------
//! プレイヤーのモデルごとの違いをまとめた表
//--------------------------------------------------------------
struct CharacterModelProfile
{
    //--------------------------------------------------------------
    //! @name モデルのファイルと配置
    //--------------------------------------------------------------
    //!@{

    const char* id = "character";       //!< 表を区別する名前
    const char* displayName = "";       //!< ログに出すモデルの名前
    const char* meshPath = "";          //!< メッシュのファイルのパス
    const char* textureDirectory = "";  //!< テクスチャのフォルダー。末尾は "/"

    //! モデルの拡大率。ファイルの単位と大きさをゲームの大きさへ合わせる値
    Vector3 modelScale{1.0f, 1.0f, 1.0f};

    float groundY = -0.3f;              //!< 足を接地させる地面の高さ

    //!@}
    //--------------------------------------------------------------
    //! @name 剣の持たせ方
    //--------------------------------------------------------------
    //!@{

    std::string weaponBone;             //!< 剣を付ける骨の名前。空なら既定の骨

    //! 別のモデルの剣を手に持たせるときの回転（度）。embeddedWeapon が false のときに使う
    Vector3 weaponRotationDegrees{0.0f, 0.0f, 0.0f};

    //! 別のモデルの剣を手に持たせるときの手からの位置のずれ。embeddedWeapon が false のときに使う
    Vector3 weaponHandOffset{0.0f, 0.0f, 0.0f};

    float weaponScale = 1.0f;           //!< 別のモデルの剣の拡大率

    //! 剣がモデルの一部 (weaponBone へスキンした部品) として入っているか
    //! true なら、メッシュ名に embeddedWeaponMeshKeyword を含む部品を剣として扱い、
    //! その頂点を weaponBone で動かした位置から、攻撃判定と軌跡に使う柄と剣先を求める
    //! 剣先は weaponHandBone（握っている手）から遠い側の端
    //! Sword and Shield Pack はこの値を false にし、ファイル名で剣を判断する
    bool embeddedWeapon = false;

    //! embeddedWeapon が true のとき、剣の部品を探すためにメッシュ名と照合する文字列
    std::string embeddedWeaponMeshKeyword = "sword";

    std::string weaponHandBone;         //!< 剣を握る手の骨の名前。空なら既定の骨

    //!@}
    //--------------------------------------------------------------
    //! @name 骨の名前の対応
    //--------------------------------------------------------------
    //!@{

    //! CanonicalJoint ごとの、このモデルでの骨の名前の候補。読み込んだモデルにある名前を使う
    std::array<std::vector<std::string>, static_cast<size_t>(CanonicalJoint::Count)> canonicalAliases;

    //!@}
    //--------------------------------------------------------------
    //! @name クリップを適用する骨 (CCharacterAnimator)
    //--------------------------------------------------------------
    //!@{

    //! 待機・移動・攻撃のクリップを、脚と腰を除くすべての骨へ適用するか
    //! false では背骨と上腕・前腕の7本だけへ適用し、手は剣の握りを保つため、肩・首などは手作業で作った姿勢のまま動かさない
    //! false の動かし方は Mixamo の骨格に合わせて調整したもの
    //! true にすると、肩・手首・手・指・首・頭までクリップどおりに動く
    bool clipsDriveWholeBody = false;

    //! 脚として扱う追加の骨（腰と太ももの間にある骨など）。脚は移動と待機のクリップで動かす
    std::vector<std::string> extraLowerBodyBones;

    //! Sword and Shield Pack 用に作った姿勢のファイル (assets/motion/*.motion) を重ねるか。骨格が違うモデルでは使わない
    bool useLegacyMotionFiles = true;

    //! 攻撃中の腰の回転の取り込み方。CCharacterAnimator::SetAttackHipsRotationMode の既定値
    //! 1 はクリップの腰の回転を休止姿勢へ重ねる。Mixamo のクリップは腰の休止姿勢が単位回転なので、この方法で合う
    //! 2 はクリップの腰の回転をそのまま使う。クリップとモデルを同じリグから書き出した場合に使う
    int attackHipsRotationMode = 1;

    //!@}
    //--------------------------------------------------------------
    //! @name クリップ
    //--------------------------------------------------------------
    //!@{

    //! 移動のブレンドツリーのクリップ。空の位置は同じ歩調の前向きのクリップで代用するため、前向きの歩きは必須
    std::array<std::string, static_cast<size_t>(LocomotionClipSlot::Count)> locomotionClips;

    std::string idleClip;               //!< 待機のクリップ
    std::string impactClip;             //!< 攻撃を受けたときのクリップ
    std::string deathClip;              //!< 力尽きるクリップ。空なら立ったまま

    //! 回避の前転のクリップ。空または読めない場合は CCharacterAnimator::BuildFallbackDodgeMotion で組んだ前転を使う
    //! 回避の移動はプログラムで行うため、その場で回るクリップにする
    std::string dodgeClip;

    //! 力尽きるクリップの腰の水平移動を、キャラクターの位置の移動にするか（倒れながら後ずさる動きなど）
    //! 移動量の計算は Mixamo のクリップの軸（Y が上、Z が前後）を前提にしている
    bool deathRootMotion = true;

    //! 技（コンボ・ダッシュ攻撃）の既定のクリップと時間の組。値は CombatAttackTable.h の DefaultPlayerAttack
    Combat::PlayerAttackSet attackSet = Combat::PlayerAttackSet::SwordShield;

    //!@}
};

//  Sword and Shield Pack（Mixamo のモデルとモーション）の表を作る
//! @return Sword and Shield Pack の表
inline CharacterModelProfile MakeSwordShieldPlayerProfile()
{
    CharacterModelProfile value;
    value.id = "sword_shield_player";
    value.displayName = "Sword and Shield Pack";
    value.meshPath = "assets/model/SwordShieldPack/runtime/SwordShieldPack_Player.glb";
    value.textureDirectory = "assets/model/SwordShieldPack/runtime/";
    value.modelScale = Vector3(10.0f, 10.0f, 10.0f);
    value.groundY = -0.3f;
    value.weaponBone = "mixamorig:Sword_joint";
    value.canonicalAliases[static_cast<size_t>(CanonicalJoint::Root)] = { "root", "Root" };
    value.canonicalAliases[static_cast<size_t>(CanonicalJoint::Hips)] = { "mixamorig:Hips", "Hips", "pelvis" };
    value.canonicalAliases[static_cast<size_t>(CanonicalJoint::Spine)] = { "mixamorig:Spine", "Spine", "spine" };
    value.canonicalAliases[static_cast<size_t>(CanonicalJoint::Chest)] = { "mixamorig:Spine2", "Spine2", "chest" };
    value.canonicalAliases[static_cast<size_t>(CanonicalJoint::Neck)] = { "mixamorig:Neck", "Neck", "neck" };
    value.canonicalAliases[static_cast<size_t>(CanonicalJoint::Head)] = { "mixamorig:Head", "Head", "head" };
    value.canonicalAliases[static_cast<size_t>(CanonicalJoint::LeftUpperArm)] = { "mixamorig:LeftArm", "upperarm.l", "LeftArm" };
    value.canonicalAliases[static_cast<size_t>(CanonicalJoint::LeftLowerArm)] = { "mixamorig:LeftForeArm", "lowerarm.l", "LeftForeArm" };
    value.canonicalAliases[static_cast<size_t>(CanonicalJoint::LeftHand)] = { "mixamorig:LeftHand", "hand.l", "LeftHand" };
    value.canonicalAliases[static_cast<size_t>(CanonicalJoint::RightUpperArm)] = { "mixamorig:RightArm", "upperarm.r", "RightArm" };
    value.canonicalAliases[static_cast<size_t>(CanonicalJoint::RightLowerArm)] = { "mixamorig:RightForeArm", "lowerarm.r", "RightForeArm" };
    value.canonicalAliases[static_cast<size_t>(CanonicalJoint::RightHand)] = { "mixamorig:RightHand", "hand.r", "RightHand" };
    value.canonicalAliases[static_cast<size_t>(CanonicalJoint::LeftUpperLeg)] = { "mixamorig:LeftUpLeg", "upperleg.l", "LeftUpLeg" };
    value.canonicalAliases[static_cast<size_t>(CanonicalJoint::LeftLowerLeg)] = { "mixamorig:LeftLeg", "lowerleg.l", "LeftLeg" };
    value.canonicalAliases[static_cast<size_t>(CanonicalJoint::LeftFoot)] = { "mixamorig:LeftFoot", "foot.l", "LeftFoot" };
    value.canonicalAliases[static_cast<size_t>(CanonicalJoint::RightUpperLeg)] = { "mixamorig:RightUpLeg", "upperleg.r", "RightUpLeg" };
    value.canonicalAliases[static_cast<size_t>(CanonicalJoint::RightLowerLeg)] = { "mixamorig:RightLeg", "lowerleg.r", "RightLeg" };
    value.canonicalAliases[static_cast<size_t>(CanonicalJoint::RightFoot)] = { "mixamorig:RightFoot", "foot.r", "RightFoot" };
    value.canonicalAliases[static_cast<size_t>(CanonicalJoint::Spine1)] = { "mixamorig:Spine1" };
    value.canonicalAliases[static_cast<size_t>(CanonicalJoint::LeftToe)] = { "mixamorig:LeftToeBase" };
    value.canonicalAliases[static_cast<size_t>(CanonicalJoint::RightToe)] = { "mixamorig:RightToeBase" };

    // ファイル名から方向が分からないクリップがあるため、方向の割り当ては各クリップの腰の移動の向きを根拠にしている
    //   walk は前、walk (2) は後ろ、run は前、run (2) は後ろ
    //   strafe (2) は歩きで +X、strafe (3) は走りで +X、strafe は歩きで -X、strafe (4) は走りで -X
    // Mixamo のキャラクターは +Z を向いており、+X がキャラクターの左にあたる
    using Slot = LocomotionClipSlot;
    const auto clip = [&value](Slot slot, const char* file) { value.locomotionClips[static_cast<size_t>(slot)] = file; };
    clip(Slot::WalkForward, "assets/motion/sword and shield walk.fbx");
    clip(Slot::RunForward, "assets/motion/sword and shield run.fbx");
    clip(Slot::WalkRight, "assets/motion/sword and shield strafe.fbx");
    clip(Slot::RunRight, "assets/motion/sword and shield strafe (4).fbx");
    clip(Slot::WalkBackward, "assets/motion/sword and shield walk (2).fbx");
    clip(Slot::RunBackward, "assets/motion/sword and shield run (2).fbx");
    clip(Slot::WalkLeft, "assets/motion/sword and shield strafe (2).fbx");
    clip(Slot::RunLeft, "assets/motion/sword and shield strafe (3).fbx");
    value.idleClip = "assets/motion/sword and shield idle.fbx";
    value.impactClip = "assets/motion/sword and shield impact.fbx";
    value.deathClip = "assets/motion/sword and shield death.fbx";
    value.attackSet = Combat::PlayerAttackSet::SwordShield;
    return value;
}

//  購入した騎士のモデルの表を作る。骨の名前は Blender のリグのもの (pelvis、thighl、armupperr、handr など)
//! @return 騎士のモデルの表
//! @detail 剣は右手の骨 handr.002 へスキンした部品として Knight.fbx に入っています。
//!         騎士の元の歩きは腰を落としたすり足（約1.1m/秒）、走りは剣を前へ突き出した小走り（約1.3m/秒）です。
//!         ゲームの移動の速さ（歩き約2.4m/秒、ダッシュ約5.5m/秒）に合わせると歩きが約2.2倍速、走りが上限の4倍速で再生され、足がばたついて見えます。
//!         そのため、歩き・走り・横歩きには Sword and Shield Pack のクリップを騎士の骨格へ移し替えた Knight_mx_*.fbx を使います。
//!         力尽きるクリップは元のモデルに無いため、Sword and Shield Pack の death を移し替えた Knight_death.fbx を使います。
//!         このクリップは腰の位置の軸が Mixamo と違う（Z が上、-Y が前）ため、ルートモーションは使わず、その場で倒れます。
inline CharacterModelProfile MakeKnightPlayerProfile()
{
    CharacterModelProfile value;
    value.id = "knight_player";
    value.displayName = "Knight";
    value.meshPath = "assets/model/Knight/Knight.fbx";
    value.textureDirectory = "assets/model/Knight/";
    // 元のモデルは足元を0として身長約2.16で、Blender から書き出した FBX はセンチメートルの単位のため216になる
    // 0.082倍で身長約17.7になり、Sword and Shield Pack のモデルと並べたときに同じくらいの大きさに見える
    value.modelScale = Vector3(0.082f, 0.082f, 0.082f);
    value.groundY = -0.3f;
    value.weaponBone = "handr.002";
    value.weaponHandBone = "handr";
    value.embeddedWeapon = true;
    using J = CanonicalJoint;
    const auto alias = [&value](J joint, std::vector<std::string> names) { value.canonicalAliases[static_cast<size_t>(joint)] = std::move(names); };
    alias(J::Hips, { "pelvis" });
    alias(J::Spine, { "spine" });
    alias(J::Spine1, { "spine1" });
    alias(J::Chest, { "CHEST" });
    alias(J::Neck, { "neck" });
    alias(J::Head, { "head" });
    alias(J::LeftUpperArm, { "armupperl" });
    alias(J::LeftLowerArm, { "armlowerl" });
    alias(J::LeftHand, { "handl" });
    alias(J::RightUpperArm, { "armupperr" });
    alias(J::RightLowerArm, { "armlowerr" });
    alias(J::RightHand, { "handr" });
    alias(J::LeftUpperLeg, { "thighl" });
    alias(J::LeftLowerLeg, { "calfl" });
    alias(J::LeftFoot, { "footl" });
    alias(J::LeftToe, { "toesL" });
    alias(J::RightUpperLeg, { "thighr" });
    alias(J::RightLowerLeg, { "calfr" });
    alias(J::RightFoot, { "footr" });
    alias(J::RightToe, { "toesR" });
    value.clipsDriveWholeBody = true;

    // hipl と hipr は pelvis の子で、太もも (thighl、thighr) の親のため、脚と一緒に動かす
    value.extraLowerBodyBones = { "hipl", "hipr" };
    value.useLegacyMotionFiles = false;

    // クリップの腰の回転は休止姿勢（約88度）を含んだ値で、休止姿勢へ重ねると二重に回るため、そのまま使う
    value.attackHipsRotationMode = 2;

    using Slot = LocomotionClipSlot;
    const auto clip = [&value](Slot slot, const char* file) { value.locomotionClips[static_cast<size_t>(slot)] = file; };
    clip(Slot::WalkForward, "assets/model/Knight/anim/Knight_mx_walk.fbx");
    clip(Slot::RunForward, "assets/model/Knight/anim/Knight_mx_run.fbx");
    clip(Slot::WalkRight, "assets/model/Knight/anim/Knight_mx_strafe.fbx");
    clip(Slot::RunRight, "assets/model/Knight/anim/Knight_mx_strafe_4.fbx");
    clip(Slot::WalkBackward, "assets/model/Knight/anim/Knight_mx_walk_2.fbx");
    clip(Slot::RunBackward, "assets/model/Knight/anim/Knight_mx_run_2.fbx");
    clip(Slot::WalkLeft, "assets/model/Knight/anim/Knight_mx_strafe_2.fbx");
    clip(Slot::RunLeft, "assets/model/Knight/anim/Knight_mx_strafe_3.fbx");

    // 騎士の battle_idle は腰を深く落とした構え（腰の高さが脚の長さの0.68倍）で腰が引けて見えるため、
    // Sword and Shield Pack の待機を騎士の骨格へ移し替えたものを使う
    value.idleClip = "assets/model/Knight/anim/Knight_mx_idle.fbx";
    value.impactClip = "assets/model/Knight/anim/Knight_impact.fbx";
    value.deathClip = "assets/model/Knight/anim/Knight_death.fbx";
    value.deathRootMotion = false;

    // 騎士にも Sword and Shield Pack にも前転のクリップが無いため、Unity の無料アセット
    // 「RPG Character Mecanim Animation Pack FREE」の跳び込み前転を騎士の骨格へ移し替えたものを使う
    // ファイルが無い環境ではプログラムで組んだ前転になる
    value.dodgeClip = "assets/model/Knight/anim/Knight_roll.fbx";
    value.attackSet = Combat::PlayerAttackSet::Knight;
    return value;
}

//  騎士のモデルのファイルが置いてあるかを調べる。購入したアセットのため、リポジトリを取得しただけの環境には無い
//! @retval true  騎士のモデルがある
//! @retval false 騎士のモデルが無い
inline bool KnightPlayerModelAvailable()
{
    std::error_code error;
    return std::filesystem::exists(MakeKnightPlayerProfile().meshPath, error);
}

namespace PlayerModelDetail
{

//  選んだモデルの表を指すポインターの置き場所を返す。未選択の間は nullptr
//! @return ポインターへの参照。書き換えると選んだモデルが変わる
inline const CharacterModelProfile*& Active()
{
    static const CharacterModelProfile* active = nullptr;
    return active;
}
}    // namespace PlayerModelDetail

//  使うプレイヤーのモデルを選ぶ。騎士を選んでもモデルが置いていなければ Sword and Shield Pack にする
//! @param  [in] id "paladin" または "sword_shield" なら Sword and Shield Pack、それ以外は騎士
//! @return 選んだモデルの表
//! @detail GameScene の初期化の最初に1回呼びます。以降の GetPlayerModelProfile はこの関数で選んだ表を返します。
inline const CharacterModelProfile& SelectPlayerModelProfile(const std::string& id)
{
    static const CharacterModelProfile swordShield = MakeSwordShieldPlayerProfile();
    static const CharacterModelProfile knight = MakeKnightPlayerProfile();
    const bool wantKnight = id != "paladin" && id != "sword_shield";
    PlayerModelDetail::Active() = (wantKnight && KnightPlayerModelAvailable()) ? &knight : &swordShield;
    return *PlayerModelDetail::Active();
}

//  選んだプレイヤーのモデルの表を返す。まだ選んでいなければ騎士を選ぶ
//! @return 選んだモデルの表
inline const CharacterModelProfile& GetPlayerModelProfile()
{
    if (PlayerModelDetail::Active() == nullptr)
        SelectPlayerModelProfile("knight");
    return *PlayerModelDetail::Active();
}
