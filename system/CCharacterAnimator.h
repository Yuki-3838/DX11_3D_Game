//----------------------------------------------------------------------------
//! @file  CCharacterAnimator.h
//! @brief プレイヤーの骨の姿勢を、キャラクターの状態とクリップから組み立てるアニメーター
//----------------------------------------------------------------------------
#pragma once

#include <array>
#include <string>
#include <deque>
#include <unordered_map>
#include <vector>

#include "CAnimationMesh.h"
#include "DodgeInertia.h"
#include "LocomotionBlendSpace.h"
#include "CombatAttackTable.h"

namespace Combat { struct PlayerComboStep; }    // namespace Combat

//--------------------------------------------------------------
//! アニメーターへ毎フレーム渡すキャラクターの状態
//! @detail 呼び出し側が並び順で初期化しているため、新しい項目は必ず末尾へ足してください。
//--------------------------------------------------------------
struct CharacterAnimationState
{
    bool walking = false;    //!< 移動しているか
    bool running = false;    //!< ダッシュ中か。歩きと走りのクリップの切り替えに使う

    //! ジャンプ中か。ジャンプ中は手続きで組んだ姿勢 (腕を上げるなど) を使う
    bool jumping = false;

    //! 手続きで組んだ歩き・待機の姿勢で、手足の振りの位相に使う経過時間
    float motionTime = 0.0f;

    //! 固定更新の間隔 (秒)。省略した場合は 60Hz の1更新ぶん
    float deltaSeconds = 1.0f / 60.0f;

    //! キャラクターから見た右方向の移動速度 (ゲーム内の単位/秒)。右が正
    //! ロックオン中の横歩き・後ろ歩きの判定に使うため、向きとは別に持つ
    float velocityRight = 0.0f;

    //! キャラクターから見た前方向の移動速度 (ゲーム内の単位/秒)。前が正
    float velocityForward = 0.0f;

    //! moveInputHeld が有効か。false の呼び出し元では、実際の速さから入力の有無を判断する
    bool moveInputKnown = false;

    bool moveInputHeld = false;    //!< 移動の入力を押しているか
};

//--------------------------------------------------------------
//! 手続きのモーション (.motion ファイル) の骨1本ぶんのキー
//--------------------------------------------------------------
struct MotionKeyframe
{
    float time = 0.0f;                    //!< キーの時刻 (秒)
    Vector3 rotation{};                   //!< 各軸の回転 (ラジアン)
    Vector3 position{};                   //!< 平行移動
    Vector3 scale{ 1.0f, 1.0f, 1.0f };    //!< 拡大率
};

//============================================================================
//! プレイヤーの骨の姿勢を、キャラクターの状態とクリップから組み立てるアニメーター
//! @detail 呼び出し側からはキャラクターの状態だけを受け取り、骨の名前と各モーションの合成の詳細はこのクラスの中で扱います。
//!         上半身と脚を別々のレイヤーとして合成し、技の始まりと終わりは直前の姿勢から補間してつなぎます。
//============================================================================
class CCharacterAnimator
{
public:
    //--------------------------------------------------------------
    //! @name 初期化
    //--------------------------------------------------------------
    //!@{

    //  モデルの骨の名前から手足と体幹の骨を見つけ、攻撃モーションと待機姿勢のファイルを読み込む
    void Initialize(const CAnimationMesh& mesh);

    //  名前からの推測で骨を見つけた後、モデルの骨の対応表で手足と体幹の骨を決め直す
    //! @param [in] mesh    骨の一覧と親子関係を読み出すモデル
    //! @param [in] profile 骨の別名の対応表と、クリップを適用する範囲の設定
    void Initialize(const CAnimationMesh& mesh, const CharacterModelProfile& profile);

    //!@}
    //--------------------------------------------------------------
    //! @name 移動と待機のクリップの設定
    //--------------------------------------------------------------
    //!@{

    //  歩きのクリップを設定し、再生位置を先頭へ戻す
    void SetWalkAnimation(aiAnimation* animation);

    //  歩きと走りのクリップを設定し、再生位置を先頭へ戻す
    void SetLocomotionAnimations(aiAnimation* walkAnimation, aiAnimation* runAnimation);

    //  待機のクリップを設定し、再生位置を先頭へ戻す
    //! @param [in] animation 待機のクリップ。設定しない場合は、静止姿勢に背骨のわずかな呼吸だけを手続きで加えた姿勢になる
    void SetIdleAnimation(aiAnimation* animation);

    //  移動のブレンドツリーに使う8本のクリップを設定し、1周期で進む距離と足運びの位相を測る
    //! @param  [in] mesh       クリップの姿勢を取り出すモデル。クリップごとの足運びの位相のずれを測るため、非 const で受け取る
    //! @param  [in] modelScale モデルの表示倍率。クリップの単位をゲーム内の単位へ換算するために使う
    //! @param  [in] clips      前後左右 × 歩き・走りの8本のクリップ。nullptr のクリップは同じ歩調の前向きのクリップで代用する
    //! @param  [in] walkSpeed  ゲーム側の歩きの速さ。0 以下の場合は歩きのクリップ本来の速さで代用する
    //! @param  [in] runSpeed   ゲーム側のダッシュの速さ。歩き・走りのクリップを切り替える境目になる
    //! @detail 足が地面を滑らないよう、クリップを1倍速で再生したときの移動速度を求め、ゲーム内の実際の速さに合わせて再生速度を決めます。
    void SetLocomotionBlendSpace(
        CAnimationMesh& mesh,
        float modelScale,
        const std::array<aiAnimation*, 8>& clips,
        float walkSpeed,
        float runSpeed);

    //  弱攻撃と強攻撃の各段のクリップを設定する
    void SetAttackAnimations(
        const std::array<aiAnimation*, 3>& weakAnimations,
        const std::array<aiAnimation*, 3>& heavyAnimations);

    //!@}
    //--------------------------------------------------------------
    //! @name 攻撃・回避・被弾・力尽きるモーションの再生
    //--------------------------------------------------------------
    //!@{

    //  .motion ファイルの攻撃モーションを読み込む。読み込めない場合は手続きで組んだ攻撃モーションにする
    //! @retval true  読み込めた
    //! @retval false 読み込めず、手続きで組んだ攻撃モーションにした
    bool LoadMotionFile(const std::string& filename);

    //  再生中の技が、地面を離れる技かを返す
    //! @detail 接地の計算で使います。地面を離れる技の間だけ、足を地面の高さへ合わせません。
    //!         膝を伸ばしただけでも腰は上がるため、腰の高さからは判断できません (弱攻撃の2段目と3段目で0.8〜0.9単位上がる)。そのため技ごとに決めます。
    //!         着地する時刻 (技の表の landSeconds) を過ぎたら false を返します。
    bool AttackLeavesGround() const
    {
        if (!m_attackLeavesGround)
            return false;
        if (m_attackLandSeconds < 0.0f)
            return true;
        const float clipSeconds = GetPlayingAttackClipSeconds();
        return clipSeconds < 0.0f || clipSeconds < m_attackLandSeconds;
    }

    //  再生中の技が、地面に着いた足を基準に体を動かす技かを返す
    //! @detail 技の表の anchorPlantedFoot です。
    bool AttackAnchorsPlantedFoot() const { return m_attackAnchorsPlantedFoot && m_motionPlaying; }

    //  弱攻撃の1段目を再生する
    void PlayAttackMotion();

    //  弱攻撃の指定した段を再生する
    //! @param [in] comboStep コンボの段 (1〜3)。範囲外の値は範囲内に制限される
    void PlayAttackMotion(int comboStep);

    //  強攻撃の1段目を再生する
    void PlayHeavyAttackMotion();

    //  強攻撃の指定した段を再生する
    //! @param [in] comboStep コンボの段 (1〜3)。範囲外の値は範囲内に制限される
    void PlayHeavyAttackMotion(int comboStep);

    //  攻撃が当たったときにモーションを止める時間を設定する
    //! @param [in] seconds 止める秒数。0.20秒を上限とし、すでに止めている時間より短い場合は変えない
    void TriggerHitStop(float seconds = 0.05f);

    //  回避の前転を再生する
    void PlayDodgeMotion();

    //  回避の前転を再生中かを返す
    bool IsDodgeMotionPlaying() const
    {
        return m_motionPlaying && (m_dodgeMotion ||
            (m_importedAttackAnimation != nullptr && m_importedAttackAnimation == m_dodgeAnimation));
    }

    //  回避の前転の残り (移動しない起き上がり) を切り上げ、次の Update で待機・移動の姿勢へ補間して戻す
    //! @detail 前転を再生していないときは何もしません。
    void EndDodgeMotionEarly()
    {
        if (IsDodgeMotionPlaying())
            m_motionDuration = std::min(m_motionDuration, m_motionTime);
    }

    //  攻撃・前転の姿勢から、移動・待機の姿勢へ補間して戻している最中かを返す
    //! @detail この間は脚と腰が前の姿勢から動いている途中で、一番低い足の高さが歩きや走りの足運びとは関係なく変わります。
    bool IsReturningToLocomotion() const { return m_locomotionBlendActive; }

    //  回避の前転のクリップ (その場で回るもの) を設定する。nullptr の場合は手続きで組んだ前転を使う
    void SetDodgeAnimation(aiAnimation* animation) { m_dodgeAnimation = animation; }

    //  攻撃を前転で切り上げたときに、胴体の回転の勢いを残す慣性化ブレンドの調整値を返す
    //! @detail 書き換えた値は、次に前転を始めたときだけでなく、再生中のつなぎにもすぐ反映されます。
    DodgeInertia::Settings& GetDodgeInertiaSettings() { return m_dodgeInertiaSettings; }

    //  被弾したときの上体ののけぞりのクリップを設定する
    //! @detail 攻撃と同じ上半身のレイヤーで再生し、脚は移動・待機の姿勢のまま残します。腰や脚まで取り込むと接地が崩れるためです。
    void SetImpactAnimation(aiAnimation* animation);

    //  被弾したときの上体ののけぞりを再生する
    void PlayImpactMotion();

    //  力尽きるモーションのクリップを設定する。全身をクリップで動かし、最後の姿勢のまま止まる (立ち上がらない)
    void SetDeathAnimation(aiAnimation* animation) { m_deathAnimation = animation; }

    //  力尽きるモーションの腰の水平移動を、位置の移動にする倍率を設定する
    //! @param [in] scale 倍率。0 の場合はその場で倒れる
    void SetDeathRootMotionScale(float scale) { m_deathRootMotionScale = scale; }

    //  力尽きるモーションを再生し、最後の姿勢のまま止める
    void PlayDeathMotion();

    //  力尽きるモーションを再生中か (最後の姿勢で止まっている間も含む) を返す
    bool IsDeathMotionPlaying() const { return m_holdImportedLastPose; }

    //  仕切り直しで起き上がらせる。次の更新で移動・待機の姿勢へ補間して戻る
    void StopDeathMotion() { m_holdImportedLastPose = false; }

    //  ヒットストップを打ち切る。決着の瞬間はヒットストップではなくスローモーションで見せるため
    void ClearHitStop() { m_hitStopSeconds = 0.0f; }

    //  ダッシュ攻撃 (走りながらの弱攻撃) のクリップを設定する。再生の時間は Combat::PlayerDashAttackStep() の値を使う
    void SetDashAttackAnimation(aiAnimation* animation) { m_dashAttackAnimation = animation; }

    //  ダッシュ攻撃 (走りながらの弱攻撃) を再生する
    void PlayDashAttackMotion();

    //  前回取り出してから今までの踏み込み (ルートモーション) の移動量を返し、内部の値を0へ戻す
    //! @param  [out] right   キャラクターから見た右方向の移動量 (ゲーム内の単位)
    //! @param  [out] forward キャラクターから見た前方向の移動量 (ゲーム内の単位)
    //! @retval true  移動量がある。呼び出し側でキャラクターの位置へ足す
    //! @retval false 移動量が無い
    bool ConsumeRootMotion(float& right, float& forward);

    //  攻撃中の腰の回転の取り込み方を設定する (調整用)
    //! @param [in] mode 0 は取り込まない、1 はバインド姿勢からの変化を取り込む、2 はクリップの回転をそのまま使う
    void SetAttackHipsRotationMode(int mode) { m_attackHipsRotationMode = mode; }

    //!@}
    //--------------------------------------------------------------
    //! @name 状態の取得
    //--------------------------------------------------------------
    //!@{

    //  手続きのモーションまたは読み込んだクリップを再生中かを返す
    bool IsMotionPlaying() const { return m_motionPlaying; }

    //  モデルの骨の名前の一覧を返す
    const std::vector<std::string>& GetBoneNames() const { return m_boneNames; }

    //!@}
    //--------------------------------------------------------------
    //! @name 姿勢の更新
    //--------------------------------------------------------------
    //!@{

    //  状態に合わせてモーションを進め、骨の行列を更新する
    void Update(
        CAnimationMesh& mesh,
        BoneCombMatrix& boneComb,
        const CharacterAnimationState& state);

    //  座った姿勢を、割合に合わせて適用する
    //! @param [in] amount 座った姿勢の割合。0 で立ち姿、1 で座りきった姿勢
    void UpdateSeatedPose(
        CAnimationMesh& mesh,
        BoneCombMatrix& boneComb,
        float amount);

    //  タイトル画面で契約書を受け取り、抜刀して歩き出す姿勢を適用する
    //! @param  [in] reachAmount   左手を契約書へ伸ばす割合 (0〜1)
    //! @param  [in] sheatheAmount 剣を持つ右手を腰の鞘まで下げる割合 (0〜1)
    //! @param  [in] drawAmount    抜刀して構え、歩き出す割合 (0〜1)
    //! @param  [in] walkTime      歩きのクリップが無い場合に、手続きの脚の振りに使う経過時間
    //! @param  [in] walkAnimation 下半身に使う歩きのクリップ。nullptr の場合は手続きの脚の振りで代用する
    //! @param  [in] walkFrame     歩きのクリップのキーの番号
    //! @detail 剣を持つ腕と自由な手を別々に動かし、契約書の受け渡しが意図した動きに見えるようにします。
    void UpdateTitleContractPose(
        CAnimationMesh& mesh,
        BoneCombMatrix& boneComb,
        float reachAmount,
        float sheatheAmount,
        float drawAmount,
        float walkTime = 0.0f,
        aiAnimation* walkAnimation = nullptr,
        int walkFrame = 0);

    //!@}
    //--------------------------------------------------------------
    //! @name 再生中の攻撃の時間
    //--------------------------------------------------------------
    //!@{

    //  再生中のモーションの経過秒数を返す
    float GetMotionTime() const { return m_motionTime; }

    //  再生中のモーションの長さ (秒) を返す
    float GetMotionDuration() const { return m_motionDuration; }

    //  再生中の攻撃モーションの名前を返す
    const char* GetAttackMotionName() const { return m_attackMotionName.c_str(); }

    //  再生中の攻撃モーションの経過時間を、60Hz の更新の回数で返す
    int GetAttackMotionFrame() const
    {
        return static_cast<int>(m_motionTime * 60.0f);
    }

    //  攻撃の予兆の区間の終わりを、60Hz の更新の回数で返す
    int GetAttackWindupEndFrame() const
    {
        return static_cast<int>(m_attackWindupEnd * 60.0f);
    }

    //  攻撃の判定の区間の終わりを、60Hz の更新の回数で返す
    int GetAttackActiveEndFrame() const
    {
        return static_cast<int>(m_attackActiveEnd * 60.0f);
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 攻撃のタイムラインのエディターとイベント
    //--------------------------------------------------------------
    //!@{

    //  技の枠に対応する攻撃クリップを返す。エディターでクリップを差し替えるときに使う
    aiAnimation* GetAttackAnimation(Combat::PlayerAttackSlot slot) const;

    //  技の枠に対応する攻撃クリップを差し替える
    void SetAttackAnimation(Combat::PlayerAttackSlot slot, aiAnimation* animation);

    //  再生中の技が、クリップのどこ (秒) まで進んだかを返す
    //! @return クリップの先頭からの秒数。技を再生していない場合は負の値
    //! @detail タイムラインのイベント (効果音など) と剣の軌跡を、クリップの時刻で出すために使います。
    float GetPlayingAttackClipSeconds() const;

    //  クリップの長さ (秒) を返す。clip が nullptr の場合は 0
    static float ClipSeconds(const aiAnimation* clip);

    //  攻撃クリップを、指定した時刻 (クリップの秒) の姿勢にする (エディターのプレビュー)
    //! @param  [in] clipSeconds          姿勢にする時刻 (クリップの秒)
    //! @param  [in] referenceClipSeconds 技の始まりの時刻 (クリップの秒)。この時刻の腰の高さを立ち姿へそろえる
    //! @retval true  姿勢を適用した
    //! @retval false クリップか腰の骨が無く、姿勢を適用しなかった
    //! @detail 再生中の技の状態は変えません。腰の高さの扱いは、ゲームで技を始めた瞬間と同じです。
    bool PoseAttackClip(
        CAnimationMesh& mesh,
        BoneCombMatrix& boneComb,
        aiAnimation* clip,
        float clipSeconds,
        float referenceClipSeconds);

    //  クリップの腰の水平移動 (踏み込み) を、fromSeconds から toSeconds の間について、キャラクターから見た右・前の移動量で返す
    //! @param  [in]  scale   移動量に掛ける倍率
    //! @param  [out] right   右方向の移動量 (ゲーム内の単位)
    //! @param  [out] forward 前方向の移動量 (ゲーム内の単位)
    //! @retval true  移動量を求めた
    //! @retval false クリップか腰の骨が無く、移動量は0
    //! @detail ゲームの踏み込みと同じ計算です。
    bool SampleRootMotion(
        const CAnimationMesh& mesh,
        aiAnimation* clip,
        float fromSeconds,
        float toSeconds,
        float scale,
        float& right,
        float& forward) const;

    //!@}
    //--------------------------------------------------------------
    //! @name 手続きのモーションの読み込みと作成
    //--------------------------------------------------------------
    //!@{

private:
    //! 骨1本ぶんのキーの列。時刻の昇順
    using BoneKeys = std::vector<MotionKeyframe>;

    //  手続きのモーションの、指定した時刻の各骨のローカル行列を求める
    //! @param [in]  time      モーションの先頭からの秒数
    //! @param [out] rotations 骨の名前からローカル行列への対応
    void EvaluateCustomMotion(
        float time,
        std::unordered_map<std::string, Matrix4x4>& rotations) const;

    //  手続きのモーションを .motion ファイルへ保存する
    bool SaveMotion(const std::string& filename) const;

    //  .motion ファイルを手続きのモーションとして読み込む
    bool LoadMotion(const std::string& filename);

    //  .motion ファイルから各骨の最初のキーの回転を待機の姿勢として読み込み、右手の指に剣の握りを加える
    bool LoadIdlePose(const std::string& filename);

    //  .motion ファイルから、各骨の最初のキーの回転を座った姿勢として読み込む
    bool LoadSeatedPoseFile(const std::string& filename);

    //  キーを時刻の昇順に並べる
    void SortKeys(BoneKeys& keys);

    //  キーの時刻を伸縮して、モーション全体の長さを targetDuration 秒にする
    void NormalizeMotionTiming(float targetDuration);

    //  .motion ファイルが無い場合に使う、手続きで組んだ攻撃モーションを作る
    void BuildFallbackAttackMotion();

    //  .motion ファイルが無い場合に使う、弱攻撃の指定した段の手続きのモーションを作る
    void BuildFallbackAttackComboMotion(int comboStep);

    //  .motion ファイルが無い場合に使う、手続きで組んだ強攻撃のモーションを作る
    void BuildFallbackHeavyAttackMotion();

    //  .motion ファイルが無い場合に使う、強攻撃の指定した段の手続きのモーションを作る
    void BuildFallbackHeavyComboMotion(int comboStep);

    //  前転のクリップが無い場合に使う、手続きで組んだ前転のモーションを作る
    void BuildFallbackDodgeMotion();

    //!@}
    //--------------------------------------------------------------
    //! @name 攻撃の再生の開始
    //--------------------------------------------------------------
    //!@{

    //  読み込んだクリップを攻撃の経路で再生する
    //! @param [in] name      ログとエディターに表示するモーションの名前
    //! @param [in] duration  再生の長さ (秒)。クリップ全体をこの長さで再生する
    //! @param [in] windupEnd 予兆の区間の終わり (秒)
    //! @param [in] activeEnd 判定の区間の終わり (秒)
    void PlayImportedAttackAnimation(
        aiAnimation* animation,
        const char* name,
        float duration,
        float windupEnd,
        float activeEnd);

    //  コンボの段の設定 (再生を始める位置・再生速度・終わり) どおりにクリップを再生する
    void PlayImportedComboStep(
        aiAnimation* animation,
        const char* name,
        const Combat::PlayerComboStep& step);

    //  .motion の攻撃モーションへ、振りかぶり・接触・振り切り・戻りの時間設計を加える
    //! @param [in] windupEnd  予兆の区間の終わり (秒)
    //! @param [in] activeEnd  判定の区間の終わり (秒)
    //! @param [in] torsoYaw   体幹のひねりの大きさ (ラジアン)
    //! @param [in] torsoPitch 体幹の前後の傾きの大きさ (ラジアン)
    //! @param [in] overhead  頭上から振り下ろす技か。振りかぶりで腕を大きく引く
    void ApplyAttackMotionDesign(
        const char* name,
        float windupEnd,
        float activeEnd,
        float torsoYaw,
        float torsoPitch,
        bool overhead);

    //  .motion の攻撃モーションから、背骨と腕以外の骨のキーを取り除く
    void StripAttackLowerBody();

    //  直前の姿勢から攻撃の姿勢へつなぐ準備をする
    void BeginAttackBlend();

    //!@}
    //--------------------------------------------------------------
    //! @name レイヤー合成の骨の範囲
    //--------------------------------------------------------------
    //!@{

    //  レイヤー合成で下半身側として扱う骨の一覧を返す
    //! @detail 移動・待機のクリップと、攻撃中の下半身で同じ範囲を使うため、1か所で作ります。
    //!         Hips はゲーム側で向きを管理するため含めません。
    const std::vector<std::string>& LowerBodyBones() const;

    //  待機・移動のクリップを上半身側へ適用する骨の一覧を返す
    //! @detail CharacterModelProfile::clipsDriveWholeBody の値で範囲が変わります。
    const std::vector<std::string>& UpperBodyBones() const;

    //! UpperBodyBones の結果。初回に作る
    mutable std::vector<std::string> m_upperBodyBonesCache;

    //! 全身をクリップで動かすモデルか (CharacterModelProfile::clipsDriveWholeBody の値)
    bool m_clipsDriveWholeBody = false;

    //! 対応表で追加された、下半身側として扱う骨の名前
    std::vector<std::string> m_extraLowerBodyBones;

    //! 腰 (pelvis) の子孫の骨 (腰は含まない)。m_clipsDriveWholeBody が true のときにクリップを適用する範囲の元
    std::vector<std::string> m_skeletonBones;

    //!@}
    //--------------------------------------------------------------
    //! @name 役割ごとの骨の名前
    //--------------------------------------------------------------
    //!@{

    std::string m_leftArm;
    std::string m_rightArm;
    std::string m_leftElbow;
    std::string m_rightElbow;
    std::string m_leftHand;
    std::string m_rightHand;
    std::string m_pelvis;
    std::string m_spine;
    std::string m_spine01;
    std::string m_spine02;
    std::string m_leftLeg;
    std::string m_rightLeg;
    std::string m_leftKnee;
    std::string m_rightKnee;
    std::string m_leftFoot;
    std::string m_rightFoot;

    //! つま先。足首までをつないでも、つま先の骨が残るとつま先だけが1フレーム跳ぶ
    //! 攻撃クリップではつま先が動くため、移動・待機側で扱わないと休止姿勢へ戻る
    std::string m_leftToe;
    std::string m_rightToe;

    //!@}
    //--------------------------------------------------------------
    //! @name 骨の一覧と読み込んだ姿勢
    //--------------------------------------------------------------
    //!@{

    std::vector<std::string> m_boneNames;    //!< モデルの骨の名前の一覧

    //! 読み込んだ攻撃クリップを適用する骨。見せたい上半身のチェーンだけ
    //! ルート・腰・脚・指は、元のアセットの軸の変更や不安定なキーを取り込まず、ゲーム側の安定した姿勢を保つ
    std::vector<std::string> m_importedAttackBones;

    //! 手続きのモーションの、骨の名前からキーの列への対応
    std::unordered_map<std::string, BoneKeys> m_motionKeys;

    //! 待機の立ち姿勢。ダウンロードしたパックは T ポーズを基準に作られているため、先にこの姿勢を適用し、攻撃のファイルはそこからの差として重ねる
    std::unordered_map<std::string, Matrix4x4> m_idlePose;

    //! 座りきった姿勢
    std::unordered_map<std::string, Matrix4x4> m_seatedPose;

    //!@}
    //--------------------------------------------------------------
    //! @name 攻撃モーションのファイルの選択
    //--------------------------------------------------------------
    //!@{

    //! 読み込む .motion ファイル。既定は Sword and Shield Pack の sword and shield slash (4).fbx を基準に書き出し、Fallen Paladin へリターゲットした攻撃モーション
    std::string m_motionFilename = "assets/motion/sword_shield_attack_safe.motion";

    //! 再生中の攻撃モーションのファイル名。読み込んだクリップの場合はモーションの名前
    std::string m_attackMotionFilename = "assets/motion/sword_shield_attack_safe.motion";

    //! 再生中の攻撃モーションの名前
    std::string m_attackMotionName = "Ready";

    //! 攻撃モーションの候補のファイル
    std::vector<std::string> m_motionChoices;

    //! m_motionChoices の選択位置
    int m_selectedMotionIndex = 0;

    //!@}
    //--------------------------------------------------------------
    //! @name 攻撃の再生とつなぎ
    //--------------------------------------------------------------
    //!@{

    float m_motionDuration = 1.0f;          //!< モーションの長さ (秒)
    float m_motionTime = 0.0f;              //!< モーションの経過時間 (秒)
    float m_attackWindupEnd = 0.18f;        //!< 予兆の区間の終わり (秒)
    float m_attackActiveEnd = 0.62f;        //!< 判定の区間の終わり (秒)
    float m_hitStopSeconds = 0.0f;          //!< ヒットストップの残り秒数
    float m_attackBlendTime = 1.0f;         //!< 攻撃へのつなぎの経過秒数
    float m_attackBlendDuration = 0.08f;    //!< 上半身のつなぎの秒数

    //! 脚のつなぎの秒数。脚だけは上半身より長くつなぐ
    //! 攻撃の出だしが鈍ると操作が重く感じるため腕は速くつなぐが、脚を同じ速さでつなぐと、クリップごとに違う足の位置へ一瞬で移り、人の歩き方にならない。足を踏みかえるには人でも0.2秒ほどかかる
    //! 長さは固定ではなく、攻撃に入る最初のフレームで足が実際にどれだけ動くかを測って決める。近いのに長くつなぐと足が止まって見え、遠いのに短いと足が跳んで見える
    float m_attackLegBlendDuration = 0.24f;

    //! 脚のつなぎの長さを次の更新で決めるか
    bool m_attackLegBlendPending = false;

    //! 地面を離れる技か (ダッシュ攻撃・前転・強3。技の表の leavesGround)
    bool m_attackLeavesGround = false;

    //! 跳ぶ技が着地する時刻 (クリップの秒。技の表の landSeconds)。負なら技の終わりまで跳ぶ技として扱う
    float m_attackLandSeconds = -1.0f;

    //! 地面に着いた足を基準に体を動かす技か (技の表の anchorPlantedFoot)
    bool m_attackAnchorsPlantedFoot = false;

    //! 技の間、脚を移動クリップから取るか。技の初めに決めて、終わるまで変えない
    //! 毎フレーム判断し直すと、踏み込みで体が動いた拍子に脚の取り方が入れ替わり、その1フレームだけ足が別の場所へ跳ぶ
    bool m_attackLowerBodyFromLocomotion = false;

    //! m_attackLowerBodyFromLocomotion を次の更新で決めるか
    bool m_attackLowerBodyPending = false;

    //! 動いていても脚をクリップから取るか (回避の前転)。歩きの脚を重ねると、転がりながら歩いてしまう
    bool m_importedForceFullBody = false;

    //! 攻撃へつなぐときの脚のずらし (モーションワープ)。骨ごとに、その骨のローカル空間で足す回転
    //! 2つの姿勢を混ぜると、混ぜる相手が止まっているため、つないでいる間はクリップの動きそのものが鈍り、踏み込みの勢いが出ない
    //! そのためクリップは最初から全部の動きで再生し、始めた瞬間の足の位置のずれだけを足して、時間をかけて0へ戻す。足はクリップの勢いのまま動き、前の姿勢からも連続する
    //! 直前の姿勢を F、クリップの最初の姿勢を L0 とすると、ずらしは C = F * L0⁻¹ である
    //! 行ベクトル規約なので「C × クリップのローカル行列」の順に掛けると、骨の根元を中心に回る。休止姿勢の平行移動は両方に共通なため、C は回転だけになり、骨が外れることはない
    std::unordered_map<std::string, Matrix4x4> m_attackLegWarp;

    //! 攻撃・前転から移動へ戻るときの脚のずらし。作り方は m_attackLegWarp と同じ
    std::unordered_map<std::string, Matrix4x4> m_locomotionLegWarp;

    //! m_locomotionLegWarp を次の更新で作るか
    bool m_locomotionLegWarpPending = false;

    //! 攻撃クリップの腰の高さを、技を始めた瞬間の高さへそろえるためのずらし量
    //! クリップの中での腰の上下動 (踏み切り・沈み込み) はそのまま残す
    float m_attackHipsHeightOffset = 0.0f;

    //! 腰の高さの基準にするクリップの時刻 (PlayerComboStep::hipsReferenceSeconds。前転は 0)。負なら技を始めた瞬間の高さへそろえる
    float m_attackHipsReferenceSeconds = -1.0f;

    //! 基準の時刻で合わせるときの、直前の姿勢とのつなぎ目の差。技を始めてから短い時間で 0 へ戻す
    float m_attackHipsTransitionOffset = 0.0f;

    //! つなぎ目の差を戻し始めてからの経過時間 (秒)
    float m_attackHipsTransitionElapsed = 0.0f;

    //! 腰の高さのずらし量を次の更新で決めるか
    bool m_attackHipsOffsetPending = false;

    float m_lastAttackTorsoYaw = 0.0f;      //!< 前の技の体幹のひねり
    float m_lastAttackTorsoPitch = 0.0f;    //!< 前の技の体幹の傾き

    //! 手続きのモーションで最後に適用した姿勢
    std::unordered_map<std::string, Matrix4x4> m_lastRenderedPose;

    //! 攻撃へのつなぎの開始側の姿勢
    std::unordered_map<std::string, Matrix4x4> m_attackBlendFromPose;

    //! PlayAttackMotion の時点では mesh が無いため、直前の姿勢を次の Update で取得するか
    bool m_attackBlendPending = false;

    //!@}

    //--------------------------------------------------------------
    //! 胴体の骨1本ぶんの、直前の2フレームの姿勢
    //--------------------------------------------------------------
    struct TrunkBoneHistory
    {
        std::string bone;      //!< 骨の名前
        Matrix4x4 older{};     //!< 2つ前に表示したローカル行列
        Matrix4x4 latest{};    //!< 最後に表示したローカル行列
    };

    //--------------------------------------------------------------
    //! @name 攻撃から前転へのつなぎの慣性化
    //--------------------------------------------------------------
    //!@{

    //! 勢いを残すかの切り替えと、減衰の時間、角度の上限
    DodgeInertia::Settings m_dodgeInertiaSettings{};

    //! 背骨の骨の姿勢の履歴。腰は脚と一緒にずらし (m_attackLegWarp) でつなぎ、腕と剣は胴体に付いて動くため、どちらも入れない
    std::vector<TrunkBoneHistory> m_trunkHistory;

    //! 履歴に入っている姿勢の数 (0〜2)。2 になるまで角速度を求められない
    int m_trunkHistoryCount = 0;

    //! 履歴の2つの姿勢の間の時間 (秒)
    float m_trunkIntervalSeconds = 0.0f;

    //! 最後の更新の間隔 (秒)。次の更新で、履歴の2つの姿勢の間の時間になる
    float m_trunkLastStepSeconds = 0.0f;

    //! 角速度を次の Update で求めるか。PlayDodgeMotion の時点では mesh が無いため
    bool m_dodgeInertiaPending = false;

    //! 前転へ引き継ぐ骨ごとの角速度。攻撃を切り上げた前転のつなぎの間だけ値が入る
    std::unordered_map<std::string, Vector3> m_dodgeInertiaVelocities;

    //  最後に表示した胴体の姿勢を履歴へ加える。骨の行列を書き換える前に呼ぶ
    void RecordTrunkPose(const CAnimationMesh& mesh, float deltaSeconds);

    //!@}
    //--------------------------------------------------------------
    //! @name 攻撃・前転から移動と待機への戻り
    //--------------------------------------------------------------
    //!@{

    //! 戻りの開始側の姿勢。攻撃の終わった後も、最後の攻撃の姿勢から待機・移動の姿勢へ段差なく戻すため
    std::unordered_map<std::string, Matrix4x4> m_locomotionBlendFromPose;

    float m_locomotionBlendTime = 1.0f;    //!< 戻りの経過秒数

    //! 上半身の戻りの秒数
    //! 脚は上半身より大きく動くため、脚には m_locomotionLegBlendDuration を使う。短すぎると足が一瞬で入れ替わる
    float m_locomotionBlendDuration = 0.18f;

    float m_locomotionLegBlendDuration = 0.30f;    //!< 脚の戻りの秒数
    bool m_locomotionBlendActive = false;          //!< 戻りの補間中か

    //!@}
    //--------------------------------------------------------------
    //! @name 手続きのモーションの再生状態
    //--------------------------------------------------------------
    //!@{

    bool m_useCustomMotion = false;    //!< 手続きのモーションを使うか
    bool m_motionPlaying = false;      //!< モーションを再生中か

    //! 再生中の手続きのモーションが前転か。前転の間は、腕を回避を始めた瞬間の姿勢 (剣と盾の構え) のまま保つ
    //! 前転のキーは休止姿勢 (T ポーズ) からの差で作られていて、腕にそのまま使うと両腕を横へ広げて転がるため
    bool m_dodgeMotion = false;

    //! 回避を始めた瞬間の姿勢を次の Update で保存するか
    bool m_dodgeBasePosePending = false;

    //! 回避を始めた瞬間の姿勢 (休止姿勢からの差)
    std::unordered_map<std::string, Matrix4x4> m_dodgeBasePose;

    bool m_motionLoop = true;           //!< モーションを繰り返すか
    bool m_motionFileLoaded = false;    //!< .motion を読み込めたか

    //! 読み込んだ Sword and Shield のクリップの姿勢か
    //! このクリップは完全なローカル姿勢を含むため、絶対のキーの上へ手作業の待機の腕の姿勢を重ねない
    bool m_importedAttackPose = false;

    //! キーを持つ骨のうち、モデルに見つかった骨の数
    int m_motionMappedBoneCount = 0;

    //!@}
    //--------------------------------------------------------------
    //! @name クリップと再生位置
    //--------------------------------------------------------------
    //!@{

    aiAnimation* m_walkAnimation = nullptr;    //!< 歩きのクリップ
    aiAnimation* m_runAnimation = nullptr;     //!< 走りのクリップ
    aiAnimation* m_idleAnimation = nullptr;    //!< 待機のクリップ

    //! LowerBodyBones の結果。初回に作る
    mutable std::vector<std::string> m_lowerBodyBonesCache;

    //! 待機のクリップのキーの番号
    int m_idleFrame = 0;

    //! 待機のクリップの再生位置 (キー単位の小数)
    float m_idleFrameAccumulator = 0.0f;

    //! 待機のクリップを 60Hz の1更新あたりに進めるキーの数
    //! 元のクリップは30fps前後のため、0.5キーずつ進めて元の速さを保つ
    float m_idlePlaybackRate = 0.5f;

    //! 弱攻撃の1〜3段目のクリップ
    std::array<aiAnimation*, 3> m_weakAttackAnimations{};

    //! 強攻撃の1〜3段目のクリップ
    std::array<aiAnimation*, 3> m_heavyAttackAnimations{};

    aiAnimation* m_impactAnimation = nullptr;    //!< のけぞり
    aiAnimation* m_deathAnimation = nullptr;     //!< 力尽きる
    aiAnimation* m_dodgeAnimation = nullptr;     //!< 回避の前転

    //! 力尽きるモーションの腰の水平移動を、位置の移動にする倍率
    float m_deathRootMotionScale = 1.0f;

    //! クリップを最後まで再生した後、最後の姿勢のまま止めておくか (力尽きるモーション)
    bool m_holdImportedLastPose = false;

    //! ダッシュ攻撃のクリップ
    aiAnimation* m_dashAttackAnimation = nullptr;

    //! 再生中の読み込んだクリップ。再生していない場合は nullptr
    aiAnimation* m_importedAttackAnimation = nullptr;

    //! 読み込んだクリップのキーの番号
    int m_importedAnimationFrame = 0;

    //! 読み込んだクリップの再生位置 (キー単位の小数)
    float m_importedAnimationFrameAccumulator = 0.0f;

    //! 読み込んだクリップを 60Hz の1更新あたりに進めるキーの数
    float m_importedAnimationFrameRate = 0.5f;

    //! 再生中の技のクリップの、1秒あたりのキーの数。キーの位置をクリップの秒へ換算するために使う
    float m_importedClipKeysPerSecond = 0.0f;

    //! 歩き・走りのクリップのキーの番号
    int m_walkFrame = 0;

    //! 歩き・走りのクリップの再生位置 (キー単位の小数)
    float m_walkFrameAccumulator = 0.0f;

    //! 歩きのクリップを 60Hz の1更新あたりに進めるキーの数
    //! FBX は30fps で、クリップはキーの番号で進めるため、この値で元のデータの速さを保つ
    float m_walkPlaybackRate = 0.33f;

    //! 走りのクリップを 60Hz の1更新あたりに進めるキーの数
    float m_runPlaybackRate = 0.50f;

    //!@}

    //--------------------------------------------------------------
    //! 移動のブレンドツリーの1本のクリップと、測った値
    //--------------------------------------------------------------
    struct BlendSpaceClip
    {
        //! クリップ。無い場合は nullptr
        aiAnimation* animation = nullptr;

        //! 1周期で腰が進む距離 (ゲーム内の単位)。再生速度を移動速度へ合わせるために使う
        float cycleDistance = 0.0f;

        float cycleSeconds = 1.0f;    //!< 1周期の長さ (秒)

        //! 前向きの歩きを基準にした足運びの位相のずれ (0〜1)
        //! クリップはそれぞれ違うタイミングで足を上げるため、同じ正規化時間で混ぜると、片方は左足を上げ、もう片方は左足を着いている姿勢が混ざって足が入れ替わる
        //! 読み込み時に測り、姿勢を取り出す位相をクリップごとにずらす
        float phaseOffset = 0.0f;
    };

    //--------------------------------------------------------------
    //! @name 移動のブレンドツリー
    //--------------------------------------------------------------
    //!@{

    //! 移動のクリップ。添字は 方向 (前=0, 右=1, 後=2, 左=3) × 2 + 歩調 (歩き=0, 走り=1)
    std::array<BlendSpaceClip, 8> m_blendSpaceClips{};

    bool m_blendSpaceReady = false;    //!< ブレンドツリーを使えるか

    //! 歩きの速さ (ゲーム内の単位/秒)
    float m_blendSpaceWalkSpeed = 70.0f;

    //! 走りの速さ (ゲーム内の単位/秒)
    float m_blendSpaceRunSpeed = 115.0f;

    //! 全移動クリップで共有する正規化時間 (0〜1)。共有するため、混ぜても左右の足が揃う
    float m_blendSpacePhase = 0.0f;

    //! クリップの単位からゲーム内の単位への換算の倍率。移動の足合わせと攻撃の踏み込みの両方で使う
    float m_clipToWorld = 0.0f;

    //!@}
    //--------------------------------------------------------------
    //! @name 技の間の腕の扱い
    //--------------------------------------------------------------
    //!@{

    //! 再生中の技で、左腕にクリップの動きをどれだけ使うか (0〜1、Combat::PlayerComboStep::offHandClipAmount)
    float m_attackOffHandClipAmount = 1.0f;

    //! 再生中の技で、右腕の付け根 (肩・上腕) にクリップの動きをどれだけ使うか (0〜1、Combat::PlayerComboStep::swordArmClipAmount)
    float m_attackSwordArmClipAmount = 1.0f;

    //! 左腕として扱う骨 (肩・上腕・前腕・手)。初めて使うときに骨の親子関係から作る
    std::vector<std::string> m_offHandBones;

    //! 右腕の付け根の骨 (肩・上腕)。初めて使うときに骨の親子関係から作る
    std::vector<std::string> m_swordArmBones;

    bool m_armBonesBuilt = false;    //!< 腕の骨の一覧を作ったか

    //  腕に使うクリップの割合が1未満の技の間、腕の姿勢を待機の構えと混ぜる
    void DampArmsTowardGuard(CAnimationMesh& mesh, std::unordered_map<std::string, Matrix4x4>& pose);

    //!@}
    //--------------------------------------------------------------
    //! @name 攻撃の踏み込み
    //--------------------------------------------------------------
    //!@{

    //! 再生中の技の踏み込みの倍率 (Combat::PlayerComboStep::rootMotionScale)
    float m_attackRootMotionScale = 1.0f;

    //! 前回腰の位置を取り出した正規化時間
    float m_rootMotionPreviousTime = 0.0f;

    //! まだ取り出されていない右方向の移動量 (ゲーム内の単位)
    float m_pendingRootMotionRight = 0.0f;

    //! まだ取り出されていない前方向の移動量 (ゲーム内の単位)
    float m_pendingRootMotionForward = 0.0f;

    //! 攻撃中の腰の回転の取り込み方。値の意味は SetAttackHipsRotationMode の引数と同じ
    int m_attackHipsRotationMode = 1;

    //!@}
    //--------------------------------------------------------------
    //! @name 足運びの位相と移動の姿勢
    //--------------------------------------------------------------
    //!@{

    //! なめらかにした右方向の速度。入力の速度をそのまま使うと、キーを押した瞬間に重みが跳ぶため
    float m_smoothedVelocityRight = 0.0f;

    //! なめらかにした前方向の速度
    float m_smoothedVelocityForward = 0.0f;

    //! 歩きクリップで両足が最も揃う位相。止まるときと歩き出すときに使う
    //! この位相を使わずに、位相を止めた場所で姿勢を固定すると、脚を開いた姿勢のまま立ち姿へ混ざり、足の位置が最大79単位 (脚の長さは約84) 一気に動く
    float m_locomotionStopPhase = 0.0f;

    //! 両足が揃う、もう一方の位相。両足が揃う瞬間は1周期に2回ある (左足が右足を追い越すときと、その逆)
    //! 立ち姿から歩き出すときは、2つの位相のうち今の位相より先にある方から始める
    float m_locomotionStopPhaseAlt = 0.0f;

    //! 移動の姿勢の割合 (0 は立ち姿、1 は移動のクリップだけ)。速さとは別に持つ
    //! 速さで決めると、小刻みに押したときに速さが上がりきらず、立ち姿と歩きが半分ずつ混ざった中途半端な姿勢が続くため
    float m_locomotionPresence = 0.0f;

    //! 移動の入力を離してからの秒数。移動の姿勢を残す猶予を数える
    float m_locomotionReleaseSeconds = 0.0f;

    //! 足運びの位相を進める速さ (1秒あたりの周期の数) をなめらかにした値
    float m_smoothedCyclesPerSecond = 0.0f;

    //! 最後に動いていた向きの右方向の成分 (長さ1の向き)。止まりかけで向きが決まらないときに使う
    float m_lastLocomotionRight = 0.0f;

    //! 最後に動いていた向きの前方向の成分
    float m_lastLocomotionForward = 1.0f;

    bool m_footPhaseMeasured = false;    //!< 足運びの位相を測ったか

    //! ResyncLocomotionPhase で比べる、基準の歩きクリップの位相ごとの左右の足の位置 (腰から見た位置)
    //! クリップと骨の初期姿勢だけで決まるため、初回に作って保持する。戻るたびに作ると、そのフレームだけ約5ms (Debug ビルド) 重くなる
    std::vector<std::pair<Vector3, Vector3>> m_resyncFootSamples;

    //! m_resyncFootSamples を作ったクリップ
    const aiAnimation* m_resyncFootSamplesClip = nullptr;

    //  クリップごとの足運びの位相のずれと、止まる位相と、1周期で進む距離を測る
    void MeasureLocomotionFootPhases(CAnimationMesh& mesh);

    //  今の脚の姿勢に最も近い位相へ合わせ直す。攻撃や前転から移動へ戻るときに使う
    void ResyncLocomotionPhase(
        CAnimationMesh& mesh,
        const std::unordered_map<std::string, Matrix4x4>& pose);

    //  脚のつなぎに何秒かけるかを、足が実際に動く距離から決める
    //! @return つなぎの秒数 (0.10〜0.40秒)
    //! @detail 近い姿勢へ長くかけると足が止まって見え、遠い姿勢へ短くかけると足が跳んで見えます。
    //!         距離は脚の長さに対する割合で見るため、モデルを差し替えても同じ基準で判断されます。
    float LegBlendDurationFor(
        CAnimationMesh& mesh,
        const std::unordered_map<std::string, Matrix4x4>& fromPose,
        const std::unordered_map<std::string, Matrix4x4>& toPose) const;

    //  攻撃・前転から戻るときの、戻り先の脚の姿勢を返す
    //! @return 止まっていれば待機クリップの脚の姿勢、動いていれば前向きの歩きクリップの脚の姿勢
    std::unordered_map<std::string, Matrix4x4> LocomotionLegTargetPose(
        CAnimationMesh& mesh,
        const CharacterAnimationState& state);

    //  方向と歩調に対応するブレンドツリーのクリップを返す。無いクリップは代用のクリップを返す
    const BlendSpaceClip& BlendSpaceClipOf(Anim::LocomotionDirection direction, Anim::LocomotionGait gait) const;

    //  移動のブレンドツリーで姿勢を作り、骨の行列へ適用する
    //! @param  [in] blendFromPose 戻りの補間の開始側の姿勢。補間しない場合は nullptr
    //! @param  [in] blendRate     上半身の戻りの補間の進み具合 (0〜1)
    //! @param  [in] legBlendRate  脚の戻りの補間の進み具合 (0〜1)。脚は上半身より遅く戻す
    //! @retval true  姿勢を適用した
    //! @retval false ブレンドツリーが使えず、姿勢を適用しなかった
    bool UpdateLocomotionBlendSpace(
        CAnimationMesh& mesh,
        BoneCombMatrix& boneComb,
        const CharacterAnimationState& state,
        float deltaSeconds,
        const std::unordered_map<std::string, Matrix4x4>* blendFromPose,
        float blendRate,
        float legBlendRate);

    //  骨が LowerBodyBones の一覧に入っているかを返す
    bool IsLowerBodyBone(const std::string& boneName) const;

    //!@}
    //--------------------------------------------------------------
    //! @name 脚のずらし (モーションワープ)
    //--------------------------------------------------------------
    //!@{

    //  ずらし (モーションワープ) の対象にする骨の一覧を返す。脚と腰
    //! @detail 腰を外すと、技の腰の位置から立ち姿の腰の位置へ一瞬で移ります。
    //!         腰は脚の親なので、膝も足首もつま先もまとめて同じ量だけ平行移動し、脚全体がその場で跳んで見えます (実測では技の最後の1フレームで膝・足首・つま先がそろって0.27モデル単位ずれる)。
    const std::vector<std::string>& WarpBones() const;

    //! WarpBones の結果。初回に作る
    mutable std::vector<std::string> m_warpBonesCache;

    //  直前の姿勢とクリップの最初の姿勢から、脚のずらしを作る
    //! @param [in]  fromPose 直前の姿勢
    //! @param [in]  clipPose クリップの最初の姿勢
    //! @param [in]  legBones ずらしを作る骨
    //! @param [out] outWarp 骨ごとのずらしの回転
    static void BuildLegWarp(
        const std::unordered_map<std::string, Matrix4x4>& fromPose,
        const std::unordered_map<std::string, Matrix4x4>& clipPose,
        const std::vector<std::string>& legBones,
        std::unordered_map<std::string, Matrix4x4>& outWarp);

    //  ずらしを、残りの割合だけ姿勢へ適用する
    //! @param [in] amount 残りの割合。1 で全部、0 で無し
    static void ApplyLegWarp(
        const std::unordered_map<std::string, Matrix4x4>& warp,
        float amount,
        std::unordered_map<std::string, Matrix4x4>& pose);

    //!@}
};
