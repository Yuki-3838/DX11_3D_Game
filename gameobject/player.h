//----------------------------------------------------------------------------
//! @file  player.h
//! @brief プレイヤーが操作する騎士の移動・回避・吹き飛ばし・向きを進めるクラス
//----------------------------------------------------------------------------
#pragma once

#include    <cstdint>
#include    "gameobject.h"
#include    "../system/IScene.h"
#include    "../system/commontypes.h"

//============================================================================
//! プレイヤーが操作する騎士の移動・回避・吹き飛ばし・向きを進めるクラス
//! @detail 位置と向きの更新だけを行い、モデルの描画は getRenderSRT の値を使って呼び出し側で行います。
//!         長さの単位はゲーム内の単位で、騎士の身長は約18単位です。
//============================================================================
class player : public gameobject {
public:
    //--------------------------------------------------------------
    //! @name 操作の調整値
    //--------------------------------------------------------------
    //!@{

    //! ふだんの移動の速さ (単位/秒)。歩きと走りの間の小走りで、足の運びは歩きと走りのクリップを混ぜて作る
    //! 審査会で「動きがもっさりしている」と指摘されたため、歩きの速さ (20) から上げた
    inline static float VALUE_MOVE_MODEL = 32.0f;

    //! ダッシュの速さの、ふだんの移動の速さに対する倍率。ダッシュは52単位/秒になり、走りクリップを1倍速で再生したときの速さ (約39) の約1.3倍
    inline static float RUN_SPEED_MULTIPLIER = 1.625f;

    //! 足の運びを歩きクリップだけで作る速さ (単位/秒)。歩きクリップを1倍速で再生したときの速さ (約14) の約1.4倍
    //! これより速いと走りクリップを混ぜ始める。移動の速さと分けて持ち、移動を速くしても歩きクリップを高い倍速で回さないようにする
    inline static float LOCOMOTION_WALK_GAIT_SPEED = 20.0f;

    //! 足の運びを走りクリップだけで作る速さ (単位/秒)。走りクリップを1倍速で再生したときの速さ (約39) の約1.15倍
    inline static float LOCOMOTION_RUN_GAIT_SPEED = 45.0f;

    //! 動き出しの加速度 (単位/秒^2)。ふだんの速さまで約0.15秒、ダッシュの速さまで約0.24秒で上がる
    //! 押した瞬間に最高速にすると、実際に進んだ距離で進める足の運びが体に追いつかず、小刻みに押したときに足が地面を滑るため、加速の時間を設ける
    inline static float MOVE_ACCELERATION = 220.0f;

    //! 止まるときの減速度 (単位/秒^2)。ふだんの速さから約0.16秒で止まる
    inline static float MOVE_DECELERATION = 200.0f;

    //! 左右の矢印キーを押している間、1回の更新ごとに振り向きの目標を現在の向きからずらす角度 (ラジアン)
    inline static float VALUE_ROTATE_MODEL = PI * 0.002f;

    //! 振り向きで、60 Hz の1フレームあたりに縮める目標の向きとの角度差の割合。経過時間に対する指数補間の基準
    inline static float RATE_ROTATE_MODEL = 0.4f;

    //! 移動の減衰割合。どこからも参照されていない
    inline static float RATE_MOVE_MODEL = 0.2f;

    //!@}

public:
    //--------------------------------------------------------------
    //! 動作の状態。アニメーションの選択と画面表示に使う
    //--------------------------------------------------------------
    enum class MotionState
    {
        Idle,
        Walk,
        Run,
        Dodge,        //!< 前転による回避
        Jump,
        Knockback,    //!< 敵の攻撃を受けて吹き飛ばされている
    };

    //--------------------------------------------------------------
    //! @name 初期化
    //--------------------------------------------------------------
    //!@{

    //! @param [in] scene 所属するシーン。所有権は持たない
    explicit player(IScene* scene);

    //!@}
    //--------------------------------------------------------------
    //! @name gameobject の継承関数
    //--------------------------------------------------------------
    //!@{

    //  カメラの向きの代わりに今の体の向きを基準にして、1フレーム分の状態を進める
    //! @param [in] delta 前のフレームからの経過時間 (マイクロ秒)
    void update(uint64_t delta) override;

    //  移動を止めず、ダッシュと回避の入力なしで、1フレーム分の状態を進める
    //! @param [in] delta     前のフレームからの経過時間 (マイクロ秒)
    //! @param [in] cameraYaw カメラの水平の向き (ラジアン)。移動の入力の向きの基準
    void update(uint64_t delta, float cameraYaw);

    //  ダッシュと回避の入力なしで、1フレーム分の状態を進める
    //! @param [in] delta          前のフレームからの経過時間 (マイクロ秒)
    //! @param [in] cameraYaw      カメラの水平の向き (ラジアン)。移動の入力の向きの基準
    //! @param [in] movementLocked true のとき移動の入力と振り向きを止める。攻撃中に使う
    void update(uint64_t delta, float cameraYaw, bool movementLocked);

    //  入力と経過時間から、移動・回避・吹き飛ばし・振り向きを1フレーム分進める
    //! @param  [in] delta          前のフレームからの経過時間 (マイクロ秒)。0.1秒を上限に切り詰める
    //! @param  [in] cameraYaw      カメラの水平の向き (ラジアン)。移動の入力の向きの基準
    //! @param  [in] movementLocked true のとき移動の入力と振り向きを止める。攻撃中に使う
    //! @param  [in] sprinting      ダッシュの入力が押されている
    //! @param  [in] dodgeTriggered このフレームで回避の入力が押された
    //! @detail 吹き飛ばしの最中と回避の最中は、それぞれの移動だけを行い、入力による移動と振り向きはしません。
    void update(uint64_t delta, float cameraYaw, bool movementLocked, bool sprinting, bool dodgeTriggered);

    //  何も描かない。モデルは getRenderSRT の値を使って呼び出し側で描く
    //! @param [in] delta (未使用) gameobject の取り決めに合わせて受け取る経過時間
    void draw(uint64_t delta) override;

    //  位置・拡大・回転と動作の状態を初期値に戻す
    void init() override;

    //  解放するリソースを持たないため、何もしない
    void dispose() override;

    //!@}
    //--------------------------------------------------------------
    //! @name 位置と描画の姿勢
    //--------------------------------------------------------------
    //!@{

    //  直前の update で位置へ足した1フレーム分の移動量を返す
    Vector3 getVel() const;

    //  ゲーム内の位置 (ワールド座標) を返す。描画だけに加える高さの補正は含まない
    Vector3 getPos() const;

    //  描画に使う拡大・回転・平行移動を返す。高さの補正と、吹き飛ばし中の上体の反りを加える
    SRT getRenderSRT() const;

    //  描画だけに加える高さの補正を設定する
    //! @param [in] offsetY 読み込んだモデルの原点が足元にない場合の、Y 方向の補正値
    void setVisualGroundOffsetY(float offsetY);

    //!@}
    //--------------------------------------------------------------
    //! @name 動作の状態の取得
    //--------------------------------------------------------------
    //!@{

    MotionState getMotionState() const;

    //  画面表示用に、現在の動作の状態の日本語名を返す
    const char* getMotionStateName() const;

    //  歩きか走りの状態で経過した秒数を返す。待機になると0に戻る
    float getMotionTime() const;

    //  回避の最中かを返す
    //! @retval true  回避の最中
    //! @retval false 回避していない
    bool isDodging() const;

    //  回避の最中なら true を返す。回避の中で無敵になるフレームの範囲は、この関数では区別しない
    bool isInvincible() const;

    //  前の回避から決まった間隔が過ぎ、次の回避を始められるかを返す
    //! @detail 間隔は PLAYER_DODGE_INTERVAL_SECONDS で、続けて2回回避した後だけ PLAYER_DODGE_CHAIN_INTERVAL_SECONDS に延びます。
    //! @retval true  始められる
    //! @retval false まだ始められない
    bool isDodgeReady() const;

    //  回避を始めてからの経過時間を、60 Hz のフレーム数に換算して返す
    int getDodgeFrame() const;

    //  前転の進み具合 (0〜1) を返す。回避していないときは0
    float getDodgeProgress() const;

    //  移動の入力 (キー、スティック、開発用の自動移動) があれば true を返す
    bool hasMoveInput() const
    {
        float forward = 0.0f;
        float right = 0.0f;
        readMoveInput(forward, right);
        return forward != 0.0f || right != 0.0f;
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 開発用の操作
    //--------------------------------------------------------------
    //!@{

    //  キー入力の代わりに移動させる。撮影での確認に使う
    //! @param [in] forward 前後の入力 (-1〜1)。0 のときはキー入力を使う
    //! @param [in] right   左右の入力 (-1〜1)。0 のときはキー入力を使う
    void setDebugForcedMove(float forward, float right)
    {
        m_debugForcedForward = forward;
        m_debugForcedRight = right;
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 外部からの動作の指示
    //--------------------------------------------------------------
    //!@{

    //  移動・回避・ジャンプ・吹き飛ばしの状態を初期値に戻す。位置と向きは変えない
    void resetMotion();

    //  敵の攻撃を受けたときに吹き飛ばす。飛ばされている間は操作を受け付けず、回避の最中でも回避を打ち切る
    //! @param [in] direction 飛ばされる向き。水平の成分だけを使い、長さは問わない
    //! @param [in] speed     出だしの速さ (単位/秒)。残り時間の割合の2乗に比例して減速する
    //! @param [in] seconds   飛ばされている時間 (秒)
    void applyKnockback(const Vector3& direction, float speed, float seconds);

    //  吹き飛ばされている最中かを返す
    //! @retval true  吹き飛ばされている最中
    //! @retval false 吹き飛ばされていない
    bool isKnockedBack() const;

    //  ロックオンの状態を設定する
    //! @param  [in] enabled        ロックオンしている
    //! @param  [in] targetPosition ロックオンしている敵のワールド座標。enabled が false のときは使わない
    //! @detail ロックオン中は敵を向いたまま移動します (フロム・ソフトウェアの作品のロックオン移動と同じ)。
    //!         向きを移動方向へ回さないため、横や後ろへ動くと横歩き・後ろ歩きのクリップが混ざります。
    //!         ダッシュ中は向きの固定を外し、走る方向を向きます (エルデンリングと同じ)。
    void setLockOnTarget(bool enabled, const Vector3& targetPosition);

    //  攻撃の踏み込み (ルートモーション) を、次の update で位置へ足す移動量として積み上げる
    //! @param  [in] worldDelta ワールド座標での移動量。Y 成分は使わない
    //! @detail update の中で足すのは、更新前後の位置の差で行う壁との衝突補正の対象に含めるためです。
    void applyRootMotion(const Vector3& worldDelta);

    //  攻撃 (コンボの各段) の出だしに、入力している方向へ振り向きの目標を向ける
    //! @param  [in] cameraYaw      カメラの水平の向き (ラジアン)。入力の向きの基準
    //! @param  [in] lockedOn       ロックオンしている
    //! @param  [in] targetPosition ロックオンしている敵のワールド座標
    //! @detail 入力が無くロックオン中なら敵の方を向けます。どちらでもなければ向きを変えません。
    void aimAttack(float cameraYaw, bool lockedOn, const Vector3& targetPosition);

    //  getVel で返す移動量を上書きする。衝突で止めたときに呼び出し側で0にする
    //! @param [in] vel 1フレーム分の移動量
    void setVel(const Vector3& vel);

    //!@}
    //--------------------------------------------------------------
    //! @name 入力の読み取り
    //--------------------------------------------------------------
    //!@{

private:
    //  移動の入力 (前・右) を読む。キーボードとゲームパッドの両方をまとめ、開発用の自動移動の値で置き換える
    //! @param [out] forward 前後の入力 (-1〜1)
    //! @param [out] right   左右の入力 (-1〜1)
    void readMoveInput(float& forward, float& right) const;

    //!@}
    //--------------------------------------------------------------
    //! @name 移動と向きの状態
    //--------------------------------------------------------------
    //!@{

    Vector3 m_move{0,0,0};              //!< 直前の update の移動量

    //! 入力による移動の今の速さ (単位/秒)。入力を離すと減速しながら0に近づく
    float m_moveSpeed = 0.0f;

    //! 入力による移動の向き (水平・長さ1)。入力を離しても向きを保ち、減速の間もこの向きへ進む
    Vector3 m_moveDirection{0, 0, 0};

    Vector3 m_destrot{0,0,0};           //!< 振り向きの目標。y だけを使う

    //!@}
    //--------------------------------------------------------------
    //! @name 動作の状態
    //--------------------------------------------------------------
    //!@{

    MotionState m_motionState = MotionState::Idle;
    float m_motionTime = 0.0f;          //!< 歩きか走りで経過した秒数
    float m_jumpVelocity = 0.0f;        //!< 上向きの速さ (単位/秒)
    bool m_jumpWasPressed = false;      //!< 読み出す処理がない値
    bool m_isJumping = false;
    bool m_isDodging = false;

    //!@}
    //--------------------------------------------------------------
    //! @name 開発用の自動移動
    //--------------------------------------------------------------
    //!@{

    float m_debugForcedForward = 0.0f;  //!< 前後の入力。0 はキー入力を使う
    float m_debugForcedRight = 0.0f;    //!< 左右の入力。0 はキー入力を使う

    //!@}
    //--------------------------------------------------------------
    //! @name 回避の状態
    //--------------------------------------------------------------
    //!@{

    float m_dodgeTime = 0.0f;           //!< 回避を始めてからの秒数
    float m_dodgeIntervalLeft = 0.0f;   //!< 次の回避を始められるまでの残りの秒数
    float m_dodgeChainLeft = 0.0f;      //!< 次の回避を、続けた2回目として数える残りの秒数
    Vector3 m_dodgeDirection{0, 0, 0};  //!< 転がる向き (水平・長さ1)

    //!@}
    //--------------------------------------------------------------
    //! @name 攻撃の踏み込み
    //--------------------------------------------------------------
    //!@{

    //! 次の update で位置へ足す攻撃の踏み込み (ワールド座標)。Y 成分は0
    Vector3 m_pendingRootMotion{0, 0, 0};

    //!@}
    //--------------------------------------------------------------
    //! @name ロックオンの状態
    //--------------------------------------------------------------
    //!@{

    bool m_lockOnEnabled = false;

    //! ロックオンしている敵のワールド座標。m_lockOnEnabled が false のときは使わない
    Vector3 m_lockOnTargetPosition{0, 0, 0};

    //!@}
    //--------------------------------------------------------------
    //! @name 吹き飛ばしの状態
    //--------------------------------------------------------------
    //!@{

    bool m_isKnockedBack = false;
    float m_knockbackTime = 0.0f;       //!< 飛ばされ始めてからの秒数
    float m_knockbackSeconds = 0.0f;    //!< 飛ばされている時間 (秒)
    float m_knockbackSpeed = 0.0f;      //!< 出だしの速さ (単位/秒)

    //! 飛ばされる向き (水平・長さ1)
    Vector3 m_knockbackDirection{0, 0, 0};

    //!@}
    //--------------------------------------------------------------
    //! @name 描画の補正
    //--------------------------------------------------------------
    //!@{

    //! 読み込んだモデルの原点が足元にない場合に、描画だけへ加える Y 方向の補正値
    //! ゲーム内の移動とジャンプの計算には m_srt をそのまま使う
    float m_visualGroundOffsetY = 0.0f;

    //!@}
};
