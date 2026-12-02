//----------------------------------------------------------------------------
//! @file   ThirdPersonCamera.h
//! @brief  プレイヤーを追う三人称の戦闘カメラと、視点操作の入力の構造体
//! @detail フロム・ソフトウェアの作品 (Dark Souls / Elden Ring) の戦闘カメラを参考にしています。
//----------------------------------------------------------------------------
#pragma once

#include "camera.h"

//--------------------------------------------------------------
//! 視点操作の入力。呼び出し側でマウスとゲームパッドから作って渡す
//! @detail マウスの閉じ込めやデバッグ表示との入力の取り合いはシーン側で扱うため、カメラのクラスでは入力の機器を直接読みません。
//!         マウスは動かした量が回る量に、スティックは倒した量が回る速さになるため、両者を別のメンバーで渡します。
//--------------------------------------------------------------
struct CameraLookInput
{
    float deltaX = 0.0f;   //!< マウスの横の移動量 (カウント。右が正)
    float deltaY = 0.0f;   //!< マウスの縦の移動量 (カウント。下が正)

    //! マウスの視点操作を受け付けているか。カーソルを出している間は false
    bool active = false;

    float stickX = 0.0f;   //!< 右スティックの横 (-1〜1。右が正)
    float stickY = 0.0f;   //!< 右スティックの縦 (-1〜1。上が正)
};

//============================================================================
//! プレイヤーを追う三人称の戦闘カメラ
//! @detail マウスを動かすだけで視点が回り、視点を触らずに横へ走るとカメラがゆっくり背後へ回り込みます (自動追従)。
//!         カメラは位置ではなく向き (Yaw)・高さ (Pitch)・距離を補間して動かします。位置を直線で補間すると、キャラクターの周りを回るときに内側を通り、一瞬寄って見えるためです。
//!         ロックオン中は向きの変化に速さの上限を設けて、敵が真横を横切ってもカメラが急に振られないようにし、敵の頭の高さに合わせて見上げます。
//============================================================================
class ThirdPersonCamera
{
public:
    //--------------------------------------------------------------
    //! @name 初期化
    //--------------------------------------------------------------
    //!@{

    //  カメラを作り、原点のプレイヤーの背後へ置く
    void Init();

    //!@}
    //--------------------------------------------------------------
    //! @name 毎フレームの更新と描画
    //--------------------------------------------------------------
    //!@{

    //  ロックオンしていないときの更新。視点操作・背後への向き直し・自動追従を反映する
    //! @param [in] playerPosition プレイヤーの足元のワールド座標
    //! @param [in] playerVelocity プレイヤーの移動速度 (ワールド単位/秒)。自動追従に使う
    //! @param [in] look           視点操作の入力
    //! @param [in] deltaSeconds   前のフレームからの経過時間 (秒)
    void Update(
        const Vector3& playerPosition,
        const Vector3& playerVelocity,
        const CameraLookInput& look,
        float deltaSeconds);

    //  ロックオン中の更新。カメラをプレイヤーの敵と反対側へ置き、敵の方へ注視点を寄せる
    //! @param [in] playerPosition プレイヤーの足元のワールド座標
    //! @param [in] targetPosition 敵の足元のワールド座標
    //! @param [in] targetHeight   敵の高さ (ワールド単位)。注視する高さと見上げる角度に使う
    //! @param [in] deltaSeconds   前のフレームからの経過時間 (秒)
    void UpdateLockOn(
        const Vector3& playerPosition,
        const Vector3& targetPosition,
        float targetHeight,
        float deltaSeconds);

    //  ビュー行列とプロジェクション行列を描画へ設定する
    void Draw();

    //!@}
    //--------------------------------------------------------------
    //! @name 外部からの指示
    //--------------------------------------------------------------
    //!@{

    //  補間を使わずに、プレイヤーの背後の既定の構図へすぐ置き直す。揺れと視点操作の途中の状態も捨てる
    //! @param [in] playerPosition プレイヤーの足元のワールド座標
    //! @param [in] playerYaw      プレイヤーの向き (ラジアン)
    void Reset(const Vector3& playerPosition, float playerYaw = 0.0f);

    //  登場演出の今のカメラを始点として保持し、戦闘用の背後のカメラへ短い時間で移る
    //! @param [in] playerPosition プレイヤーの足元のワールド座標
    //! @param [in] playerYaw      プレイヤーの向き (ラジアン)
    void BeginBattleTransition(const Vector3& playerPosition, float playerYaw);

    //  カメラをプレイヤーの背後へ回す。ロックオンできる敵がいないときにロックオンの入力を押した場合に使う
    //! @param  [in] playerYaw プレイヤーの向き (ラジアン)
    //! @detail フロム・ソフトウェアの作品で、ロックオンの対象がいないときにロックオンの入力を押すと、カメラが正面へ向き直るのと同じ動作です。
    //!         視点を操作すると中断します。
    void RequestRecenter(float playerYaw);

    //  命中の手応えとして、カメラを短く揺らす
    //! @param  [in] strength 揺れ幅 (ワールド単位)
    //! @param  [in] duration 揺れが収まるまでの時間 (秒)
    //! @detail すでに揺れている場合は強い方を使います。連続で命中したときに揺れが累積して、画面が見えなくなるのを防ぐためです。
    void TriggerShake(float strength, float duration);

    //!@}
    //--------------------------------------------------------------
    //! @name 取得
    //--------------------------------------------------------------
    //!@{

    //  カメラの水平な向き (ラジアン) を返す。プレイヤーの移動 (WASD) はこの向きを基準にする
    float GetYaw() const { return m_cameraYaw; }

    float GetPitch() const { return m_pitch; }
    float GetLookDistance() const { return m_lookDistance; }

    //  今のモード (通常・ロックオン) でカメラを置きたい距離を返す。壁の衝突判定に使う
    float GetDesiredDistance() const { return m_desiredDistance; }

    float GetTargetHeight() const { return m_targetHeight; }
    float GetMouseSensitivity() const { return m_mouseSensitivity; }
    float GetMouseSmoothSeconds() const { return m_mouseSmoothSeconds; }
    bool IsAutoFollowEnabled() const { return m_autoFollowEnabled; }
    Matrix4x4 GetViewMatrix() const { return m_camera.GetViewMatrix(); }
    Matrix4x4 GetProjMatrix() const { return m_camera.GetProjMatrix(); }

    //  揺れを含めた、実際に使われているカメラの位置を返す。遮蔽の判定に使う
    Vector3 GetPosition() const { return m_camera.GetPosition(); }

    //  揺れを含めた、実際に使われている注視点を返す。遮蔽の判定に使う
    Vector3 GetLookat() const { return m_camera.GetLookat(); }

    //  カメラが追っている点を返す。揺れとロックオンのずれを含まない
    //! @detail モーションブラーで、カメラの追従による分を動きから打ち消すのに使います。
    Vector3 GetFollowAnchor() const { return m_anchor; }

    //!@}
    //--------------------------------------------------------------
    //! @name 設定
    //--------------------------------------------------------------
    //!@{

    //! @param [in] height 追従点の、プレイヤーの足元からの高さ (ワールド単位)
    void SetTargetHeight(float height) { m_targetHeight = height; }

    //  大型の敵に合わせて、カメラの距離と注視点の高さに掛ける倍率を設定する。Init と BeginBattleTransition より前に呼ぶ
    //! @param  [in] distanceScale     距離の倍率
    //! @param  [in] targetHeightScale 注視点の高さの倍率
    //! @detail 倍率が1のとき、距離は70、注視点の高さは25、ロックオン中の距離は64〜112です。
    void SetFramingScale(float distanceScale, float targetHeightScale)
    {
        m_framingScale = distanceScale;
        m_framingTargetScale = targetHeightScale;
    }

    void SetMouseSensitivity(float sensitivity) { m_mouseSensitivity = sensitivity; }

    //! @param [in] seconds マウスの慣らしの時定数 (秒)。負の値は0として扱う
    void SetMouseSmoothSeconds(float seconds) { m_mouseSmoothSeconds = seconds > 0.0f ? seconds : 0.0f; }

    void SetAutoFollowEnabled(bool enabled) { m_autoFollowEnabled = enabled; }

    //  ロックオンしていないときのカメラの距離を設定する
    //! @param [in] distance 距離 (ワールド単位)。3〜100 に切り詰める
    void SetLookDistance(float distance);

    //  闘技場の壁や敵の体がプレイヤーとカメラの間に入る場合に、カメラを引き寄せる距離を設定する
    //! @param [in] distance 引き寄せた距離 (ワールド単位)。3 未満は3にする。負の値を指定すると制限を外す
    void SetCollisionDistance(float distance);

    //  カメラが出てはいけない範囲を設定する
    //! @param  [in] radius 原点を中心とする水平の円の半径。0 以下なら制限しない
    //! @detail SetCollisionDistance の距離は補間で縮めるため、速く回ると遅れて円の外へ出ることがあります。
    //!         揺れも後から足されます。そうした分も含めて、最後にこの円の中へ収めます。
    void SetBoundaryRadius(float radius) { m_boundaryRadius = radius; }

    //  壁の判定に使う安全円の半径を設定する。壁の衝突判定と同じ値にする
    //! @param  [in] radius 原点を中心とする水平の円の半径。0 以下なら壁を考えない
    //! @detail ロックオン中、この円に阻まれてカメラの後ろに余地が無いときは、壁に沿って横へ回り込みます。
    void SetWallSafeRadius(float radius) { m_wallSafeRadius = radius; }

    //!@}
    //--------------------------------------------------------------
    //! @name 壁沿いの回り込みの取得
    //--------------------------------------------------------------
    //!@{

    //  ロックオン中に、壁に沿って背後の向きからずらしている角度 (ラジアン) を返す
    float GetWallSlideYaw() const { return m_wallSlideYaw; }

    //!@}
    //--------------------------------------------------------------
    //! @name 演出の視点の直接指定
    //--------------------------------------------------------------
    //!@{

    //  操作を受け付けない短い登場演出で、カメラの位置と注視点を直接指定する
    //! @param [in] cameraPosition カメラのワールド座標
    //! @param [in] lookAt         注視点のワールド座標
    void SetCinematicView(const Vector3& cameraPosition, const Vector3& lookAt)
    {
        m_camera.SetPosition(cameraPosition);
        m_camera.SetLookat(lookAt);
        m_battleTransitionActive = false;
        // 演出の後は、追従点を今のプレイヤーの位置から取り直す
        m_anchorInitialized = false;
    }

    //  決着の演出で、カメラの位置と注視点を直接指定しつつ、命中の揺れだけは加える
    //! @param [in] cameraPosition カメラのワールド座標
    //! @param [in] lookAt         注視点のワールド座標
    //! @param [in] deltaSeconds   揺れを進める時間 (秒)。スローモーションの影響を受けない実時間を渡す
    void SetCinematicViewWithShake(const Vector3& cameraPosition, const Vector3& lookAt, float deltaSeconds)
    {
        m_battleTransitionActive = false;
        m_anchorInitialized = false;
        ApplyView(cameraPosition, lookAt, deltaSeconds);
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 内部の更新処理
    //--------------------------------------------------------------
    //!@{

private:
    //  追従点 (プレイヤーの注視する高さ) を滑らかに動かす。水平は速く、上下はゆっくり追う
    //! @param [in] playerPosition プレイヤーの足元のワールド座標
    //! @param [in] deltaSeconds   経過時間 (秒)。0 以下なら補間せずに置く
    void UpdateAnchor(const Vector3& playerPosition, float deltaSeconds);

    //  衝突による距離の制限を反映した、実際に使う距離を滑らかに動かす
    //! @param [in] desiredDistance 今のモードで置きたい距離 (ワールド単位)
    //! @param [in] deltaSeconds    経過時間 (秒)。0 以下なら補間せずに置く
    void UpdateDistance(float desiredDistance, float deltaSeconds);

    //  今の向きと高さで、追従点からカメラへの位置の差を返す
    //! @param [in] distance 追従点からの距離 (ワールド単位)
    Vector3 BoomOffset(float distance) const;

    //  追従点から yaw の向き (カメラ側) へ、壁の安全円まで取れる水平距離を返す
    //! @param [in] yaw カメラの水平な向き (ラジアン)
    float HorizontalRoom(float yaw) const;

    //  壁を背にしているとき、背後の向きからどれだけ横へずらせば余地が取れるかを返す
    //! @param  [in] behindYaw        敵と反対側の向き (ラジアン)
    //! @param  [in] wantedHorizontal カメラを置きたい水平距離 (ワールド単位)
    //! @return 背後の向きからずらす角度 (ラジアン)。余地があれば0
    float FindWallSlideYaw(float behindYaw, float wantedHorizontal) const;

    //  戦闘への遷移の補間・命中の揺れ・範囲の制限を加えて、カメラの位置と注視点を設定する
    //! @param [in] position     揺れを含まないカメラのワールド座標
    //! @param [in] lookat       揺れを含まない注視点のワールド座標
    //! @param [in] deltaSeconds 遷移と揺れを進める時間 (秒)
    void ApplyView(
        const Vector3& position,
        const Vector3& lookat,
        float deltaSeconds);

    //!@}
    //--------------------------------------------------------------
    //! @name カメラと向き
    //--------------------------------------------------------------
    //!@{

    Camera m_camera;

    //! カメラの水平な向き (ラジアン)。追従点からカメラへの差は (sin, -cos) の向きに伸びる
    float m_cameraYaw = PI;

    //! カメラの高さの角度 (ラジアン)。既定は、少し高い位置から引いて戦闘全体を見渡しやすい構図
    float m_pitch = CAMERA_DEFAULT_PITCH;

    //!@}
    //--------------------------------------------------------------
    //! @name 視点操作の状態
    //--------------------------------------------------------------
    //!@{

    //! マウスの移動量1カウントあたりの回転 (ラジアン)。デバッグ表示のスライダーで調整できる
    //! 実機でマウスを動かすと1フレームに数百〜数千カウント入るため、値が大きいと少し振るだけで視点が飛ぶ
    float m_mouseSensitivity = 0.00045f;

    //! マウスの慣らしの時定数 (秒)。既定の0では、動かした量をそのフレームで全部回し、手を止めた瞬間にカメラも止まる (モンスターハンター・エルデンリングの PC 版と同じ)
    //! 慣らしを有効にしても回る速さに上限は設けない。上限があると使い切れない分が溜まり、手を止めた後もカメラが回り続けるため
    float m_mouseSmoothSeconds = 0.0f;

    float m_pendingYaw = 0.0f;      //!< 慣らしで溜めている横の回転 (ラジアン)
    float m_pendingPitch = 0.0f;    //!< 慣らしで溜めている縦の回転 (ラジアン)

    //! スティックで回る横の速さ (ラジアン/秒)
    //! 倒した瞬間に最高速で回ると硬く、離した後に惰性で回ると滑って感じるため、倒したときは短く立ち上がらせ、離したときはすぐ止める
    float m_stickYawSpeed = 0.0f;

    float m_stickPitchSpeed = 0.0f; //!< スティックで回る縦の速さ (ラジアン/秒)

    //! 自動追従の効き (0〜1)。待ち時間が過ぎてから少しずつ上げる
    //! いきなり最大の速さで回り始めると、カメラが勝手に滑り出したように見えるため
    float m_autoFollowWeight = 0.0f;

    //!@}

    //  視点操作の途中の状態 (溜めた回転・スティックの速さ・自動追従の効き) を捨てる
    void ClearLookState();

    //--------------------------------------------------------------
    //! @name 距離と構図
    //--------------------------------------------------------------
    //!@{

    float m_lookDistance = 70.0f;       //!< 通常時に置きたい距離
    float m_desiredDistance = 70.0f;    //!< 今のモードで置きたい距離
    float m_currentDistance = 70.0f;    //!< 補間した実際の距離

    //! 衝突でカメラを引き寄せる距離。負の値は制限なし
    float m_collisionDistance = -1.0f;

    float m_boundaryRadius = 0.0f;      //!< カメラが出てはいけない円の半径
    float m_wallSafeRadius = 0.0f;      //!< 壁の安全円の半径

    //! ロックオン中に、壁に沿って背後の向きからずらしている角度 (ラジアン)
    float m_wallSlideYaw = 0.0f;

    float m_targetHeight = 25.0f;       //!< 追従点の足元からの高さ
    float m_framingScale = 1.0f;        //!< 距離の倍率
    float m_framingTargetScale = 1.0f;  //!< 注視点の高さの倍率

    //!@}
    //--------------------------------------------------------------
    //! @name 追従点
    //--------------------------------------------------------------
    //!@{

    //! 追従点 (プレイヤーの注視する高さ) のワールド座標
    Vector3 m_anchor{ 0.0f, 0.0f, 0.0f };

    //! 追従点から注視点までのずれ。ロックオン中に敵の方へ寄せる
    Vector3 m_lookOffset{ 0.0f, 0.0f, 0.0f };

    //! false の間は、次の更新で追従点を補間せずに置き直す
    bool m_anchorInitialized = false;

    //!@}
    //--------------------------------------------------------------
    //! @name 自動追従
    //--------------------------------------------------------------
    //!@{

    bool m_autoFollowEnabled = true;

    //! 視点を最後に操作してからの秒数。短い間は自動追従で回さない
    float m_timeSinceManualLook = 10.0f;

    //!@}
    //--------------------------------------------------------------
    //! @name 背後への向き直し
    //--------------------------------------------------------------
    //!@{

    bool m_recenterActive = false;
    float m_recenterYaw = 0.0f;         //!< 向き直す先の向き (ラジアン)

    //!@}
    //--------------------------------------------------------------
    //! @name 高さの角度の範囲
    //--------------------------------------------------------------
    //!@{

    //! 既定の高さの角度 (ラジアン)。DEFAULT_PITCH は Windows のヘッダー (wingdi.h) でマクロとして定義されているため、別の名前にする
    static constexpr float CAMERA_DEFAULT_PITCH = 0.30f;

    static constexpr float MIN_PITCH = -0.20f;    //!< 下限 (ラジアン)
    static constexpr float MAX_PITCH = 0.95f;     //!< 上限 (ラジアン)

    //!@}
    //--------------------------------------------------------------
    //! @name 戦闘への遷移
    //--------------------------------------------------------------
    //!@{

    bool m_battleTransitionActive = false;
    float m_battleTransitionTime = 0.0f;    //!< 遷移を始めてからの秒数

    //! 登場演出から戦闘のカメラへ移るのにかける秒数
    static constexpr float BATTLE_TRANSITION_SECONDS = 0.36f;

    //! 遷移の始点のカメラのワールド座標
    Vector3 m_battleTransitionStartPosition{ 0.0f, 50.0f, -100.0f };

    //! 遷移の始点の注視点のワールド座標
    Vector3 m_battleTransitionStartLookat{ 0.0f, 0.0f, 0.0f };

    //!@}
    //--------------------------------------------------------------
    //! @name 命中の揺れ
    //--------------------------------------------------------------
    //!@{

    //! 揺れ幅 (ワールド単位)。揺れは揺れを含まない位置へ毎フレーム足すだけにする
    //! 揺れた位置を次の補間の始点にすると、揺れが減衰せずに残るため
    float m_shakeStrength = 0.0f;

    float m_shakeTime = 0.0f;           //!< 揺れ始めてからの秒数
    float m_shakeDuration = 0.0f;       //!< 揺れが収まるまでの秒数

    //!@}
};
