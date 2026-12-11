//----------------------------------------------------------------------------
//! @file   enemy.h
//! @brief  竜の敵の AI。間合いの調整、攻撃の選択と予兆・判定・隙の進行、怯み・怒り・弱り具合を扱う
//----------------------------------------------------------------------------
#pragma once

#include <cstdint>
#include "gameobject.h"
#include "../system/CombatAttackTable.h"
#include "../system/EnemyAttackPose.h"
#include "../system/RandomEngine.h"

class player;

//============================================================================
//! 竜の敵。プレイヤーとの間合いを測って動き、攻撃の予兆・判定・隙を状態として進める
//! @detail 攻撃の前に止まって予兆を見せ、攻撃の後に長く止まって隙を見せることで、プレイヤーが反撃できる機会を作ります。
//!         攻撃の時間は CombatAttackTable.h の攻撃データから求め、戦闘判定と同じ値を使います。
//============================================================================
class enemy : public gameobject
{
public:
    //--------------------------------------------------------------
    //! 敵の AI の状態
    //! @detail Approach はプレイヤーへ近づき、Circle は前へ歩きながら弧を描いてプレイヤーの周りを回ります。
    //!         Windup は攻撃の予兆 (溜め)、Active は攻撃の判定が出ている間、Recovery は攻撃の後の隙、Retreat は後ろへ飛びのく間です。
    //!         Flinch は攻撃を受けて怯んでいる間で、行動が止まり、攻撃の予兆も中断されます。
    //!         Roar は怒りに入る合図の咆哮で、攻撃はせず、当たり判定も出ません。
    //!         Turn は攻撃の前にその場で足を踏み替えてプレイヤーの方へ向き直る間で、大型の敵は一瞬では振り向けないため、側面と背後を攻撃する機会になります。
    //!         Dead は倒れるクリップを再生して動かない状態、Standby はプレイヤーを倒して勝利の咆哮を終えた後に立っている状態です。
    //!         Threat は攻撃の合間の威嚇で、うなって頭を振るだけで攻撃は来ないため、攻撃する好機になります。
    //!         撮影のログには番号で書くため、項目は必ず末尾へ足します。
    //--------------------------------------------------------------
    enum class MotionState { Approach, Circle, Windup, Active, Recovery, Retreat, Flinch, Roar, Turn, Dead, Standby, Threat };

    //--------------------------------------------------------------
    //! @name 初期化
    //--------------------------------------------------------------
    //!@{

    //  所属するシーンを受け取って作る
    explicit enemy(IScene* scene);

    //!@}
    //--------------------------------------------------------------
    //! @name gameobject の継承関数
    //--------------------------------------------------------------
    //!@{

    //  AI の状態を1フレームぶん進める
    void update(uint64_t delta) override;

    //  描画はシーン側でモデルを描くため、ここでは描かない
    void draw(uint64_t delta) override;

    //  位置・向き・大きさを原点の既定値に置き、AI の状態を近づく状態へ戻す
    void init() override;

    //  解放するリソースがないため何もしない
    void dispose() override;

    //!@}
    //--------------------------------------------------------------
    //! @name 対象と速度
    //--------------------------------------------------------------
    //!@{

    //  狙うプレイヤーを設定する。nullptr の間は AI を進めない
    void setTarget(player* target);

    //  このフレームの移動量を返す
    Vector3 getVel() const;

    //  このフレームの移動量を設定する
    void setVel(const Vector3& vel);

    //!@}
    //--------------------------------------------------------------
    //! @name 状態の取得とやり直し
    //--------------------------------------------------------------
    //!@{

    //  今の AI の状態を返す
    MotionState getMotionState() const;

    //  戦闘をやり直すときに、AI の状態と怯み・怒り・弱り具合を戦闘の開始時の値へ戻す
    void resetEncounter();

    //  今の状態の名前をデバッグ表示のための日本語の文字列で返す
    const char* getMotionStateName() const;

    //  攻撃の後の隙 (Recovery) の最中なら true を返す
    bool isInRecovery() const;

    //  今の状態に入ってからの時間（秒）を返す
    float getStateTime() const;

    //  今の攻撃の隙 (Recovery) の全体の長さ（秒）を返す。弱り具合と壁へのぶつかりで伸びた分を含む
    float getRecoveryDuration() const { return recoverySeconds(); }

    //  攻撃の予兆を始めてからの時間（秒）を返す。攻撃のモーションの再生位置をこの時間から決める
    //! @detail getStateTime は判定や隙へ移るたびに 0 へ戻るため、クリップの再生位置には使えません。
    float getAttackElapsedSeconds() const;

    //!@}
    //--------------------------------------------------------------
    //! @name 描画との受け渡し
    //--------------------------------------------------------------
    //!@{

    //  描画に使う位置・向き・大きさを返す。モデルの向きの補正、接地のずれ、構えの傾き、尾回転のクリップの向きを反映する
    SRT getRenderSRT() const;

    //  モデルの足元を地面に合わせるための、描画の高さのずれを設定する
    void setVisualGroundOffsetY(float offsetY);

    //  尾回転のモーションを途中で抜けたときのつなぎの間、描く向きを回り始めの向きから物理の向きへ移す割合を設定する
    //! @param  [in] weight 1 は回り始めの向き、0 は物理の向き
    //! @detail つなぎ元の姿勢 (回転の途中のクリップの姿勢) には体の向きの回転が入っているため、描く向きを一気に物理の向きへ変えると二重に回ります。
    //!         つなぎで体の回転が抜けていくのと同じ割合で描く向きを回し、見た目の向きを保ちます。
    void setSpinExitYawWeight(float weight) { m_spinExitYawWeight = weight; }

    //  骨に当てている姿勢が、回っている間か隙の尾回転のクリップかを設定する。アニメーションを更新するたびに呼ぶ
    //! @param  [in] fromClip true のとき、体の向きの回転がクリップに入っているため、描く向きを回り始めの向きにする
    void setRenderSpinFromClip(bool fromClip) { m_renderSpinFromClip = fromClip; }

    //!@}
    //--------------------------------------------------------------
    //! @name 選択中の攻撃
    //--------------------------------------------------------------
    //!@{

    //  選択中の攻撃の種類を返す。戦闘判定と HUD で同じ値を参照し、見えている予兆と実際に来る攻撃を必ず一致させる
    Combat::EnemyAttackKind getAttackKind() const;

    //  選択中の攻撃の時間と威力のデータを返す
    const Combat::AttackData& getAttackData() const;

    //  選択中の叩き付けが、右の前脚の後に左の前脚でも振り下ろす2連なら true を返す
    //! @detail 2連にするかは攻撃を選んだときに決め、その攻撃が終わるまで変えません。
    //!         判定の長さと当たる回数、左右反転のアニメーションで同じ値を参照するためです。
    bool isSlamCombo() const { return m_slamCombo && m_attackKind == Combat::EnemyAttackKind::Slam; }

    //!@}
    //--------------------------------------------------------------
    //! @name 怯み
    //--------------------------------------------------------------
    //!@{

    //  攻撃を受けたときに怯み値を溜め、しきい値を超えたら怯む
    //! @param  [in] amount          溜める怯み値
    //! @param  [in] hitFromPosition 攻撃してきた相手の位置。怯むときに顔を背ける向きを決める
    //! @retval true  このときに怯んだ
    //! @retval false 怯まなかった
    bool addPostureDamage(float amount, const Vector3& hitFromPosition);

    //  ジャスト回避からの反撃を受けたときに、怯み値に関係なく怯む
    //! @param  [in] hitFromPosition 反撃してきたプレイヤーの位置。怯むときは、この位置と反対側へ顔を背ける
    //! @retval true  このときに怯んだ
    //! @retval false 怯まなかった(すでに怯んでいる・咆哮中・倒れている)
    //! @detail 怯み値と怯んだ回数は変えません。攻撃を当てて怯ませるときのしきい値を上げないためです。
    bool flinchFromCounter(const Vector3& hitFromPosition);

    //  怯んでいる最中なら true を返す
    bool isFlinching() const;

    //!@}
    //--------------------------------------------------------------
    //! @name 怒り
    //--------------------------------------------------------------
    //!@{

    //  受けたダメージを溜め、一定を超えたら怒る。怒っている間は動きが速く、攻撃が続けて来る
    //! @param  [in] damage 受けたダメージ
    //! @retval true  このときに怒りに入った。呼び出し側で咆哮の音と画面の揺れを出し、攻撃を取り消す
    //! @retval false 怒りに入っていない
    bool addRageDamage(float damage);

    //  調整と撮影のため、ダメージを与えずに怒らせる。dev_settings.ini の rage_at_start とデバッグ表示のボタンから呼ぶ
    void forceRage();

    //  怒っている間は true を返す
    bool isEnraged() const { return m_rageSeconds > 0.0f; }

    //  怒りに入る咆哮の最中なら true を返す
    bool isRoaring() const { return m_motionState == MotionState::Roar; }

    //  登場の演出の咆哮の姿勢を付けるため、咆哮の音を鳴らしてからの時間（秒）を設定する
    //! @param  [in] seconds 負の値のときは咆哮していない
    //! @detail 登場の間は敵の AI を動かさないため、状態 (Roar) ではなく時刻を外から渡して姿勢だけを付けます。
    void setIntroRoarTime(float seconds) { m_introRoarTime = seconds; }

    //!@}
    //--------------------------------------------------------------
    //! @name 決着
    //--------------------------------------------------------------
    //!@{

    //  体力が 0 になったときに呼ぶ。倒れるクリップの再生へ移り、以後は動かない
    void beginDeath();

    //  プレイヤーを倒したときに呼ぶ。出している攻撃は最後まで動かし、一拍おいて勝利の咆哮を上げ、その後は立っているだけになる
    //! @detail 攻撃を途中で止めると固まって見えるため、最後まで動かします。
    //!         怒りの咆哮の最中に倒したときは既に吠えているため、吠え直しません。
    void notifyPlayerFallen()
    {
        m_playerFallen = true;
        m_victoryRoarDone = m_motionState == MotionState::Roar;
    }

    //!@}
    //--------------------------------------------------------------
    //! @name デバッグ表示に出す値
    //--------------------------------------------------------------
    //!@{

    //  次に怒るまでに溜まったダメージを返す
    float getRageDamage() const { return m_rageDamage; }

    //  怒りに入るダメージのしきい値を返す
    float getRageThreshold() const;

    //  怒りの残り時間（秒）を返す
    float getRageSecondsLeft() const { return m_rageSeconds; }

    //  怒った回数を返す
    int getRageCount() const { return m_rageCount; }

    //  溜まっている怯み値を返す
    float getPosture() const;

    //!@}
    //--------------------------------------------------------------
    //! @name 弱り具合
    //--------------------------------------------------------------
    //!@{

    //  残りの体力の割合を受け取り、弱り具合を更新する。体力のゲージを出さない代わりに、弱り具合で動き・隙・姿勢を変える
    //! @param  [in] ratio 残りの体力の割合（0〜1）
    //! @retval true  弱り具合が1段悪くなり、よろめいた。呼び出し側で攻撃を取り消す
    //! @retval false 弱り具合が変わっていない
    bool setHealthRatio(float ratio);

    //  今の弱り具合を返す
    Combat::EnemyCondition getCondition() const;

    //  今の弱り具合の名前をデバッグ表示のための文字列で返す
    const char* getConditionName() const;

    //  移動の速さの倍率を返す。歩きのアニメーションを移動の速さに合わせて遅くするために使う
    float getMoveSpeedScale() const { return moveSpeedScale(); }

    //!@}
    //--------------------------------------------------------------
    //! @name 怯み耐性
    //--------------------------------------------------------------
    //!@{

    //  次に怯むまでに必要な怯み値を返す。怯むたびに上がる
    float getFlinchThreshold() const;

    //  怯んだ回数を返す
    int getFlinchCount() const;

    //!@}
    //--------------------------------------------------------------
    //! @name 手続きで付ける構え
    //--------------------------------------------------------------
    //!@{

    //  演出で加えている体の傾き・ひねり・高さを返す。傾けると足元の最下点が変わるため、接地のずれを計算する側で使う
    Combat::EnemyPoseOffset getAttackPoseOffset() const;

    //  攻撃ごとに首・あご・尾・前脚を動かす量を返す。攻撃の形を種類ごとに変えるために使う
    Combat::EnemyTellPose getAttackTellPose() const;

    //!@}
    //--------------------------------------------------------------
    //! @name 尾回転
    //--------------------------------------------------------------
    //!@{

    //  尾回転 (体ごと半回転して尾で薙ぐ攻撃) の半回転の回数を返す
    //! @detail 回る向きと回数は、当たり判定・アニメーション・構えで同じ値を参照する必要があるため公開します。
    //!         回転は物理の向き (m_srt.rot.y) を回して作るため、当たり判定 (敵の向きの反対が尾の向き) と見た目は一致します。
    int getSpinHalfTurns() const { return m_spinHalfTurns; }

    //  尾回転の回る向きを返す。+1 か -1
    float getSpinSign() const { return m_spinSign; }

    //  尾回転のモーションの再生位置（秒）を返す。尾回転の溜め・判定・隙の間でなければ負の値
    float getTailSpinClipSeconds() const;

    //  尾回転で回っている最中 (Active) なら true を返す。回転中は脚を動かすため、アニメーション側で参照する
    bool isTailSpinning() const;

    //!@}
    //--------------------------------------------------------------
    //! @name 突進
    //--------------------------------------------------------------
    //!@{

    //  突進で走っている最中 (Active) なら true を返す。走っている間は歩きのクリップを速く再生する
    bool isChargeRunning() const;

    //  走り終えて滑りながら止まっている最中なら true を返す。脚は走りより遅く動かす
    bool isChargeSkidding() const;

    //  壁にぶつかってよろめいている最中なら true を返す
    bool isChargeStunned() const;

    //  走っている最中に壁で止められたことを知らせる。走るのをやめ、その場で長くよろめく (大きな隙)
    //! @retval true  走りを止めた
    //! @retval false 走っていなかった
    //! @detail 壁との衝突はシーン側で解きます。
    bool notifyChargeBlocked();

    //!@}
    //--------------------------------------------------------------
    //! @name 尾回転の進み具合
    //--------------------------------------------------------------
    //!@{

    //  半回転と半回転の間で一拍おいている最中なら true を返す。回っていないのに足踏みして見えないよう、この間は脚も止める
    bool isTailSpinPausing() const;

    //  構えを求めるために渡す、尾回転の状態 (回る向き・半回転の回数・判定の長さ) を返す
    Combat::EnemySpinState getSpinState() const;

    //  回転の進み具合（0〜1）を返す。回転の前は 0、隙では 1
    float getSpinProgress() const;

    //!@}
    //--------------------------------------------------------------
    //! @name 調整用の設定
    //--------------------------------------------------------------
    //!@{

    //  敵に攻撃させず、その場でプレイヤーの方を向かせるだけにする。プレイヤーの攻撃のモーションを、敵の攻撃に邪魔されずに見比べるために使う
    void setPassive(bool passive) { m_passive = passive; }

    //  攻撃させない設定のときは true を返す
    bool isPassive() const { return m_passive; }

    //  攻撃の種類を固定する。デバッグ表示からだけ使う
    //! @param  [in] kind 固定する攻撃の種類。nullptr で固定を解く
    //! @detail 構えを見比べるには同じ攻撃を繰り返し出させる必要がありますが、通常の選択は距離と直前の攻撃で変わるため、狙った攻撃が出るまで待つことになります。
    void setForcedAttackKind(const Combat::EnemyAttackKind* kind);

    //  攻撃の選択に使う乱数を固定のシードで初期化し直す。自動のプレイヤーでの調整や撮影で、同じ選び方を再現するために使う
    //! @param  [in] seed シード
    //! @detail 呼ばなければ実行のたびに違う乱数列になります。
    void reseedAttackRandom(uint64_t seed) { m_attackRandom.reseed(seed); }

    //  撮影と比較のため、構え (EnemyAttackPose) の加算を切り替える。全ての個体で共通の設定のため static で持つ
    static void setAttackPoseEnabled(bool enabled) { s_attackPoseEnabled = enabled; }

    //  構えを加算する設定なら true を返す
    static bool isAttackPoseEnabled() { return s_attackPoseEnabled; }

    //!@}
    //--------------------------------------------------------------
    //! @name モデルごとの見せ方の設定
    //--------------------------------------------------------------
    //!@{

    //  咆哮と攻撃 (叩き付け・噛みつき・薙ぎ払い) の動きがクリップに入っているモデルでは、手続きで足す全身の傾きと首やあごの構えを出さない
    //! @detail クリップの動きに重なって形が崩れるためです。
    static void setClipDrivenPoses(bool roar, bool attacks)
    {
        s_roarFromClip = roar;
        s_attacksFromClip = attacks;
    }

    //  怯みの動きがクリップにあるモデルでは、手続きの前後の傾きを足さない
    static void setFlinchFromClip(bool fromClip) { s_flinchFromClip = fromClip; }

    //  尾回転のモーション (溜め・半回転・一拍・隙、体の向きの回転まで入ったクリップ) があるモデルでは、手続きの構えを足さず、描画の向きから回った分を引く
    static void setTailSpinFromClip(bool fromClip) { s_tailSpinFromClip = fromClip; }

    //  尾回転をクリップで見せる設定なら true を返す
    static bool isTailSpinFromClip() { return s_tailSpinFromClip; }

    //  弱り具合 (疲れ・瀕死) をクリップと息づかいで見せるモデルでは、全身を前へ傾ける手続きの姿勢 (EnemyConditionPose) を足さない
    //! @detail 体を1枚の板のように傾けると、地面に着いた足ごと回って尾が床へ沈み、体が浮くためです。
    static void setConditionFromClip(bool fromClip) { s_conditionFromClip = fromClip; }

    //  足で立たせるモデルでは、火球の「反る・突き出す」と突進の「構える・前のめりで走る・反って止まる」を、全身の傾きではなく胸の上下 (背骨) で見せる
    //! @detail 全身を1枚の板のまま傾けると、地面に着いた足ごと回って片側の2本が床から浮きます。
    //!         火球では溜めの間に後ろ足が最大 7 浮き、突進では前足と後ろ足で床に着く高さが約 5 違って、着く足が替わるたびに体が上下します。
    //!         胸を動かした分の前足は、脚の IK で地面に残します。
    static void setAttackTiltOnChest(bool onChest) { s_attackTiltOnChest = onChest; }

    //  全身の傾きの代わりに胸を持ち上げる量を返す。EnemyTellPose::chestHeave に足し、正の値で胸が上がる
    float getAttackChestLift() const;

    //!@}
    //--------------------------------------------------------------
    //! @name モデルごとの攻撃の設定
    //--------------------------------------------------------------
    //!@{

    //  攻撃の種類ごとに、振る部位が届く距離の内側の端と、それより近い相手から下がって取り直す距離を設定する
    //! @param  [in] kind          設定する攻撃の種類
    //! @param  [in] minDistance   部位が届く距離の内側の端（表の長さ）。0 なら間合いを取り直さない
    //! @param  [in] standDistance 下がって取り直す距離（表の長さ）
    //! @detail 部位が届く距離はモデルのクリップの動きによって異なるため、モデルの設定から渡します。
    static void setAttackStandDistance(Combat::EnemyAttackKind kind, float minDistance, float standDistance)
    {
        const size_t index = static_cast<size_t>(kind);
        if (index < ATTACK_KIND_COUNT)
        {
            s_attackMinStandDistance[index] = minDistance;
            s_attackStandDistance[index] = standDistance;
        }
    }

    //  怒っている間の叩き付けを、右の前脚の後に左の前脚でも振り下ろす2連にするかを設定する
    //! @param  [in] enabled 左の前脚の振り下ろしをモデルで見せられる場合だけ true。既定は false
    static void setSlamComboEnabled(bool enabled) { s_slamComboEnabled = enabled; }

    //!@}
    //--------------------------------------------------------------
    //! @name 威嚇
    //--------------------------------------------------------------
    //!@{

    //  威嚇のクリップがあるモデルだけ威嚇させる
    static void setThreatEnabled(bool enabled) { s_threatEnabled = enabled; }

    //! 威嚇の長さ（秒）。クリップ (Scream2 の 3.5 秒) はこの長さに合わせて少し速く再生する
    static constexpr float THREAT_SECONDS = 2.8f;

    //!@}

private:
    //--------------------------------------------------------------
    //! @name モデルごとの見せ方の値
    //--------------------------------------------------------------
    //!@{

    static inline bool s_attackPoseEnabled = true;     //!< 構え (EnemyAttackPose) を加算する
    static inline bool s_roarFromClip = false;         //!< 咆哮の動きをクリップで見せる
    static inline bool s_attacksFromClip = false;      //!< 叩き付け・噛みつき・薙ぎ払いの動きをクリップで見せる
    static inline bool s_flinchFromClip = false;       //!< 怯みの動きをクリップで見せる
    static inline bool s_tailSpinFromClip = false;     //!< 尾回転の動きと体の向きの回転をクリップで見せる
    static inline bool s_conditionFromClip = false;    //!< 弱り具合をクリップと息づかいで見せる
    static inline bool s_threatEnabled = false;        //!< 威嚇のクリップがあり、威嚇させる
    static inline bool s_attackTiltOnChest = false;    //!< 火球と突進の傾きを全身ではなく胸の上下で見せる

    //!@}
    //--------------------------------------------------------------
    //! @name モデルごとの攻撃の値
    //--------------------------------------------------------------
    //!@{

    static inline bool s_slamComboEnabled = false;    //!< 怒っている間の叩き付けを2連にする。全ての個体で共通

    //! Combat::EnemyAttackKind の要素の数。攻撃の種類を増やしたときは、この値も同じ数にする
    static constexpr size_t ATTACK_KIND_COUNT = 6;

    //! 攻撃の種類ごとの、振る部位が届く距離の内側の端（表の長さ）。0 の攻撃は間合いを取り直さない
    static inline float s_attackMinStandDistance[ATTACK_KIND_COUNT] = {};

    //! 攻撃の種類ごとの、届く距離より近い相手から下がって取り直す距離（表の長さ）
    static inline float s_attackStandDistance[ATTACK_KIND_COUNT] = {};

    //!@}
    //--------------------------------------------------------------
    //! @name 胸の上下と姿勢のつなぎ
    //--------------------------------------------------------------
    //!@{

    //  胸の上下へ移す攻撃 (火球と突進。壁にぶつかったよろめきは除く) なら true を返す
    bool attackTiltGoesToChest() const;

    //  今の状態の式どおりの胸の上下 (m_chestCarry を足す前) を返す
    float computeChestLift() const;

    float m_chestCarry = 0.0f;    //!< 状態が変わった瞬間の胸の上下の食い違い。m_poseCarry と同じく短い時間で 0 へ戻す

    //  切り替わる直前の傾きと今の状態の傾きの差を m_poseCarry と m_chestCarry に残す
    //! @param  [in] before      切り替わる直前の体の傾き
    //! @param  [in] chestBefore 切り替わる直前の胸の上下
    void carryPoseFrom(const Combat::EnemyPoseOffset& before, float chestBefore);

    //!@}
    //--------------------------------------------------------------
    //! @name 威嚇の判定
    //--------------------------------------------------------------
    //!@{

    int m_threatCounter = 0;    //!< 威嚇を出す間隔を数えるための、隙が明けた回数

    //  隙が明けたときに威嚇するかを返す。プレイヤーへ正面を向いて隙が明けた2回に1回で、怒っている間と背を向けているときはしない
    bool shouldThreatenAfterRecovery(const Vector3& targetPosition);

    //!@}
    //--------------------------------------------------------------
    //! @name クリップで見せる動きの判定
    //--------------------------------------------------------------
    //!@{

    //  咆哮の動きをクリップで見せている最中なら true を返す
    bool isRoarFromClip() const;

    //  攻撃の動きをクリップで見せている最中なら true を返す
    bool isAttackFromClip() const;

    //!@}
    //--------------------------------------------------------------
    //! @name 状態の遷移
    //--------------------------------------------------------------
    //!@{

    //  状態を切り替え、状態の時間を 0 へ戻す。切り替わりで飛ぶ体の傾きは m_poseCarry に残して短い時間でつなぐ
    void changeState(MotionState nextState);

    //  怯みを始める。相手のいる側と反対へ顔を背ける
    //! @param [in] fromPosition 攻撃してきた相手の位置。この位置と反対側へ顔を背ける
    void startFlinch(const Vector3& fromPosition);

    //  選んだ攻撃の予兆 (溜め) へ入る。尾回転なら、この時点で回る向きも決める
    //! @detail 溜めの最初のコマから、回る向きに合ったモーション (左回り・右回り) を描くためです。
    //!         次の更新で決めると、最初のコマだけ前回の向きのモーションが選ばれ、歩きからのつなぎが途切れて姿勢が飛びます。
    void enterWindup(const Vector3& targetPosition);

    //  描画用の構え (EnemyAttackPose.h) へ渡すため、AI の状態を攻撃の段階へ変換する
    Combat::EnemyAttackPhase currentAttackPhase() const;

    //!@}
    //--------------------------------------------------------------
    //! @name 攻撃の選択
    //--------------------------------------------------------------
    //!@{

    //  距離と直前の攻撃から次の攻撃を選ぶ
    //! @param  [in] distance     プレイヤーまでの水平の距離
    //! @param  [in] playerBehind true なら、近接の候補から尾回転を選ぶ (背後の相手へ向き直らずに応じる)
    void selectNextAttack(float distance, bool playerBehind = false);

    //  近い相手への攻撃を、距離・相手の動き・怒り・最近出した攻撃で決めた重みに比例した確率で1つ選ぶ
    //! @detail 近接の4種類に加え、離れた相手への攻撃の待ち時間が明けていれば、火球と突進も低い重みで候補に入れます。
    //! @param  [in] distance プレイヤーまでの水平の距離
    //! @return 選んだ攻撃。直前と同じ攻撃は返さない
    Combat::EnemyAttackKind pickMeleeAttack(float distance);

    //  攻撃すると決めたときに呼ぶ。正面がプレイヤーへ向いていれば攻撃を選んで予兆へ入り、向いていなければ、まずその場で向き直る (Turn)
    //! @detail 歩いている最中なら、先に歩きながら止まります。背後の相手には尾回転で応じることもあります。
    void requestAttack(float distance, const Vector3& targetPosition);

    //  選んだ攻撃を始める。部位が届く距離より近い相手 (懐) なら、予兆の前に下がって間合いを取り直す
    //! @param  [in] distance       プレイヤーまでの水平の距離
    //! @param  [in] targetPosition プレイヤーの位置
    //! @detail 爪と尾は後ろ足を地面に着けたまま振るため、届く距離の範囲が変わらず、懐の相手には頭の上や体の外を通ります。
    //!         予兆の間は足が滑らないよう動かないため、間合いは予兆の前に取り直します。
    void beginChosenAttack(float distance, const Vector3& targetPosition);

    //  離れた相手への攻撃を出せる状態なら true を返す。一度出したら RANGED_ATTACK_INTERVAL_SECONDS の間を空ける
    bool canUseRangedAttack() const;

    //  予兆の間にプレイヤーの方へ向き直る速さ (差の何割を1秒で詰めるか) を返す。火球と突進は予兆の終わり際に向き直りを止めて狙いを決めるため 0 を返す
    float windupTurnRate() const;

    //!@}
    //--------------------------------------------------------------
    //! @name 移動と向き
    //--------------------------------------------------------------
    //!@{

    //  プレイヤーまでの水平の距離を返す
    float distanceToTarget(const Vector3& targetPosition) const;

    //  プレイヤーの方を向くときの Y 軸の回転角（ラジアン）を返す
    float angleToTarget(const Vector3& targetPosition) const;

    //  目標の向きへ回る。大型の敵は一瞬では振り向けないため、回る速さに上限を設ける
    //! @param  [in] targetYaw    目標の Y 軸の回転角（ラジアン）
    //! @param  [in] deltaSec     経過時間（秒）
    //! @param  [in] turnRate     差の何割を1秒で詰めるか。差が小さいほどゆっくり回る
    //! @param  [in] maxTurnSpeed 回る速さの上限（ラジアン/秒）
    void turnTowardYaw(float targetYaw, float deltaSec, float turnRate, float maxTurnSpeed);

    //  プレイヤーの方へ回る。引数の意味は turnTowardYaw と同じ
    void faceTarget(const Vector3& targetPosition, float deltaSec, float turnRate, float maxTurnSpeed);

    //  正面とプレイヤーへの向きの差（0〜π）を返す
    float facingErrorTo(const Vector3& targetPosition) const;

    //  正面の向きへ指定の距離だけ動く。負の値で後ろへ動く
    void moveInFacingDirection(float distance);

    //  歩く速さ (m_locomotionSpeed) を目標の速さへ加速と減速で近づけ、その速さで正面へ動く
    //! @detail 速さを状態ごとに決めて切り替えると、0 と最高速が1フレームで切り替わり、急に止まって急に動き出す機械のような動きになるためです。
    void driveLocomotion(float targetSpeed, float deltaSec, float accel, float decel);

    //!@}
    //--------------------------------------------------------------
    //! @name 尾回転の開始
    //--------------------------------------------------------------
    //!@{

    //  尾回転の溜めに入ったときに回る向きを決める
    //! @detail 溜めの捻り (回る向きと逆へ捻る) が回る向きの手がかりになるため、溜めの終わりではなく始めに決めます。
    //!         終わりに決めると、捻りと逆へ回ることがあります。
    void chooseTailSpinSign(const Vector3& targetPosition);

    //  尾回転に入る瞬間に、回り始めの向きを決める
    void beginTailSpin(const Vector3& targetPosition);

    //!@}
    //--------------------------------------------------------------
    //! @name 間合いと移動の速さ
    //--------------------------------------------------------------
    //!@{

    static constexpr float PREFERRED_DISTANCE = 26.0f;    //!< 周回の弧を描くときに保とうとする距離
    static constexpr float ATTACK_DISTANCE = 32.0f;       //!< 近づいている間に攻撃を決める距離
    static constexpr float RETREAT_DISTANCE = 38.0f;      //!< 後退をやめる距離
    static constexpr float APPROACH_SPEED = 84.0f;        //!< 近づく速さ（長さ/秒）

    //! 周回の速さ（長さ/秒）。前へ歩きながら弧を描き、CIRCLE_TURN_SPEED と合わせて半径 = 速さ / 回る速さ ≒ 29 の弧になる
    //! 速さを 56 にすると弧が約 37 と大きくなり、攻撃を決める距離 (32) へ入りにくい
    static constexpr float CIRCLE_SPEED = 44.0f;

    //! 止まった状態から周回の歩きへ入るとき、動き出すまで待つ時間（秒）
    //! 描画で直前の姿勢から歩きへつなぐ時間 (GameScene の ENEMY_CLIP_SWITCH_BLEND_SECONDS 0.3 秒) の大半にあたる
    static constexpr float CIRCLE_START_DELAY = 0.20f;

    static constexpr float CIRCLE_START_RAMP = 0.50f;     //!< 周回の歩きが全力になるまでの時間（秒）
    static constexpr float RETREAT_SPEED = 98.0f;         //!< 後退の速さ（長さ/秒）

    //!@}
    //--------------------------------------------------------------
    //! @name 向き直りの速さと角度
    //--------------------------------------------------------------
    //!@{

    // 回る速さの上限（ラジアン/秒）。上限が無いと、真後ろへ回り込まれても1秒足らずで向き直る (毎秒 1000 度以上)
    // 大型のモンスターのように、大きく回り込まれたら向き直るのに時間がかかるようにする。どれも移動の速さの倍率 (怒り・弱り具合) を掛けて使う
    static constexpr float APPROACH_TURN_SPEED = 1.75f;      //!< 近づく間。約 100 度/秒
    static constexpr float CIRCLE_TURN_SPEED = 1.50f;        //!< 周回の間。約 86 度/秒
    static constexpr float TURN_IN_PLACE_SPEED = 2.00f;      //!< 止まって向き直る間。約 115 度/秒で、歩きながらより速い
    static constexpr float WINDUP_TURN_SPEED = 1.40f;        //!< 予兆の間の追いかけ。約 80 度/秒

    //! 攻撃へ入ってよい正面のずれ（ラジアン、約 35 度）。これより外れていたら、まずその場で向き直る
    //! 向き直らずに攻撃すると、当たり判定が正面寄りだけのため、横にいる相手へ噛みつきが空振りする
    static constexpr float ATTACK_ALIGN_ANGLE = 0.61f;

    //! 背後にいるとみなす角度（ラジアン、約 100 度）。背後の相手へは、向き直らずに尾回転で応じることがある
    static constexpr float BEHIND_ANGLE = 1.75f;

    //! 向き直りを諦めて周回へ戻る時間（秒）。プレイヤーが回り続けて追いつけないときのため
    static constexpr float TURN_TIMEOUT_SECONDS = 2.2f;

    //!@}
    //--------------------------------------------------------------
    //! @name 攻撃の時間と移動の倍率
    //--------------------------------------------------------------
    //!@{

    //  予兆の長さ（秒）を返す
    //! @detail 攻撃の時間の定義は CombatAttackTable.h にあり、攻撃の種類ごとに長さが変わるため、選択中の攻撃データ (m_attackKind) から毎回求めます。
    //!         戦闘判定でも同じデータを参照するため、見た目の予備動作と実際の攻撃判定が一致します。
    float windupSeconds() const;

    //  判定が出ている長さ（秒）を返す。尾回転は半回転の回数で長さが変わる
    float activeSeconds() const;

    //  攻撃の後の隙の長さ（秒）を返す。弱っているほど長く、突進で壁にぶつかったときはよろめく分だけ長い
    float recoverySeconds() const;

    //  移動の速さの倍率を返す。弱っているほど遅く、怒っている間は速い
    //! @detail 攻撃の踏み込みには掛けません。掛けると攻撃の届く距離と見た目が食い違います。
    float moveSpeedScale() const;

    //!@}
    //--------------------------------------------------------------
    //! @name 歩く速さの加速と減速
    //--------------------------------------------------------------
    //!@{

    static constexpr float RETREAT_SECONDS = 0.30f;    //!< 後退する時間（秒）。加速しながら下がるため、十分な距離を下がれる長さにする

    // 歩く速さの加速と減速（長さ/秒/秒）。大型の体は重いため、出だしはゆっくりで、止まるのにも数歩かかる
    //   加速 230: 止まった状態から近づく速さ (84) まで約 0.37 秒
    //   減速 330: 近づく速さから止まるまで約 0.25 秒
    // 予兆と向き直りに入るときは早めに止める。滑りながら攻撃すると、届く距離が予兆とずれる
    static constexpr float LOCOMOTION_ACCEL = 230.0f;         //!< 歩きの加速
    static constexpr float LOCOMOTION_DECEL = 330.0f;         //!< 歩きの減速
    static constexpr float LOCOMOTION_STOP_DECEL = 560.0f;    //!< 予兆・向き直り・隙などで止まるときの減速
    static constexpr float RETREAT_ACCEL = 700.0f;            //!< 後退の加速。飛びのく動きのため、ほかより強く蹴り出す

    // 攻撃する・向き直ると決めたら、まず歩きながら止まり、止まりきってから予兆へ入る。歩く脚のまま減速するため足は滑らない
    // 予兆に入った瞬間に止めると、急に止まって見える。周回の速さ (44) から約 0.2 秒、約 5 進んで止まる
    static constexpr float BRAKE_DECEL = 200.0f;      //!< 攻撃の前に止まるときの減速（長さ/秒/秒）
    static constexpr float BRAKE_DONE_SPEED = 3.0f;   //!< 止まりきったとみなす速さ（長さ/秒）
    bool m_brakingForAttack = false;                  //!< 攻撃の前に歩きながら止まっている最中

    //!@}
    //--------------------------------------------------------------
    //! @name 間合いの取り直し
    //--------------------------------------------------------------
    //!@{

    //! 懐の相手から下がって間合いを取り直している最中の、目指す距離（表の長さ）。0 なら普通の後退
    //! 止まりきったら、選んであった攻撃の予兆へ入る
    float m_spacingDistance = 0.0f;

    bool m_spacingBraking = false;    //!< 目指す距離に届くため、下がるのをやめて止まっている最中
    bool m_spacingHop = false;        //!< 間合いの取り直しを、後ろ歩きではなく飛び退く速さで行う (近い相手への火球の前)

    //! 間合いを取り直す後ろ歩きの速さ（長さ/秒）。普通の後退 (飛びのく速さ 98) より遅く、数歩で下がる速さにする
    static constexpr float SPACING_SPEED = 60.0f;

    //! 間合いを取り直す時間の上限（秒）。壁際やプレイヤーが付いてくる場合は届く距離まで離れられないため、この時間でその場で振る
    static constexpr float SPACING_MAX_SECONDS = 0.9f;

    //!@}
    //--------------------------------------------------------------
    //! @name 叩き付けの2連の追い直し
    //--------------------------------------------------------------
    //!@{

    //  叩き付けの2連で左の前脚を振り上げている間、プレイヤーへ向き直り、爪が届く距離まで間合いを詰め直す
    //! @param  [in] targetPosition プレイヤーの位置
    //! @param  [in] distance       プレイヤーまでの水平の距離（表の長さ）
    //! @param  [in] deltaSec       この更新で進める時間（秒）
    //! @detail 1発目は懐の相手から下がって間合いを取ってから振るため、1発目を避けて動いたプレイヤーには、その場で振る2発目は届きません。
    //!         左の前脚を振り下ろす前に追い直し、1発目を避けただけでは2発目から逃れられないようにします。
    //!         追う速さと回る速さには上限があるため、2発目の振り上げを見てもう一度大きく避ければ外れます。
    void trackForSlamComboSecondHit(const Vector3& targetPosition, float distance, float deltaSec);

    //! 追い直しで回る速さの上限（ラジアン/秒）。約 170 度/秒で、振り上げの 0.45 秒の間に約 75 度まで向き直る
    //! 予兆の間の追いかけ (WINDUP_TURN_SPEED) より速く、1発目の横へ前転で抜けた相手にも向き直れる速さにする
    static constexpr float COMBO_TRACK_TURN_SPEED = 3.0f;

    //! 追い直しで前へ詰める速さの上限（表の長さ/秒）。振り上げの間の動きの山形の重みを掛けるため、詰める距離は最大で約 20
    //! 前転の移動距離 (34) より短くし、振り上げを見て離れる前転で外せる余地を残す
    static constexpr float COMBO_TRACK_FORWARD_SPEED = 70.0f;

    //! 追い直しで後ろへ下がる速さの上限（表の長さ/秒）。下がる距離は最大で約 11
    //! 懐へ入り直した相手から離れすぎず、爪の届く距離の内側の端 (42) より外へ出られる量にする
    static constexpr float COMBO_TRACK_BACK_SPEED = 40.0f;

    //! 目指す距離との差 1 あたりに出す速さ（1/秒）。差が 14 以上あれば前へ詰める速さの上限で動く
    static constexpr float COMBO_TRACK_GAIN = 5.0f;

    //! 左の前脚の爪が当たる向きへ合わせるため、プレイヤーを正面からずらす角度（ラジアン、約 7.5 度）。正の値でプレイヤーが左側に来る
    //! 右の前脚の爪が当たるのは正面から右へ約 15 度までの細い範囲のため、左右反転した左の前脚では正面から左へ約 15 度までになる
    static constexpr float COMBO_AIM_YAW_OFFSET = 0.13f;

    //!@}
    //--------------------------------------------------------------
    //! @name 周回と更新の時間
    //--------------------------------------------------------------
    //!@{

    static constexpr float MIN_CIRCLE_SECONDS = 0.55f;    //!< 周回を続ける最短の時間（秒）。移動の速さの倍率に合わせて伸び縮みする
    static constexpr float MAX_CIRCLE_SECONDS = 1.40f;    //!< 周回を続ける最長の時間（秒）。移動の速さの倍率に合わせて伸び縮みする
    static constexpr float MAX_DELTA_SECONDS = 0.1f;      //!< 1回の更新で進める時間の上限（秒）。処理が止まった後に AI を大きく進めないようにする

    //! 離れた相手への攻撃を出してから、次に出せるまでの時間（秒）
    //! 間を空けないと、突進で離れた後にまた遠いので突進する、を繰り返して近づいてこなくなる
    static constexpr float RANGED_ATTACK_INTERVAL_SECONDS = 3.2f;

    //!@}
    //--------------------------------------------------------------
    //! @name 移動と攻撃の状態
    //--------------------------------------------------------------
    //!@{

    Vector3 m_move{0, 0, 0};             //!< このフレームの移動量
    float m_locomotionSpeed = 0.0f;      //!< 歩いている速さ（長さ/秒）。正面へ正、後ろへ負。状態が変わっても途切れさせない
    Vector3 m_destrot{0, 0, 0};          //!< turnTowardYaw の目標の向き。y だけを使う
    player* m_target{nullptr};           //!< 狙うプレイヤー
    MotionState m_motionState = MotionState::Approach;    //!< 今の AI の状態
    float m_stateTime = 0.0f;            //!< 今の状態に入ってからの時間（秒）
    float m_attackElapsed = 0.0f;        //!< 予兆・判定・隙をまたいで数える、攻撃を始めてからの時間（秒）
    float m_circleDirection = 1.0f;      //!< 周回で回る向き。+1 か -1 で、後退を終えるたびに入れ替える
    bool m_circleFromStill = false;      //!< 止まった状態から周回へ入った。歩き出しをゆっくりにする
    float m_visualGroundOffsetY = 0.0f;  //!< 描画の高さのずれ。モデルの足元を地面に合わせる
    float m_spinExitYawWeight = 0.0f;    //!< 尾回転のモーションを抜けるつなぎで、描く向きを回り始めの向きへ戻す割合（0〜1）
    bool m_renderSpinFromClip = false;   //!< 骨に当てている姿勢が尾回転のクリップで、体の向きの回転がクリップに入っている
    Combat::EnemyAttackKind m_attackKind = Combat::EnemyAttackKind::Slam;    //!< 選択中の攻撃

    //! 直前に使った攻撃。同じ攻撃が続けて出ると読み合いにならないため、次の選択で避ける
    Combat::EnemyAttackKind m_previousAttackKind = Combat::EnemyAttackKind::Slam;

    int m_attackSelectCounter = 0;       //!< 0〜6 の巡回の数。尾回転の回転数の出し分けに使う

    //! 近接攻撃を重みで選ぶための乱数。既定では実行のたびに違う乱数列になる
    RandomEngine m_attackRandom;

    //! 直前に実際に出した (予兆へ入った) 攻撃。同じ攻撃を続けて出さないために使う
    Combat::EnemyAttackKind m_lastStartedAttackKind = Combat::EnemyAttackKind::Slam;
    bool m_hasStartedAttack = false;     //!< 戦闘が始まってから攻撃を1回でも出した

    //! 攻撃の種類ごとの「最近出した回数」。攻撃を出すたびに減らし、出した攻撃に 1 を足す。よく出した攻撃ほど重みを下げる
    float m_recentAttackUse[ATTACK_KIND_COUNT] = {};

    //! この戦闘で出した攻撃の数と、攻撃の種類ごとに最後に出したのが何回目だったか。しばらく出していない攻撃を出しやすくするために使う
    int m_startedAttackCount = 0;
    int m_lastStartedAttackNumber[ATTACK_KIND_COUNT] = {};
    float m_rageDamage = 0.0f;           //!< 次に怒るまでに溜まったダメージ。しきい値を超えると一定時間だけ怒る
    float m_rageSeconds = 0.0f;          //!< 怒りの残り時間（秒）。0 より大きい間は怒っている
    float m_introRoarTime = -1.0f;       //!< 登場の咆哮が始まってからの時間（秒）。負の値は咆哮していない
    bool m_playerFallen = false;         //!< プレイヤーを倒した
    bool m_victoryRoarDone = false;      //!< 勝利の咆哮を上げた

    //!@}
    //--------------------------------------------------------------
    //! @name 決着と姿勢のつなぎ
    //--------------------------------------------------------------
    //!@{

    //! プレイヤーが倒れてから吠えるまでの時間（秒）。すぐ吠えると、倒れていくプレイヤーから目が逸れる
    static constexpr float VICTORY_ROAR_DELAY_SECONDS = 0.9f;

    //! 倒れた瞬間に足していた体の傾き。いきなり消すと姿勢が跳ぶため、短い時間で 0 へ戻す
    Combat::EnemyPoseOffset m_deathPoseStart{};

    //! 状態が変わった瞬間の体の傾きの食い違い。changeState で残し、update で短い時間で 0 へ戻す
    //! 傾きは状態ごとの式で決まるため、切り替わりで値が飛ぶ所がある。突進では構えから走りで約 5 度、走りから滑って止まるで約 7 度、体が1フレームで傾き直す
    Combat::EnemyPoseOffset m_poseCarry{};

    static constexpr float POSE_CARRY_SECONDS = 0.08f;    //!< m_poseCarry と m_chestCarry を 0 へ戻す時間（秒）

    //  今の状態の式どおりの傾き (m_poseCarry を足す前) を返す
    Combat::EnemyPoseOffset computePoseOffset() const;

    //!@}
    //--------------------------------------------------------------
    //! @name 被弾と攻撃ごとの状態
    //--------------------------------------------------------------
    //!@{

    int m_rageCount = 0;                 //!< 怒った回数。怒るたびに次のしきい値が上がる
    float m_posture = 0.0f;              //!< 溜まっている怯み値
    float m_flinchYawSign = 1.0f;        //!< 怯んだときに顔を背ける向き。+1 か -1
    int m_flinchCount = 0;               //!< 怯んだ回数。怯むたびに次のしきい値が上がる
    Combat::EnemyCondition m_condition = Combat::EnemyCondition::Healthy;    //!< 弱り具合。体力は減る一方のため、悪くなる向きにだけ変わる
    float m_conditionTime = 0.0f;        //!< 呼吸や足取りの周期に使う時間（秒）。戻すと動きが途切れて見えるため、状態が変わっても 0 へ戻さない
    bool m_passive = false;              //!< 攻撃させず、その場でプレイヤーの方を向かせるだけにする
    bool m_forceAttackKind = false;      //!< 攻撃の種類を m_forcedAttackKind に固定する
    Combat::EnemyAttackKind m_forcedAttackKind = Combat::EnemyAttackKind::Slam;    //!< 固定する攻撃の種類
    int m_spinHalfTurns = 1;             //!< 尾回転の半回転の回数。1 か 2
    bool m_slamCombo = false;            //!< 怒っている間に叩き付けを選んだ。叩き付け以外の攻撃では参照しない
    float m_spinSign = 1.0f;             //!< 尾回転の回る向き。+1 か -1
    float m_spinStartYaw = 0.0f;         //!< 尾回転の回り始めの Y 軸の回転角（ラジアン）
    bool m_spinSignChosen = false;       //!< この溜めで回る向きを決めた
    float m_rangedCooldown = 0.0f;       //!< 離れた相手への攻撃を次に出せるまでの残り時間（秒）
    Combat::EnemyAttackKind m_previousRangedKind = Combat::EnemyAttackKind::Charge;    //!< 直前に出した離れた相手への攻撃。火球と突進を交互に出すために使う
    int m_rangedSelectCounter = 0;       //!< 離れた相手への攻撃で、3回に1回だけ同じ攻撃を続けるための数
    int m_behindDecisionCounter = 0;     //!< 背後の相手へ尾回転で応じるか、向き直るかを交互に決めるための数
    bool m_chargeStunned = false;        //!< 突進が壁で止められてよろめいている。隙を長くし、構えの代わりによろめきの姿勢を出す

    //!@}
};
