#pragma once

#include <cstdint>
#include "gameobject.h"
#include "../system/CombatAttackTable.h"
#include "../system/EnemyAttackPose.h"

class player;

class enemy : public gameobject
{
public:
	// 攻撃前に止まり、攻撃後に長く止まることで、プレイヤーが差し込める隙を作る。
	// Flinchは攻撃を受けて怯んでいる状態。行動が止まり、攻撃の予兆も中断される。
	// Roarは怒りに入る合図の咆哮。攻撃はせず、当たり判定も出ない。
	// Turnは攻撃の前に、その場で足を踏み替えてプレイヤーの方へ向き直っている状態。
	// 大型の敵は一瞬では振り向けない。向き直っている間が側面・背後を殴る機会になる。
	// Deadは倒れた状態(倒れるクリップを再生して動かない)。
	// Standbyはプレイヤーを倒した後に立っている状態(勝利の咆哮の後は何もしない)。
	// 撮影のログは番号で書いているので、項目は必ず末尾へ足す。
	// Threatは攻撃の合間の威嚇。うなって頭を振るだけで攻撃は来ない(大型モンスターの「挑発」。殴る好機)。
	enum class MotionState { Approach, Circle, Windup, Active, Recovery, Retreat, Flinch, Roar, Turn, Dead, Standby, Threat };

	explicit enemy(IScene* scene);

	void update(uint64_t delta) override;
	void draw(uint64_t delta) override;
	void init() override;
	void dispose() override;

	void setTarget(player* target);
	Vector3 getVel() const;
	void setVel(const Vector3& vel);

	MotionState getMotionState() const;
	void resetEncounter();
	const char* getMotionStateName() const;
	bool isInRecovery() const;
	float getStateTime() const;
	// 攻撃(予兆)を始めてからの経過時間。攻撃モーションの再生位置をこの時間から決める。
	// 状態ごとの時間(getStateTime)は判定や隙へ移るたびに0へ戻るので、クリップの再生には使えない。
	float getAttackElapsedSeconds() const;
	SRT getRenderSRT() const;
	void setVisualGroundOffsetY(float offsetY);
	// 尾回転のモーションを途中で抜けたとき(回っている途中で怯む・倒れるなど)のつなぎの間、描く向きを
	// 回り始めの向きから物理の向きへ移す割合(1 = 回り始めの向き、0 = 物理の向き)。
	// つなぎ元の姿勢(回転の途中のクリップの姿勢)には体の向きの回転が入っているので、描く向きを一気に物理の向きへ
	// 変えると二重に回る。つなぎで体の回転が抜けていくのと同じ割合で描く向きを回し、見た目の向きを保つ。
	void setSpinExitYawWeight(float weight) { m_spinExitYawWeight = weight; }
	// いま骨に当てている姿勢が、回っている間・隙の尾回転のクリップか(体の向きの回転がクリップに入っているので、
	// 描く向きは回り始めの向きにする)。GameScene がアニメーションを更新するたびに知らせる。
	void setRenderSpinFromClip(bool fromClip) { m_renderSpinFromClip = fromClip; }

	// 現在選択中の攻撃。戦闘判定(OneVsOneCombat)とHUDが同じものを参照することで、
	// 「見えている予兆」と「実際に来る攻撃」が必ず一致する。
	Combat::EnemyAttackKind getAttackKind() const;
	const Combat::AttackData& getAttackData() const;

	// 攻撃を受けたときに怯み値を溜める。しきい値を超えたら怯み、trueを返す。
	// hitFromPositionは攻撃してきた相手の位置で、顔を背ける向きを決めるのに使う。
	bool addPostureDamage(float amount, const Vector3& hitFromPosition);
	bool isFlinching() const;

	// --- 怒り ---
	// 与えたダメージが一定を超えると怒る。怒っている間は動きが速く、攻撃が続けて来る。
	// 怒りに入った瞬間だけtrueを返す(呼び出し側で咆哮の音と画面の揺れを出し、攻撃を取り消す)。
	bool addRageDamage(float damage);
	// 調整・撮影用。ダメージを与えずに怒らせる(dev_settings.ini の rage_at_start と
	// デバッグ表示のボタンから呼ぶ)。実際に殴って怒らせるには時間がかかるため。
	void forceRage();
	bool isEnraged() const { return m_rageSeconds > 0.0f; }
	bool isRoaring() const { return m_motionState == MotionState::Roar; }
	// 登場演出の咆哮。咆哮の音を鳴らしてからの秒を渡す(負なら咆哮していない)。
	// 登場の間は敵のAIを動かさないので、状態(Roar)ではなく時刻を外から渡して姿勢だけを付ける。
	void setIntroRoarTime(float seconds) { m_introRoarTime = seconds; }
	// デバッグ表示用。次に怒るまでの溜まり具合と、怒りの残り時間。
	// --- 決着 ---
	// 体力が0になった。倒れるクリップの再生へ移り、以後は動かない。
	void beginDeath();
	// プレイヤーを倒した。出している攻撃は最後まで動かし(途中で止めると固まって見える)、
	// 一拍おいて勝利の咆哮を上げ、その後は立っているだけになる。
	// 怒りの咆哮の最中に倒したときは、もう吠えているので吠え直さない。
	void notifyPlayerFallen()
	{
		m_playerFallen = true;
		m_victoryRoarDone = m_motionState == MotionState::Roar;
	}
	float getRageDamage() const { return m_rageDamage; }
	float getRageThreshold() const;
	float getRageSecondsLeft() const { return m_rageSeconds; }
	int getRageCount() const { return m_rageCount; }
	float getPosture() const;
	// 残り体力の割合(0〜1)を受け取り、弱り具合を更新する。
	// 体力ゲージを出さない代わりに、弱り具合で動き・隙・姿勢を変える。
	// 弱り具合が一段悪くなった瞬間はよろめいてtrueを返す(呼び出し側で攻撃を取り消す)。
	bool setHealthRatio(float ratio);
	Combat::EnemyCondition getCondition() const;
	const char* getConditionName() const;
	// 歩きのアニメーションを移動の速さに合わせて遅くするため、シーン側が使う。
	float getMoveSpeedScale() const { return moveSpeedScale(); }

	// 次に怯むまでに必要な怯み値。怯むたびに上がる(怯み耐性)。
	float getFlinchThreshold() const;
	int getFlinchCount() const;

	// 演出で加えている体の傾き・ひねり・高さ。
	// 傾けると足元の最下点が変わるため、接地オフセットを計算する側が必要とする。
	Combat::EnemyPoseOffset getAttackPoseOffset() const;
	// 攻撃ごとに首・あご・尾・前脚を動かす量。攻撃のシルエットを種類ごとに変えるために使う。
	Combat::EnemyTellPose getAttackTellPose() const;

	// --- 尾回転(体ごと半回転して尾で薙ぐ攻撃) ---
	// 回る向きと回転数は、当たり判定・アニメーション・構えが同じものを見る必要があるため公開する。
	// 回転そのものは物理の向き(m_srt.rot.y)を回して作るので、
	// 当たり判定(敵の向きの反対=尾の向き)と見た目は自動で一致する。
	int getSpinHalfTurns() const { return m_spinHalfTurns; }
	float getSpinSign() const { return m_spinSign; }
	// 尾回転のモーションの再生位置(秒。Combat::EnemySpinClipSeconds)。尾回転の溜め・判定・隙の間でなければ負。
	float getTailSpinClipSeconds() const;
	// 回っている間(Active)か。回転中は脚を動かすため、アニメーション側が見る。
	bool isTailSpinning() const;

	// --- 突進 ---
	// 走っている最中(Active)か。走っている間は歩きのクリップを速く回す。
	bool isChargeRunning() const;
	// 走り終えて滑りながら止まっている最中か。脚は走りより遅く動かす。
	bool isChargeSkidding() const;
	// 壁にぶつかってよろめいている最中か。
	bool isChargeStunned() const;
	// 走っている最中に壁で止められたことをシーンから知らせる(壁との衝突はシーン側が解いている)。
	// 走るのをやめ、その場で長くよろめく(大きな隙)。止めたときはtrueを返す。
	bool notifyChargeBlocked();
	// 半回転と半回転の間で止まっている(一拍おいている)最中か。
	// 止まっている間は脚も止める。動かすと、回っていないのに足踏みして見える。
	bool isTailSpinPausing() const;
	// 構えを求めるために渡す、尾回転の状態(回る向き・半回転の回数・判定の長さ)。
	Combat::EnemySpinState getSpinState() const;
	// 回転の進み具合(0→1)。回転中以外は0。
	float getSpinProgress() const;

	// 調整用。敵を攻撃させず、その場でプレイヤーの方を向かせるだけにする(練習用の的)。
	// プレイヤーの攻撃モーションを、敵の攻撃に邪魔されずに見比べるため。
	void setPassive(bool passive) { m_passive = passive; }
	bool isPassive() const { return m_passive; }

	// 調整用。攻撃の種類を固定する(デバッグ表示からのみ使う)。
	// 3種類の構えを見比べるには同じ攻撃を繰り返し出させる必要があるが、
	// 通常の選択は距離と直前の攻撃で変わるため、狙った攻撃が出るまで待つことになる。
	void setForcedAttackKind(const Combat::EnemyAttackKind* kind);

	// 撮影・比較用。構え(EnemyAttackPose)の加算を切る。
	// 構えを入れる前と後を、同じカメラ・同じ攻撃で撮り比べるために使う。
	// 全個体で共通の設定なので静的に持つ。
	static void setAttackPoseEnabled(bool enabled) { s_attackPoseEnabled = enabled; }
	static bool isAttackPoseEnabled() { return s_attackPoseEnabled; }
	// 咆哮・攻撃(叩き付け・噛みつき・薙ぎ払い)の動きがクリップに入っているモデル(Wyvern)では、
	// 手続きで足す全身の傾き・首やあごの構えを出さない(クリップの動きに重なって形が崩れるため)。
	static void setClipDrivenPoses(bool roar, bool attacks)
	{
		s_roarFromClip = roar;
		s_attacksFromClip = attacks;
	}
	// 怯みの動きがクリップにあるモデル(Wyvern の Damage)は、手続きの前後の傾きを足さない。
	static void setFlinchFromClip(bool fromClip) { s_flinchFromClip = fromClip; }
	// 尾回転のモーション(溜め・半回転・一拍・隙、体の向きの回転まで入ったクリップ)があるモデルでは、
	// 手続きの構え(全身の傾き・首や尾の構え)を足さず、描画の向きから回った分を引く(回転はクリップが見せる)。
	static void setTailSpinFromClip(bool fromClip) { s_tailSpinFromClip = fromClip; }
	static bool isTailSpinFromClip() { return s_tailSpinFromClip; }
	// 弱り具合(疲れ・瀕死)をクリップと息づかいで見せるモデル(Wyvern の crawl)は、
	// 全身を丸ごと前へ傾ける手続きの姿勢(EnemyConditionPose)を足さない。
	// 体を1枚の板のように傾けると、地面に着いた足ごと回って尾が床へ沈み、体が浮いていた。
	static void setConditionFromClip(bool fromClip) { s_conditionFromClip = fromClip; }
	// 足で立たせるモデル(Wyvern)は、火球の「反る・突き出す」と突進の「構える・前のめりで走る・反って止まる」を、
	// 全身の傾きではなく胸の上下(背骨)で見せる。
	// 全身を1枚の板のまま傾けると、地面に着いた足ごと回って片側の2本が床から浮いた
	// (火球: 溜めの間ずっと後ろ足が最大7浮き、吐いた後は前足が4浮いていた。実機での指摘「ブレス攻撃のとき浮いてる」。
	//  突進: 前のめりのまま走ると、前足と後ろ足で床に着く高さが約5違い、着く足が替わるたびに体が1フレームで上下した)。
	// 胸を動かした分の前足は、GameScene が脚の IK で地面に残す。
	static void setAttackTiltOnChest(bool onChest) { s_attackTiltOnChest = onChest; }
	// 全身の傾きの代わりに胸を持ち上げる量(胸の上下 EnemyTellPose::chestHeave に足す。正で胸が上がる)。
	float getAttackChestLift() const;
	// 威嚇のクリップがあるモデルだけ威嚇する。
	static void setThreatEnabled(bool enabled) { s_threatEnabled = enabled; }
	// 攻撃ごとに、振った部位が届く距離の内側の端と、それより近い相手から下がって取り直す距離(表の長さ)。
	// 0 なら取り直さない。届く所はモデルのクリップで決まるので、GameScene がモデルの設定から渡す。
	static void setAttackStandDistance(Combat::EnemyAttackKind kind, float minDistance, float standDistance)
	{
		const size_t index = static_cast<size_t>(kind);
		if (index < ATTACK_KIND_COUNT)
		{
			s_attackMinStandDistance[index] = minDistance;
			s_attackStandDistance[index] = standDistance;
		}
	}

	//  怒っている間の叩き付けを、右の前脚の後に左の前脚でも振り下ろす2連にするか
	//! @param  [in] enabled 左の前脚の振り下ろしをモデルで見せられる場合だけ true。既定は false
	static void setSlamComboEnabled(bool enabled) { s_slamComboEnabled = enabled; }

	//  いまの叩き付けが2連か。攻撃を選んだときに決め、その攻撃が終わるまで変えない
	bool isSlamCombo() const { return m_slamCombo && m_attackKind == Combat::EnemyAttackKind::Slam; }

	// 威嚇の長さ。クリップ(Scream2 3.5秒)はこの長さに合わせて少し速く流す。
	static constexpr float THREAT_SECONDS = 2.8f;

private:
	static inline bool s_attackPoseEnabled = true;
	static inline bool s_roarFromClip = false;
	static inline bool s_attacksFromClip = false;
	static inline bool s_flinchFromClip = false;
	static inline bool s_tailSpinFromClip = false;
	static inline bool s_conditionFromClip = false;
	static inline bool s_threatEnabled = false;
	static inline bool s_attackTiltOnChest = false;
	static inline bool s_slamComboEnabled = false;    //!< setSlamComboEnabled で渡された値。全個体で共通
	static constexpr size_t ATTACK_KIND_COUNT = 6; ///< Combat::EnemyAttackKind の数
	static inline float s_attackMinStandDistance[ATTACK_KIND_COUNT] = {};
	static inline float s_attackStandDistance[ATTACK_KIND_COUNT] = {};
	// 胸へ移す攻撃か(火球と突進。壁にぶつかったよろめきは除く)。
	bool attackTiltGoesToChest() const;
	// 今の状態の式どおりの胸の上下(m_chestCarry を足す前)。
	float computeChestLift() const;
	// 状態が変わった瞬間の胸の上下の食い違い(m_poseCarry と同じく短く0へ戻す)。
	float m_chestCarry = 0.0f;
	// before(切り替わる直前の傾き)と今の状態の傾きの差を m_poseCarry / m_chestCarry に控える。
	void carryPoseFrom(const Combat::EnemyPoseOffset& before, float chestBefore);
	// 威嚇を出す間隔を数える(隙が明けた回数)。
	int m_threatCounter = 0;
	// 隙が明けたときに威嚇するか(3回に1回。怒っている間・背を向けているときはしない)。
	bool shouldThreatenAfterRecovery(const Vector3& targetPosition);
	// クリップで動きを見せている攻撃・咆哮の最中か(上の設定と今の状態から)。
	bool isRoarFromClip() const;
	bool isAttackFromClip() const;

	void changeState(MotionState nextState);
	// 選んだ攻撃の予兆(溜め)へ入る。尾回転なら、この時点で回る向きも決める。
	// 溜めの最初のコマから、回る向きに合ったモーション(左回り・右回り)を描くため
	// (次の更新で決めていたときは、最初のコマだけ前回の向きのモーションが選ばれ、歩きからのつなぎが途切れて姿勢が飛んだ)。
	void enterWindup(const Vector3& targetPosition);
	// 描画用の構え(EnemyAttackPose.h)へ渡すため、AIの状態を攻撃の段階へ変換する。
	Combat::EnemyAttackPhase currentAttackPhase() const;
	// playerBehind=true なら、近接の候補から尾回転を選ぶ(背後の相手へ向き直らずに応じる)。
	void selectNextAttack(float distance, bool playerBehind = false);
	// 攻撃すると決めたときに呼ぶ。正面がプレイヤーへ向いていれば攻撃を選んで予兆へ入り、
	// 向いていなければ、まずその場で向き直る(Turn)。背後の相手には尾回転で応じることもある。
	void requestAttack(float distance, const Vector3& targetPosition);
	// 選んだ攻撃を始める。届く距離より近い相手(懐)なら、予兆の前に下がって間合いを取り直す。
	void beginChosenAttack(float distance, const Vector3& targetPosition);
	// 離れた相手への攻撃を続けて出せる状態か(一度出したら少し間を空ける)。
	bool canUseRangedAttack() const;
	// 予兆の間、どれだけの速さでプレイヤーの方へ向き直るか。
	// 火球と突進は予兆の終わり際に向き直りを止める(狙いを決める)ので0を返す。
	float windupTurnRate() const;
	float distanceToTarget(const Vector3& targetPosition) const;
	float angleToTarget(const Vector3& targetPosition) const;
	// 目標の向きへ回る。turnRate は差の何割を1秒で詰めるか(近いほどゆっくり)、
	// maxTurnSpeed は回る速さの上限(ラジアン/秒)。大型の敵は一瞬では振り向けない。
	void turnTowardYaw(float targetYaw, float deltaSec, float turnRate, float maxTurnSpeed);
	void faceTarget(const Vector3& targetPosition, float deltaSec, float turnRate, float maxTurnSpeed);
	// 正面とプレイヤーへの向きの差(0〜π)。
	float facingErrorTo(const Vector3& targetPosition) const;
	void moveInFacingDirection(float distance);
	// 歩く速さ(m_locomotionSpeed)を目標の速さへ加速・減速で寄せ、その速さで正面へ動く。
	// 以前は状態ごとに速さを決め打ちしていたので、0と最高速が1フレームで切り替わり、
	// 「急に止まって急に動き出す」機械のような動きになっていた(審査会の指摘)。
	void driveLocomotion(float targetSpeed, float deltaSec, float accel, float decel);
	// 尾回転の溜めに入ったときに回る向きを決める。溜めの捻り(回る向きと逆へ捻る)が回る向きの手がかりになるので、
	// 溜めの終わりではなく始めに決める(終わりに決めていたときは、捻りと逆へ回ることがあった)。
	void chooseTailSpinSign(const Vector3& targetPosition);
	// 尾回転に入る瞬間に、基準の向きを決める。
	void beginTailSpin(const Vector3& targetPosition);

	static constexpr float PREFERRED_DISTANCE = 26.0f;
	static constexpr float ATTACK_DISTANCE = 32.0f;
	static constexpr float RETREAT_DISTANCE = 38.0f;
	static constexpr float APPROACH_SPEED = 84.0f;
	// 周回は横歩き(プレイヤーを向いたまま真横へ滑る)をやめ、前へ歩きながら弧を描く。
	// 回る速さの上限(CIRCLE_TURN_SPEED)と合わせて、半径 = 速さ / 回る速さ ≒ 29 の弧になる。
	// 以前の56のままだと弧が大きく(約37)、攻撃を決める距離(32)へ入りにくい。
	static constexpr float CIRCLE_SPEED = 44.0f;
	// 止まった状態から周回の歩きへ入るとき、動き出すまで待つ時間と、全力になるまでの時間(秒)。
	// 待つ時間は、描画が直前の姿勢から歩きへつなぐ時間(GameScene の ENEMY_CLIP_SWITCH_BLEND_SECONDS 0.3秒)の大半。
	static constexpr float CIRCLE_START_DELAY = 0.20f;
	static constexpr float CIRCLE_START_RAMP = 0.50f;
	static constexpr float RETREAT_SPEED = 98.0f;
	// 回る速さの上限(ラジアン/秒)。以前は差の割合で回すだけで上限が無く、
	// 真後ろへ回り込まれても1秒足らずで向き直っていた(毎秒1000度以上)。
	// モンスターハンターの大型モンスターのように、大きく回り込まれたら向き直るのに時間がかかるようにする。
	// どれも移動の速さの倍率(怒り・弱り具合)を掛けて使う。
	static constexpr float APPROACH_TURN_SPEED = 1.75f;      // 約100度/秒
	static constexpr float CIRCLE_TURN_SPEED = 1.50f;        // 約86度/秒
	static constexpr float TURN_IN_PLACE_SPEED = 2.00f;      // 約115度/秒。止まって向き直るときは歩きながらより速い
	static constexpr float WINDUP_TURN_SPEED = 1.40f;        // 約80度/秒。予兆の間の追いかけ
	// 攻撃へ入ってよい正面のずれ(約35度)。これより外れていたら、まずその場で向き直る。
	// 向き直らずに攻撃すると、横にいる相手へ噛みつきが空振りする(当たり判定は正面寄りだけ)。
	static constexpr float ATTACK_ALIGN_ANGLE = 0.61f;
	// 背後にいるとみなす角度(約100度)。背後の相手へは、向き直らずに尾回転で応じることがある。
	static constexpr float BEHIND_ANGLE = 1.75f;
	// 向き直りがこれだけかかったら諦めて周回へ戻る(プレイヤーが回り続けて追いつけないとき)。
	static constexpr float TURN_TIMEOUT_SECONDS = 2.2f;
	// 攻撃の時間は system/CombatAttackTable.h が定義元。
	// 攻撃の種類ごとに長さが変わるため、固定値ではなく
	// 選択中の攻撃データ(m_attackKind)から都度取得する。
	// 戦闘判定(OneVsOneCombat)も同じデータを参照するため、
	// 見た目の予備動作と実際の攻撃判定が必ず一致する。
	float windupSeconds() const;
	float activeSeconds() const;
	// 弱っているほど長くなる(敵AIの側だけ)。
	float recoverySeconds() const;
	// 移動の速さの倍率。弱っているほど遅い。攻撃の踏み込みには掛けない
	// (掛けると攻撃の届く距離と見た目が食い違う)。
	float moveSpeedScale() const;
	// 加速して下がるので、以前(0.22秒・最初から最高速)と同じくらい下がれるよう少し長くした。
	static constexpr float RETREAT_SECONDS = 0.30f;
	// 歩く速さの加速・減速(表の長さ/秒/秒)。大型の体は重いので、出だしはじわっと、止まるのも数歩かかる。
	//   加速 230: 止まった状態から近づく速さ(84)まで約0.37秒
	//   減速 330: 近づく速さから止まるまで約0.25秒
	// 予兆・向き直りに入るときは早めに止める(滑りながら攻撃すると、届く距離が予兆とずれる)。
	static constexpr float LOCOMOTION_ACCEL = 230.0f;
	static constexpr float LOCOMOTION_DECEL = 330.0f;
	static constexpr float LOCOMOTION_STOP_DECEL = 560.0f;
	// 後退は飛びのく動きなので、ほかより強く蹴り出す。
	static constexpr float RETREAT_ACCEL = 700.0f;
	// 攻撃する・向き直ると決めたら、まず歩きながら止まる(歩く脚のまま減速するので足は滑らない)。
	// 止まりきってから予兆へ入る。以前は予兆に入った瞬間に止めていたので「ピタッ」と止まって見えた。
	// 周回の速さ(44)から約0.2秒・約5進んで止まる。
	static constexpr float BRAKE_DECEL = 200.0f;
	static constexpr float BRAKE_DONE_SPEED = 3.0f;
	bool m_brakingForAttack = false;
	// 懐の相手から下がって間合いを取り直している最中の、目指す距離(表の長さ)。0 なら普通の後退。
	// 止まりきったら、選んであった攻撃の予兆へ入る。
	float m_spacingDistance = 0.0f;
	bool m_spacingBraking = false;
	// 間合いを取り直す後ろ歩きの速さ。普通の後退(飛びのく 98)より遅く、数歩で下がる。
	static constexpr float SPACING_SPEED = 60.0f;
	// これだけ下がっても届く距離まで離れられなければ(壁際・プレイヤーが付いてくる)、その場で振る。
	static constexpr float SPACING_MAX_SECONDS = 0.9f;
	static constexpr float MIN_CIRCLE_SECONDS = 0.55f;
	static constexpr float MAX_CIRCLE_SECONDS = 1.40f;
	static constexpr float MAX_DELTA_SECONDS = 0.1f;
	// 離れた相手への攻撃を出してから、次に出せるまでの時間。
	// 間を空けないと、突進で離れる → また遠いので突進、を繰り返して近づいてこなくなる。
	static constexpr float RANGED_ATTACK_INTERVAL_SECONDS = 3.2f;

	Vector3 m_move{0, 0, 0};
	// いま歩いている速さ(正面へ正、後ろへ負。表の長さ/秒)。状態が変わっても途切れさせない。
	float m_locomotionSpeed = 0.0f;
	Vector3 m_destrot{0, 0, 0};
	player* m_target{nullptr};
	MotionState m_motionState = MotionState::Approach;
	float m_stateTime = 0.0f;
	// 予兆・判定・隙をまたいで数える、攻撃を始めてからの時間。
	float m_attackElapsed = 0.0f;
	float m_circleDirection = 1.0f;
	// 止まった状態から周回へ入ったか(changeState で決める)。歩き出しをゆっくりにする。
	bool m_circleFromStill = false;
	float m_visualGroundOffsetY = 0.0f;
	float m_spinExitYawWeight = 0.0f;
	bool m_renderSpinFromClip = false;
	Combat::EnemyAttackKind m_attackKind = Combat::EnemyAttackKind::Slam;
	// 同じ攻撃が続けて出ると読み合いにならないため、直前に使った攻撃を覚えておく。
	Combat::EnemyAttackKind m_previousAttackKind = Combat::EnemyAttackKind::Slam;
	int m_attackSelectCounter = 0;
	// 溜まっている怯み値と、怯んだときに顔を背ける向き。
	// 怒り。与えられたダメージを溜め、しきい値を超えると一定時間だけ怒る。
	float m_rageDamage = 0.0f;
	float m_rageSeconds = 0.0f;
	float m_introRoarTime = -1.0f;
	bool m_playerFallen = false;
	bool m_victoryRoarDone = false;
	// プレイヤーが倒れてから吠えるまでの間。すぐ吠えると、倒れていくプレイヤーから目が逸れる。
	static constexpr float VICTORY_ROAR_DELAY_SECONDS = 0.9f;
	// 倒れた瞬間に足していた体の傾き。短く0へ戻す(いきなり消すと姿勢が跳ぶ)。
	Combat::EnemyPoseOffset m_deathPoseStart{};
	// 状態が変わった瞬間の体の傾きの食い違い。短く0へ戻す(changeState で控え、update で減らす)。
	// 傾きは状態ごとの式で決まるので、切り替わりで値が飛ぶ所がある。突進では構え→走りで約5度、
	// 走り→滑って止まるで約7度、体が1フレームで傾き直し、後ろ足が7ほど跳ね上がっていた。
	Combat::EnemyPoseOffset m_poseCarry{};
	static constexpr float POSE_CARRY_SECONDS = 0.08f;
	// 今の状態の式どおりの傾き(m_poseCarry を足す前)。
	Combat::EnemyPoseOffset computePoseOffset() const;
	int m_rageCount = 0;
	float m_posture = 0.0f;
	float m_flinchYawSign = 1.0f;
	int m_flinchCount = 0;
	Combat::EnemyCondition m_condition = Combat::EnemyCondition::Healthy;
	// 呼吸や足取りの周期に使う。状態が変わっても0へ戻さない(戻すと動きが途切れて見える)。
	float m_conditionTime = 0.0f;
	bool m_passive = false;
	bool m_forceAttackKind = false;
	Combat::EnemyAttackKind m_forcedAttackKind = Combat::EnemyAttackKind::Slam;
	// 尾回転。半回転の回数(1か2)、回る向き(+1/-1)、回り始めたときの向き。
	int m_spinHalfTurns = 1;
	bool m_slamCombo = false;    //!< 怒っている間に叩き付けを選んだときに true。叩き付け以外の攻撃では見ない
	float m_spinSign = 1.0f;
	float m_spinStartYaw = 0.0f;
	bool m_spinSignChosen = false; ///< この溜めで回る向きを決めたか
	// 離れた相手への攻撃。次に出せるまでの残り時間と、直前に出した種類(交互に出すため)。
	float m_rangedCooldown = 0.0f;
	Combat::EnemyAttackKind m_previousRangedKind = Combat::EnemyAttackKind::Charge;
	int m_rangedSelectCounter = 0;
	// 背後の相手へ尾回転で応じるか、向き直るかを交互に決めるための数。
	int m_behindDecisionCounter = 0;
	// 突進が壁で止められ、よろめいている。隙を長くし、構えの代わりによろめきの姿勢を出す。
	bool m_chargeStunned = false;
};
