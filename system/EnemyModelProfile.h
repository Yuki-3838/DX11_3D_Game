//----------------------------------------------------------------------------
//! @file   EnemyModelProfile.h
//! @brief  敵(ドラゴン)のモデルごとの違いをまとめた表と、使うモデルの選択
//! @detail 首、尾、脚などの骨の名前、拡大率、クリップ、口先や尾の先の延ばし方はモデルごとに違うため、
//!         骨は名前ではなく EnemyBone の役割で指定し、名前はこの表から読み出します。
//!         Cethiel のドラゴンはリポジトリに含む無料のモデル、Wyvern はリポジトリに含めない購入したモデルです。
//----------------------------------------------------------------------------
#pragma once

#include <array>
#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

#include "CombatAttackTable.h"
#include "CombatHitShapes.h"

//--------------------------------------------------------------
//! ゲーム側が使う骨の役割
//! @detail 役割の骨が無いモデルは、骨の名前を空にします。
//--------------------------------------------------------------
enum class EnemyBone : unsigned char
{
    Body,           //!< 胴の中心。照準、地響きの位置、接地の確認に使う
    Neck1,          //!< 首の根元
    Neck2,
    Neck3,          //!< 首の先。頭の通り道の根元
    JawUpper,       //!< 上あご。飛来の場面で頭を起こす
    JawLower,       //!< 下あご。咆哮と火球で口を開ける

    //! 口先の向きの根元。MouthTo へ向かう向きの先に口先がある
    MouthFrom,

    MouthTo,        //!< 口先の向きの先
    Tail1,          //!< 尾の根元寄り
    Tail2,

    //! 尾の先寄り。先端はここから Tail2 から Tail3 への向きへ延ばす
    Tail3,

    FrontUpperL,
    FrontUpperR,
    FrontLowerL,
    FrontLowerR,
    FrontFootL,     //!< 踏んだ瞬間に土煙を出す前左の足
    FrontFootR,
    BackUpperL,
    BackUpperR,
    BackLowerL,
    BackLowerR,
    BackFootL,
    BackFootR,

    //! 右前脚の先。爪で振り下ろす攻撃の通り道に使う
    RightClaw,

    WingRootL,      //!< 手続きで広げる翼の付け根
    WingRootR,
    WingTipL,
    WingTipR,

    //! 息づかいで胸を上下させる腰寄りの背骨。無いモデルは胸を動かさない
    BreathSpine,

    //! 前脚の足首。胸を上下させても前足を地面に残す IK で使う
    FrontAnkleL,

    FrontAnkleR,

    //! 胸から前を左右へひねる背骨(BreathSpine より先)。無いモデルはひねらない
    ChestTwist,

    //! 後脚の足首(かかと)。尾回転で後ろ足を地面に固定する IK で使う
    BackAnkleL,

    BackAnkleR,

    //! 左前脚の先。叩き付けの2連で左右反転した2発目の爪の通り道に使う。無いモデルは空
    LeftClaw,

    Count           //!< 役割の数
};

//--------------------------------------------------------------
//! 攻撃の通り道(軌跡)と、地面を打つ演出を出す部位
//--------------------------------------------------------------
enum class EnemyStrikePart : unsigned char
{
    Head,         //!< 首の先から口先まで
    RightClaw,    //!< 右前脚の爪
    Tail,         //!< 尾

    //! 左前脚の爪。右前脚のクリップを左右反転して振る、叩き付けの2連の2発目だけで使う
    LeftClaw,

    Count         //!< 部位の数。部位ごとの配列の要素数に使う
};

//--------------------------------------------------------------
//! 攻撃の種類ごとの専用クリップ
//! @detail 戦闘の時間(予兆、判定、隙)は CombatAttackTable.h の表で決まっていて、モデルを替えても変えません。
//!         予兆を見て避ける遊びの手触りを保つためです。クリップはその時間に合わせて伸び縮みさせ、
//!         戦闘の当たる瞬間に impact の位置が来るように再生します。
//--------------------------------------------------------------
struct EnemyAttackClipBinding
{
    //! クリップのファイル。空なら専用クリップを使わず、共通の攻撃クリップを使う
    std::string clipFile;

    float clipStart = 0.0f;    //!< 再生を始める位置(クリップの秒)

    //! 当たる瞬間(クリップの秒)。骨の動きを測って決めた値
    float impact = 0.0f;

    float clipEnd = 0.0f;      //!< 再生を終える位置(クリップの秒)
    EnemyStrikePart strikePart = EnemyStrikePart::Head;

    //! 振る部位が届く距離の内側の端（敵の中心からプレイヤーまで。表の長さ）。0 なら間合いを取り直さない
    //! クリップは後ろ足を地面に着けたまま振るため、届く距離の範囲は変わらない
    //! これより近い相手 (懐) からは、予兆の前に後ろ歩きで standDistance まで下がり、止まってから振る
    float minStandDistance = 0.0f;

    float standDistance = 0.0f;    //!< 懐の相手から下がって取り直す距離（表の長さ）

    //! 叩き付けの2連の2発目で、左右反転したクリップを再生し始める位置（クリップの秒）。0 なら2連にしない
    //! 前脚を振り上げている途中の時刻にし、1発目を振り下ろした後に短い振り上げを見せてから impact へ進める
    float comboClipStart = 0.0f;

    //  専用クリップがあるか
    bool Valid() const { return !clipFile.empty(); }
};

//--------------------------------------------------------------
//! 壁に押し出すときに、体を骨の位置の球で表す1個分
//! @detail 半径は combatReferenceScale の大きさのときのワールドの長さで、実際には Combat::EnemyReachScale を掛けます。
//--------------------------------------------------------------
struct EnemyBodySphere
{
    std::string bone;        //!< 球の中心にする骨の名前
    float radius = 0.0f;
};

//--------------------------------------------------------------
//! 部位ごとの当たり判定(CombatHitShapes.h)のカプセルの半径
//! @detail 骨と骨を結ぶ線分をこの半径で太らせて、受ける形と攻撃する形にします。
//!         半径は combatReferenceScale の大きさのときのワールドの長さで、実際には Combat::EnemyReachScale を掛けます。
//!         値は壁の押し出しの球(bodySpheres)の半径を元にしています。
//--------------------------------------------------------------
struct EnemyHitRadii
{
    //--------------------------------------------------------------
    //! @name プレイヤーの剣が当たる受ける形
    //--------------------------------------------------------------
    //!@{

    // 頭は首の先(Neck3)から口先までを2つに分け、後ろ(頭蓋、顎の付け根)を太く、前(鼻先)を細くする
    // 1本の太いカプセルにすると、鼻先の周りと口先の先(カプセルの丸い端)が大きくはみ出す
    // Wyvern の頂点を測ると、芯からの距離の75%点は後ろから 9.6 / 6.5 / 2.4 / 1.8 で、1本で覆う半径は 7.3 になる
    float head = 4.5f;          //!< 頭の後ろ半分(頭蓋)

    //! 頭の前半分(鼻先)。丸い端が口先で止まるよう、芯の先はこの半径だけ手前で止める
    float headSnout = 1.8f;

    //! 頭の芯を後ろと前に分ける位置(0 = 首の先、1 = 口先)
    float headSplit = 0.5f;

    //! 鼻先の丸い端が口先の点からさらに先へ届く長さ。口先の点がモデルの先端より内側にあるモデルに使う
    float headSnoutReach = 0.0f;

    float neck = 5.0f;
    float body = 8.0f;
    float tail = 4.0f;
    float tailTip = 3.0f;
    float upperLeg = 3.5f;
    float lowerLeg = 2.5f;
    float wing = 2.5f;

    //!@}
    //--------------------------------------------------------------
    //! @name プレイヤーに当たる攻撃する形
    //--------------------------------------------------------------
    //!@{

    // 見た目の太さに合わせ、大きくしすぎない。太くすると懐にいても当たる

    //! 噛みつきと頭を振る攻撃の、頭の後ろ半分
    float strikeHead = 4.5f;

    //! 噛みつきと頭を振る攻撃の、頭の前半分(噛みつく口先)
    float strikeHeadSnout = 2.0f;

    float strikeClaw = 3.0f;
    float strikeTail = 3.5f;

    //!@}
};

//--------------------------------------------------------------
//! 役割の骨(EnemyBone)では表せない部位の受ける形
//! @detail 骨の名前を順に結んだ線分を、同じ半径のカプセルにします。
//!         Wyvern の翼(前脚の手首から伸びる2本の指と、その間の膜)のように、モデルにしか無い骨に使います。
//!         半径は EnemyHitRadii と同じく combatReferenceScale の大きさのときの長さです。
//--------------------------------------------------------------
struct EnemyHitChain
{
    std::vector<std::string> bones;    //!< 順に結ぶ骨の名前
    float radius = 3.0f;
    Combat::HitPart part = Combat::HitPart::Body;

    //! 最後の骨より先にある端の位置(最後の骨のローカル座標)。0 なら最後の骨で止める。尾の先の棘のように、骨の先にも体がある部位に使う
    Vector3 tipLocal = Vector3(0.0f, 0.0f, 0.0f);
};

//--------------------------------------------------------------
//! 敵のモデル1体ぶんの設定
//! @detail 長さの単位は、特に書いていないものはモデルの長さ(拡大前)です。
//--------------------------------------------------------------
struct EnemyModelProfile
{
    //--------------------------------------------------------------
    //! @name モデルの読み込み
    //--------------------------------------------------------------
    //!@{

    const char* id = "";
    const char* displayName = "";
    const char* meshId = "";    //!< MeshManager に登録する名前
    const char* meshPath = "";
    const char* textureDirectory = "";
    float modelScale = 1.0f;

    //!@}
    //--------------------------------------------------------------
    //! @name 骨の役割と当たり判定の形
    //--------------------------------------------------------------
    //!@{

    //! EnemyBone の役割の順に並べた骨の名前
    std::array<std::string, static_cast<size_t>(EnemyBone::Count)> bones;

    //! 口先 = MouthTo + (MouthTo - MouthFrom) * この値
    float mouthExtend = 0.0f;

    //! 尾の攻撃の形と通り道を作る骨の名前。根元から先へ並べる。空なら役割の骨(Tail1、Tail2、Tail3)と tailTipExtend で作る
    std::vector<std::string> tailBones;

    //! 尾の先の位置(tailBones の最後の骨のローカル座標)。先が反った尾は、骨を真っすぐ延ばすと先端から外れるので位置で持つ
    Vector3 tailTipLocal = Vector3(0.0f, 0.0f, 0.0f);

    //! tailBones が空のモデルの尾の先 = Tail3 + (Tail3 - Tail2) * この値
    float tailTipExtend = 0.0f;

    //! 頭の通り道の先 = 口先 + (口先 - Neck3) * この値
    float headTrailExtend = 0.0f;

    float mouthRadius = 4.0f;
    float tailTipRadius = 3.0f;
    std::vector<EnemyBodySphere> bodySpheres;
    EnemyHitRadii hitRadii;

    //! 役割の骨の形に足す受ける形
    std::vector<EnemyHitChain> extraHurtChains;

    //! 脚の受ける形を役割の骨(上、下、足)で作るか。false なら脚も extraHurtChains で表す
    //! Wyvern は足首と手首で大きく曲がるため、脛から指へ真っすぐ結ぶと足首が形から外れる
    bool hurtLegsFromRoles = true;

    //! 尾の受ける形を役割の骨(Tail1〜Tail3 と先の延長)で作るか。false なら尾も extraHurtChains で表す
    bool hurtTailFromRoles = true;

    //!@}
    //--------------------------------------------------------------
    //! @name クリップ
    //--------------------------------------------------------------
    //!@{

    // クリップのファイルが空なら、そのクリップは使わない
    std::string idleClip;
    std::string walkClip;

    //! 近づく、下がる、突進のように速く動く間に使う
    std::string runClip;

    //! 共通の攻撃クリップ。専用のクリップが無い攻撃に使う
    std::string attackClip;

    std::string dieClip;

    //! 飛来の場面と登場の落下中に使う。無ければ待機の姿勢に手続きで翼を広げる
    std::string flyClip;

    //! その場で足を踏み替えて左へ回るクリップ。向き直りと尾回転で使う
    //! 空なら歩きのクリップを速く回して代わりにする(前へ歩く脚のまま体だけ回るので、滑って見える)
    std::string turnLeftClip;

    //! その場で足を踏み替えて右へ回るクリップ。空の場合の扱いは turnLeftClip と同じ
    std::string turnRightClip;

    //! 踏み替えのクリップを1倍で再生したときに見合う回る速さ(度/秒)。実際に回っている速さから再生の速さを決める
    float turnClipDegreesPerSecond = 60.0f;

    //! 左回りの尾回転のモーション。溜め、半回転、一拍、隙を1本にまとめ、体の向きの回転(半回転)も含む
    //! 区切りの並びは Combat::EnemySpinClipSeconds を参照。tools/blender_make_wyvern_tail_spin.py で作る
    //! 空(またはファイルが無い)なら、待機の立ち姿勢を手続きで回し、足を IK で運ぶ
    std::string tailSpinLeftClip;

    //! 右回りの尾回転のモーション。扱いは tailSpinLeftClip と同じ
    std::string tailSpinRightClip;

    //! 立ち止まっている間(隙、予兆、怯みなど)に待機のクリップをループで流すか
    //! false なら待機の最初のコマで止める(Cethiel は待機の途中で上体を起こして後ろ足が浮き、影が離れるため)
    //! 止めたままだと剥製のように固まって見えるので、足が浮かない待機のあるモデルは true にする
    bool loopIdleClip = false;

    //! 怯み(殴られてのけぞる)のクリップ。空なら立ち姿勢に手続きで体を傾ける
    std::string damageClip;

    //! 威嚇(攻撃の合間に、うなって頭を振る)のクリップ。空なら威嚇しない
    std::string threatClip;

    //! 瀕死のときの足を引きずる歩き。空ならふだんの歩きと走りのまま
    std::string weakWalkClip;

    //! 瀕死の歩きで地面に着いた足が後ろへ流れる速さ(モデルの長さ/秒)
    float weakWalkGroundSpeed = 0.0f;

    //!@}
    //--------------------------------------------------------------
    //! @name 翼を兼ねる前脚
    //--------------------------------------------------------------
    //!@{

    //! 前脚が翼を兼ねているか(Wyvern)。true なら前脚を振り上げる手続きの構え(frontLegLift)を使わない
    bool frontLegsAreWings = false;

    //! 前脚の IK(足を地面に留める、浮かせる)で、向きを元のまま残す前腕の子の骨(左、右)
    //! 翼膜の付け根を入れる。入れないと、前腕を回したぶん膜の先が床へ振り下ろされて突き抜ける
    std::array<std::vector<std::string>, 2> frontLegKeepOrientation;

    //!@}
    //--------------------------------------------------------------
    //! @name 攻撃の専用クリップ
    //--------------------------------------------------------------
    //!@{

    EnemyAttackClipBinding slamClip;     //!< 叩き付け
    EnemyAttackClipBinding biteClip;     //!< 噛みつき
    EnemyAttackClipBinding sweepClip;    //!< 薙ぎ払い

    //!@}
    //--------------------------------------------------------------
    //! @name 移動の速さと戦闘の大きさの基準
    //--------------------------------------------------------------
    //!@{

    //! 歩きのクリップを1倍で再生したときに、地面に着いた足が後ろへ流れる速さ(モデルの長さ/秒)
    //! 0 なら決め打ちの速さでキーを送る(Cethiel)
    //! 0 より大きければ、足が地面を滑らないよう、実際の移動の速さに合わせて再生の速さを決める
    float walkGroundSpeed = 0.0f;

    //! 走りのクリップの、地面に着いた足が後ろへ流れる速さ(モデルの長さ/秒)。扱いは walkGroundSpeed と同じ
    float runGroundSpeed = 0.0f;

    //! 戦闘の距離(間合い、攻撃の届く距離)と移動の速さの表がそのまま合う拡大率
    //! 実際の拡大率がこの何倍かを Combat::EnemyReachScale にする
    //! 0 なら倍率1(Cethiel。表はこのドラゴンの大きさで決めてある)
    float combatReferenceScale = 0.0f;

    //! プレイヤーと押し合う胴の球の中心の前後の位置。向きは敵の位置の座標で、前が -Z
    //! 半径が 0 ならモデル全体を包む球を使う(Cethiel)
    //! 尾や翼まで包む球では、長い体の Wyvern ではプレイヤーが頭へ近づけない
    float bodyCollisionForward = 0.0f;

    //! プレイヤーと押し合う胴の球の半径
    float bodyCollisionRadius = 0.0f;

    //!@}
    //--------------------------------------------------------------
    //! @name 登場の演出
    //--------------------------------------------------------------
    //!@{

    // 空から降りてきて着地し、少し間を置いて吠える
    float introFallSeconds = 1.35f;    //!< 降りてくる時間(秒)
    float introFallHeight = 150.0f;    //!< 降り始めの高さ

    //! 降り始めの位置を着地点からどれだけ奥(プレイヤーと反対)へ置くか
    float introFallBack = 0.0f;

    float introRoarDelay = 0.12f;      //!< 着地から咆哮の声までの秒

    //! 咆哮のクリップ。空なら待機の姿勢に手続きで首とあごを動かす(Cethiel)
    //! 声(SoundManager::PlayEnemyRoar)の鳴り始めに roarSoundStart、声が大きい間の終わりに roarHoldEnd が
    //! 来るように伸び縮みさせる(どちらもクリップの秒)
    std::string roarClip;

    float roarOpenStart = 0.0f;     //!< 大きく口を開け始める位置
    float roarSoundStart = 0.0f;    //!< 声の鳴り始めに合わせる位置
    float roarHoldEnd = 0.0f;       //!< 口を閉じ始める位置
    float roarClipEnd = 0.0f;       //!< 終わりの位置

    //!@}

    //! クリップの拡大のキーを使うか(CAnimationMesh::SetUseAnimationScaleKeys)
    //! Unreal Engine の FBX はアーマチュアのキーに100倍の拡大があり、使わないと体が1/100に縮む
    bool useAnimationScaleKeys = false;

    //--------------------------------------------------------------
    //! @name 取得
    //--------------------------------------------------------------
    //!@{

    //  役割の骨の名前を返す。無いモデルは空
    const std::string& Bone(EnemyBone role) const { return bones[static_cast<size_t>(role)]; }

    //  役割の骨の名前を C 文字列で返す
    const char* BoneName(EnemyBone role) const { return Bone(role).c_str(); }

    //  役割の骨がモデルにあるか
    bool HasBone(EnemyBone role) const { return !Bone(role).empty(); }

    //  攻撃の種類の専用クリップを返す
    //! @param  [in] kind 攻撃の種類
    //! @return 専用クリップ。専用クリップが無い場合は nullptr
    const EnemyAttackClipBinding* AttackClipFor(Combat::EnemyAttackKind kind) const
    {
        const EnemyAttackClipBinding* binding = nullptr;
        switch (kind)
        {
        case Combat::EnemyAttackKind::Slam:  binding = &slamClip; break;
        case Combat::EnemyAttackKind::Bite:  binding = &biteClip; break;
        case Combat::EnemyAttackKind::Sweep: binding = &sweepClip; break;
        default: break;
        }
        return binding != nullptr && binding->Valid() ? binding : nullptr;
    }

    //!@}
};

//  Cethiel のドラゴンの設定を返す
//! @return 初回の呼び出しで作り、以後は同じ設定を返す
inline const EnemyModelProfile& GetCethielDragonProfile()
{
    static const EnemyModelProfile profile = [] {
        EnemyModelProfile p;
        p.id = "cethiel";
        p.displayName = "Cethiel Dragon";
        p.meshId = "cethiel_dragon";
        p.meshPath = "assets/model/CethielDragon/dragon.dae";
        p.textureDirectory = "assets/model/CethielDragon/";
        // ほぼ1単位の大きさで作られているため、プレイヤーと並べたときに大型の敵として見える倍率へ拡大する
        p.modelScale = 60.0f;
        const auto set = [&p](EnemyBone role, const char* name) { p.bones[static_cast<size_t>(role)] = name; };
        set(EnemyBone::Body, "Armature_back2");
        set(EnemyBone::Neck1, "Armature_neck1");
        set(EnemyBone::Neck2, "Armature_neck2");
        set(EnemyBone::Neck3, "Armature_neck3");
        set(EnemyBone::JawUpper, "Armature_jaw_upper");
        set(EnemyBone::JawLower, "Armature_jaw_lower");
        set(EnemyBone::MouthFrom, "Armature_neck3");
        set(EnemyBone::MouthTo, "Armature_jaw_upper");
        set(EnemyBone::Tail1, "Armature_tail1");
        set(EnemyBone::Tail2, "Armature_tail2");
        set(EnemyBone::Tail3, "Armature_tail3");
        set(EnemyBone::FrontUpperL, "Armature_leg_front_upper_L");
        set(EnemyBone::FrontUpperR, "Armature_leg_front_upper_R");
        set(EnemyBone::FrontLowerL, "Armature_leg_front_lower_L");
        set(EnemyBone::FrontLowerR, "Armature_leg_front_lower_R");
        set(EnemyBone::FrontFootL, "Armature_leg_front_foot_L");
        set(EnemyBone::FrontFootR, "Armature_leg_front_foot_R");
        set(EnemyBone::BackUpperL, "Armature_leg_back_upper_L");
        set(EnemyBone::BackUpperR, "Armature_leg_back_upper_R");
        set(EnemyBone::BackLowerL, "Armature_leg_back_lower_L");
        set(EnemyBone::BackLowerR, "Armature_leg_back_lower_R");
        set(EnemyBone::BackFootL, "Armature_leg_back_foot_L");
        set(EnemyBone::BackFootR, "Armature_leg_back_foot_R");
        set(EnemyBone::WingRootL, "Armature_wing_lower_L");
        set(EnemyBone::WingRootR, "Armature_wing_lower_R");
        set(EnemyBone::WingTipL, "Armature_wing_upper_L");
        set(EnemyBone::WingTipR, "Armature_wing_upper_R");
        // 上あごの骨はあごの付け根にあるので、延ばさないと火球が頭の中から出てくる
        p.mouthExtend = 0.6f;
        // 最後の骨(tail3)は尾の途中にあるので、tail2 から tail3 までの長さぶん延ばす
        p.tailTipExtend = 1.0f;
        // 口先までだと帯がほとんど頭の中に入り、頭に隠れて見えないため、口先より先まで延ばす
        p.headTrailExtend = 0.35f;
        p.mouthRadius = 4.0f;
        p.tailTipRadius = 3.0f;
        // 半径は体の太さ(胴は横幅約23の半分)
        p.bodySpheres = {
            { "Armature_jaw_upper", 6.0f },
            { "Armature_neck3", 7.0f },
            { "Armature_neck2", 7.0f },
            { "Armature_neck1", 8.0f },
            { "Armature_back1", 11.0f },
            { "Armature_back2", 11.0f },
            { "Armature_tail1", 7.0f },
            { "Armature_tail2", 5.0f },
            { "Armature_tail3", 4.0f },
            { "Armature_leg_front_foot_L", 4.0f },
            { "Armature_leg_front_foot_R", 4.0f },
            { "Armature_leg_back_foot_L", 4.0f },
            { "Armature_leg_back_foot_R", 4.0f },
        };
        // 部位ごとの判定の太さ。上の球と同じく、胴は横幅約23の半分
        // 頭は前後でほぼ同じ太さ(頂点の芯からの距離が約5)で、口先の点より約4先まで顔がある
        p.hitRadii.head = 5.5f;
        p.hitRadii.headSnout = 5.0f;
        p.hitRadii.headSnoutReach = 4.0f;
        p.hitRadii.neck = 7.0f;
        p.hitRadii.body = 11.0f;
        p.hitRadii.tail = 5.5f;
        p.hitRadii.tailTip = 3.5f;
        p.hitRadii.upperLeg = 4.5f;
        p.hitRadii.lowerLeg = 3.5f;
        p.hitRadii.wing = 3.0f;
        p.hitRadii.strikeHead = 5.5f;
        p.hitRadii.strikeHeadSnout = 5.0f;
        p.hitRadii.strikeClaw = 3.5f;
        p.hitRadii.strikeTail = 4.0f;
        p.idleClip = "assets/model/CethielDragon/dragon_idle.dae";
        p.walkClip = "assets/model/CethielDragon/dragon_walk.dae";
        p.attackClip = "assets/model/CethielDragon/dragon_attack.dae";
        p.dieClip = "assets/model/CethielDragon/dragon_die.dae";
        return p;
    }();
    return profile;
}

//  Wyvern の設定を返す
//! @return 初回の呼び出しで作り、以後は同じ設定を返す
inline const EnemyModelProfile& GetWyvernProfile()
{
    static const EnemyModelProfile profile = [] {
        EnemyModelProfile p;
        p.id = "wyvern";
        p.displayName = "Wyvern";
        p.meshId = "wyvern";
        // Unreal Engine から tools/ue_export_fbx.py で書き出した FBX(cm 単位、Z 上向き)
        // 左手系へ変換すると頭が -Y、上が -Z で、Cethiel のドラゴンと同じ向きなので回転の補正は要らない
        p.meshPath = "assets/model/Wyvern/SK_Wyvern.FBX";
        // マテリアルにベースカラーのテクスチャが書かれていないので、
        // マテリアル名と同じ名前の画像(M_Wyvern_Body1_Inst.jpg など)をこのフォルダから読む
        p.textureDirectory = "assets/model/Wyvern/";
        // 狩りゲームの大型飛竜とハンターの大きさの比に合わせる
        // 代表的な飛竜(全長 約17m)はハンター(約1.7m)の約10倍の長さなので、
        // 頭から尾の先まで(約2250cm)がプレイヤーの身長(約18)の10倍 = 約180 になる倍率にする
        // このとき背中の高さ(骨盤 約291cm)は約23で、プレイヤーの約1.3倍
        // 0.11 では長さが14倍、背中が1.8倍で大きすぎ、0.055 では長さが7倍で小さすぎる
        p.modelScale = 0.08f;
        // 0.055 のとき(背中の高さが Cethiel のドラゴンと同じ約17)、噛みつきで頭が届く距離(約39)と
        // 尾の薙ぎ払い(約58)が、攻撃の届く距離の表(噛みつき34、薙ぎ払い55 + プレイヤーの太さ5)とほぼ合う
        // それより大きくしたぶんだけ、間合い、届く距離、歩幅を同じ割合で伸ばす(0.08 なら約1.45倍)
        p.combatReferenceScale = 0.055f;
        // 胴(肩 約-313cm 〜 腰 約+65cm)を包む球。中心は胸と腰の間
        p.bodyCollisionForward = -150.0f;
        p.bodyCollisionRadius = 230.0f;
        // 奥の空から滑るように降りてきて、羽ばたきで速さを殺しながら着地する
        p.introFallSeconds = 2.6f;
        p.introFallHeight = 230.0f;
        p.introFallBack = 260.0f;
        // 着地してから、頭を低く下げてうなり(Scream の0〜1秒)、首を持ち上げて吠える
        p.introRoarDelay = 1.0f;
        // Scream: 0.1〜0.8秒に小さくうなり、1.1秒から口を大きく開け(1.7秒で開き切る)、
        // 2.7秒まで開いたまま吠え、3.3秒で閉じる(あごの骨の回転を測った値)
        p.roarClip = "assets/model/Wyvern/anim/Anim_Wyvern_Scream.fbx";
        p.roarOpenStart = 1.05f;
        p.roarSoundStart = 1.40f;
        p.roarHoldEnd = 2.75f;
        p.roarClipEnd = 3.40f;
        const auto set = [&p](EnemyBone role, const char* name) { p.bones[static_cast<size_t>(role)] = name; };
        set(EnemyBone::Body, "spine1");
        set(EnemyBone::Neck1, "neck1");
        set(EnemyBone::Neck2, "neck2");
        set(EnemyBone::Neck3, "Head");
        set(EnemyBone::JawLower, "Jaw");
        // Head の骨は頭の付け根にあり、鼻先(約216cm先)までは首の最後の骨の長さ(約83cm)の約2.6倍
        set(EnemyBone::MouthFrom, "neck2");
        set(EnemyBone::MouthTo, "Head");
        // 尾は10本の骨。構えで曲げる3本を根元、中、先寄りから選ぶ
        set(EnemyBone::Tail1, "tail_002");
        set(EnemyBone::Tail2, "tail_005");
        set(EnemyBone::Tail3, "tail_008");
        set(EnemyBone::FrontUpperL, "front_UpperLeg_L");
        set(EnemyBone::FrontUpperR, "front_UpperLeg_R");
        set(EnemyBone::FrontLowerL, "front_Shin_L");
        set(EnemyBone::FrontLowerR, "front_Shin_R");
        // 足首の骨は浮いている(後脚はかかとが高い)ので、地面に着く指の付け根で踏んだかを見る
        set(EnemyBone::FrontFootL, "front_toe_Middle1_L");
        set(EnemyBone::FrontFootR, "front_toe_Middle1_R");
        set(EnemyBone::BackUpperL, "back_UpperLeg_L");
        set(EnemyBone::BackUpperR, "back_UpperLeg_R");
        set(EnemyBone::BackLowerL, "back_Shin_L");
        set(EnemyBone::BackLowerR, "back_Shin_R");
        set(EnemyBone::BackFootL, "back_toe_Middle1_L");
        set(EnemyBone::BackFootR, "back_toe_Middle1_R");
        set(EnemyBone::RightClaw, "front_toe_Middle3_R");
        set(EnemyBone::LeftClaw, "front_toe_Middle3_L");
        // 息づかいでは spine2 から先(胸、肩、首、頭)を持ち上げ、前足は足首からの IK で地面に残す
        set(EnemyBone::BreathSpine, "spine2");
        set(EnemyBone::FrontAnkleL, "front_Foot_L");
        set(EnemyBone::FrontAnkleR, "front_Foot_R");
        set(EnemyBone::BackAnkleL, "back_Foot_L");
        set(EnemyBone::BackAnkleR, "back_Foot_R");
        // 背骨のしなりでは spine3 から先(胸、肩、前脚、首)を左右へひねる
        set(EnemyBone::ChestTwist, "spine3");
        // 前脚が翼になっている(膜が前脚に付いている)ため、前脚を振り上げる手続きの構えは使わない
        // 突進の溜めで地面を掻く動きにすると、翼ごとばたついて見える
        p.frontLegsAreWings = true;
        // 翼膜(winger_*)は前腕(front_Shin)の子で、手首から後ろ上へ伸びている
        p.frontLegKeepOrientation = { {
            { "winger_Outer_L", "winger_Inner_L" },
            { "winger_Outer_R", "winger_Inner_R" } } };
        // 翼は前脚に付いていて、飛ぶ動きはクリップ(Fly)にあるため、手続きで広げる翼は使わない
        // 翼の受ける形: 前脚の手首から2本の指(Inner は上へ高く伸びる前縁、Outer は体の横を後ろへ伸びる)が出て、
        // その間に膜が張っている。指の骨に沿ったカプセルと、2本の指の同じ段どうしを結ぶカプセルで膜を覆う
        for (const char* side : { "L", "R" })
        {
            const Combat::HitPart part = std::string(side) == "L" ? Combat::HitPart::WingL : Combat::HitPart::WingR;
            const auto bone = [side](const char* base) { return std::string(base) + "_" + side; };
            // 膜は薄く、頂点は指や結んだ線から1〜2しか離れていないので細くする。半径 2.5 では膜の両側へ約2はみ出す
            p.extraHurtChains.push_back({ { bone("winger_Inner"), bone("winger_Inner_001"), bone("winger_Inner_002"),
                bone("winger_Inner_003"), bone("winger_Inner_004") }, 1.8f, part });
            p.extraHurtChains.push_back({ { bone("winger_Outer"), bone("winger_Outer_001"), bone("winger_Outer_002"),
                bone("winger_Outer_003") }, 1.8f, part });
            p.extraHurtChains.push_back({ { bone("winger_Inner_001"), bone("winger_Outer_001") }, 2.4f, part });
            p.extraHurtChains.push_back({ { bone("winger_Inner_002"), bone("winger_Outer_002") }, 2.4f, part });
            p.extraHurtChains.push_back({ { bone("winger_Inner_003"), bone("winger_Outer_003") }, 2.4f, part });
            p.extraHurtChains.push_back({ { bone("winger_Inner_004"), bone("winger_Outer_003") }, 2.4f, part });
        }
        // 脚は 付け根→膝(肘)→足首(手首)→指 の3本に分ける。後脚はかかとが高く後ろへ曲がり、
        // 前脚は手首から翼の指が出るので、脛から指へ真っすぐ結ぶと足首と手首が形から外れる
        p.hurtLegsFromRoles = false;
        for (const char* side : { "L", "R" })
        {
            const bool left = std::string(side) == "L";
            const auto bone = [side](const char* base) { return std::string(base) + "_" + side; };
            const Combat::HitPart front = left ? Combat::HitPart::FrontLegL : Combat::HitPart::FrontLegR;
            const Combat::HitPart back = left ? Combat::HitPart::BackLegL : Combat::HitPart::BackLegR;
            // 肩(背骨の付け根から前脚の付け根まで)。前脚の芯だけでは、肩の盛り上がりが手前に大きくはみ出す
            p.extraHurtChains.push_back({ { bone("clavicle"), bone("front_UpperLeg") }, 5.0f, front });
            p.extraHurtChains.push_back({ { bone("front_UpperLeg"), bone("front_Shin") }, 3.5f, front });
            p.extraHurtChains.push_back({ { bone("front_Shin"), bone("front_Foot") }, 2.5f, front });
            // 指は地面に伸びているので、指の付け根で止めず爪の先(Middle3)まで結ぶ
            p.extraHurtChains.push_back({ { bone("front_Foot"), bone("front_toe_Middle1"), bone("front_toe_Middle3") }, 3.0f, front });
            p.extraHurtChains.push_back({ { bone("back_UpperLeg"), bone("back_Shin") }, 4.0f, back });
            p.extraHurtChains.push_back({ { bone("back_Shin"), bone("back_Foot") }, 3.0f, back });
            p.extraHurtChains.push_back({ { bone("back_Foot"), bone("back_toe_Middle1"), bone("back_toe_Middle3") }, 3.0f, back });
        }
        // 尾は10本の骨で先が上へ反り、先の棘(stinger)は tail_009 の先にある
        // 役割の3本(002、005、008)を真っすぐ結んで延ばすと反りから外れるので、骨を1本ずつ結ぶ
        p.hurtTailFromRoles = false;
        // 根元側は胴のカプセルが太く覆うので、ここは尾そのものの太さにする。先は棘とトゲのぶんだけ太い
        p.extraHurtChains.push_back({ { "tail_002", "tail_003", "tail_004", "tail_005", "tail_006", "tail_007" }, 3.0f, Combat::HitPart::Tail });
        p.extraHurtChains.push_back({ { "tail_007", "tail_008" }, 3.6f, Combat::HitPart::Tail });
        // 棘の先は tail_009 だけに付いていて、どの姿勢でも tail_009 から見た位置が変わらない(頂点を測った値)
        // tail_008 から tail_009 への向きのまま延ばすと、尾を振っている間は先端から最大で約135cm外れる
        p.tailBones = { "tail_002", "tail_003", "tail_004", "tail_005", "tail_006", "tail_007", "tail_008", "tail_009" };
        p.tailTipLocal = Vector3(0.0f, 1.75f, -0.72f);    // 単位は m(骨の行列に cm へ直す100倍が入っている)
        p.extraHurtChains.push_back({ { "tail_008", "tail_009" }, 4.0f, Combat::HitPart::Tail, p.tailTipLocal });
        p.mouthExtend = 2.6f;
        p.headTrailExtend = 0.1f;
        p.mouthRadius = 4.0f;
        p.tailTipRadius = 3.0f;
        p.bodySpheres = {
            { "Head", 5.0f },
            { "neck2", 5.0f },
            { "neck1", 6.0f },
            { "spine4", 8.0f },
            { "spine2", 8.0f },
            { "spine1", 8.0f },
            { "pelvis", 8.0f },
            { "tail_002", 6.0f },
            { "tail_005", 4.0f },
            { "tail_008", 3.0f },
            { "front_toe_Middle1_L", 3.0f },
            { "front_toe_Middle1_R", 3.0f },
            { "back_toe_Middle1_L", 3.0f },
            { "back_toe_Middle1_R", 3.0f },
        };
        p.idleClip = "assets/model/Wyvern/anim/Anim_Wyvern_Idle.fbx";
        p.walkClip = "assets/model/Wyvern/anim/Anim_Wyvern_Walk.fbx";
        p.runClip = "assets/model/Wyvern/anim/Anim_Wyvern_Run.fbx";
        p.dieClip = "assets/model/Wyvern/anim/Anim_Wyvern_Death.fbx";
        p.flyClip = "assets/model/Wyvern/anim/Anim_Wyvern_Fly.fbx";
        // 待機(3.4秒のループ)は4本の足が地面に着いたまま、首と尾がゆっくり揺れて息をする(Blender で足の高さを確認した値)
        p.loopIdleClip = true;
        // left と right は腰の向きが元へ戻る1.7秒のループで、その場で足を踏み替える(回る量は体の向きで付ける)
        // left は頭が左(モデルの +X)へ先に振れる
        p.turnLeftClip = "assets/model/Wyvern/anim/Anim_Wyvern_left.fbx";
        p.turnRightClip = "assets/model/Wyvern/anim/Anim_Wyvern_right.fbx";
        p.turnClipDegreesPerSecond = 60.0f;
        // 尾回転は購入したクリップに無いため、tools/blender_make_wyvern_tail_spin.py で骨ごとに動きを付けて作ったクリップを使う
        p.tailSpinLeftClip = "assets/model/Wyvern/anim/Anim_Wyvern_TailSpin_L.fbx";
        p.tailSpinRightClip = "assets/model/Wyvern/anim/Anim_Wyvern_TailSpin_R.fbx";
        // Damage(0.53秒): 体が沈み、頭が跳ね上がり、尾が振れる。足は地面に着いたまま
        p.damageClip = "assets/model/Wyvern/anim/Anim_Wyvern_Damage.fbx";
        // Scream2(3.5秒): 前半身を起こして頭を地面へ叩きつけるようにうなり、頭を左右に振って威嚇する
        p.threatClip = "assets/model/Wyvern/anim/Anim_Wyvern_Scream2.fbx";
        // crawl(2.4秒): 腰を約1m落とし、頭を下げて這うように歩く。瀕死で足を引きずる歩きに使う
        // 地面に着いた足が流れる速さは約165cm/秒(歩きの約半分。Blender で測った値)
        p.weakWalkClip = "assets/model/Wyvern/anim/Anim_Wyvern_crawl.fbx";
        p.weakWalkGroundSpeed = 165.0f;
        // 当たる瞬間は骨の動きを測って決めた値(右前脚の爪、頭、尾の先が一番前へ出る時刻、または地面を打つ時刻)
        // 叩き付け: 右前脚を高く振り上げて(0.5秒)、前へ振り下ろす(0.72秒で爪が一番前、下)
        p.slamClip = { "assets/model/Wyvern/anim/Anim_Wyvern_Swipe.fbx", 0.0f, 0.72f, 1.17f, EnemyStrikePart::RightClaw };
        // 噛みつき: 頭を引いて(0.35秒)、前へ突き出す(0.63秒で頭が一番前)
        p.biteClip = { "assets/model/Wyvern/anim/Anim_Wyvern_Bite.fbx", 0.0f, 0.63f, 1.33f, EnemyStrikePart::Head };
        // 薙ぎ払い: 体をひねって尾を右から前へ低く振り抜く(0.58秒で尾の先が正面)
        p.sweepClip = { "assets/model/Wyvern/anim/Anim_Wyvern_Tail_Slam.fbx", 0.0f, 0.58f, 1.50f, EnemyStrikePart::Tail };
        // 部位が当たる距離は、判定の時間の間に正面に立つプレイヤーの体へ部位の形が触れる距離を実機で測った値（表の長さ）
        //   叩き付け (爪): 40〜60。正面から右へ約15度までの細い範囲
        //   薙ぎ払い (尾): 正面で約33〜80、右前で約27〜80
        //   噛みつき (頭): 38〜50 (立ったままの相手に毎回当たった範囲)
        // 敵は距離32以内で攻撃を決め、プレイヤーは体に押されて正面では約21まで寄れる
        // その距離のまま振ると爪も尾も頭の上や体の外を通るため、届く距離の内側の端より少し外まで下がってから振る
        p.slamClip.minStandDistance = 42.0f;
        p.slamClip.standDistance = 47.0f;
        p.sweepClip.minStandDistance = 35.0f;
        p.sweepClip.standDistance = 40.0f;
        // 噛みつきは距離34以内で選ぶが、その距離では突き出した頭がプレイヤーの頭上を越えて後ろへ抜け、一度も当たらなかった
        p.biteClip.minStandDistance = 40.0f;
        p.biteClip.standDistance = 45.0f;
        // 叩き付けの2連の2発目は、右前脚が振り上げの途中まで上がった 0.30 秒から再生する
        // 振り上げきる 0.5 秒より前から再生し、左前脚が上がっていく動きを見せる
        p.slamClip.comboClipStart = 0.30f;
        // 地面に着いた前脚の指が後ろへ流れる速さ(クリップを測った値。歩き 約336cm/秒、走り 約1160cm/秒)
        p.walkGroundSpeed = 336.0f;
        p.runGroundSpeed = 1160.0f;
        p.useAnimationScaleKeys = true;
        return p;
    }();
    return profile;
}

//  使う敵のモデルを選ぶ
//! @param  [in] requestedId 設定で指定されたモデルの id
//! @return "cethiel" なら Cethiel。それ以外は、Wyvern のファイルが置いてあれば Wyvern、無ければ Cethiel
inline const EnemyModelProfile& SelectEnemyModelProfile(const std::string& requestedId)
{
    if (requestedId == "cethiel")
        return GetCethielDragonProfile();
    const EnemyModelProfile& wyvern = GetWyvernProfile();
    std::error_code error;
    if (std::filesystem::exists(wyvern.meshPath, error))
        return wyvern;
    return GetCethielDragonProfile();
}
