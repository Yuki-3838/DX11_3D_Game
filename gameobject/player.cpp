//----------------------------------------------------------------------------
//! @file  player.cpp
//! @brief プレイヤーが操作する騎士の移動・回避・吹き飛ばし・向きを進めるクラスの実装
//----------------------------------------------------------------------------
#include    <cstdint>
#include    <cmath>
#include    <algorithm>
#include    <Windows.h>
#include    <dinput.h>
#include    "player.h"
#include    "../system/commontypes.h"
#include    "../system/Inputmanager.h"
#include    "../system/GameInput.h"
#include    "../Application.h"
#include    "../system/CombatAttackTable.h"

//----------------------------------------------------------------------------
//! 所属するシーンを記録する
//----------------------------------------------------------------------------
player::player(IScene* scene)
    : gameobject(scene)
{
}

//----------------------------------------------------------------------------
//! 直前の update で位置へ足した1フレーム分の移動量を返す
//----------------------------------------------------------------------------
Vector3 player::getVel() const
{
    return m_move;
}

//----------------------------------------------------------------------------
//! ゲーム内の位置 (ワールド座標) を返す。描画だけに加える高さの補正は含まない
//----------------------------------------------------------------------------
Vector3 player::getPos() const
{
    return m_srt.pos;
}

//----------------------------------------------------------------------------
//! 描画だけに加える高さの補正を設定する
//----------------------------------------------------------------------------
void player::setVisualGroundOffsetY(float offsetY)
{
    m_visualGroundOffsetY = offsetY;
}

//----------------------------------------------------------------------------
//! 現在の動作の状態を返す
//----------------------------------------------------------------------------
player::MotionState player::getMotionState() const
{
    return m_motionState;
}

//----------------------------------------------------------------------------
//! 歩きか走りの状態で経過した秒数を返す。待機になると0に戻る
//----------------------------------------------------------------------------
float player::getMotionTime() const
{
    return m_motionTime;
}

//----------------------------------------------------------------------------
//! 回避の最中かを返す
//----------------------------------------------------------------------------
bool player::isDodging() const
{
    return m_isDodging;
}

//----------------------------------------------------------------------------
//! 回避の最中なら true を返す。回避の中で無敵になるフレームの範囲は、この関数では区別しない
//----------------------------------------------------------------------------
bool player::isInvincible() const
{
    return m_isDodging;
}

//----------------------------------------------------------------------------
//! 前の回避から決まった間隔が過ぎ、次の回避を始められるかを返す
//----------------------------------------------------------------------------
bool player::isDodgeReady() const
{
    return m_dodgeIntervalLeft <= 0.0f;
}

//----------------------------------------------------------------------------
//! 回避を始めてからの経過時間を、60 Hz のフレーム数に換算して返す
//----------------------------------------------------------------------------
int player::getDodgeFrame() const
{
    return static_cast<int>(m_dodgeTime * 60.0f);
}

//----------------------------------------------------------------------------
//! 前転の進み具合 (0〜1) を返す。回避していないときは0
//----------------------------------------------------------------------------
float player::getDodgeProgress() const
{
    if (!m_isDodging)
        return 0.0f;
    return std::clamp(m_dodgeTime / Combat::Tuning::PLAYER_DODGE_SECONDS, 0.0f, 1.0f);
}

//----------------------------------------------------------------------------
//! getVel で返す移動量を上書きする。衝突で止めたときに呼び出し側で0にする
//----------------------------------------------------------------------------
void player::setVel(const Vector3& vel)
{
    m_move = vel;
}

//----------------------------------------------------------------------------
//! 位置・拡大・回転と動作の状態を初期値に戻す
//----------------------------------------------------------------------------
void player::init() {

    m_srt.pos = Vector3(0, 0, 0);
    m_srt.scale = Vector3(1.0f, 1.0f, 1.0f);
    m_srt.rot = Vector3(0, 0, 0);
    resetMotion();
}

//----------------------------------------------------------------------------
//! カメラの向きの代わりに今の体の向きを基準にして、1フレーム分の状態を進める
//----------------------------------------------------------------------------
void player::update(uint64_t dt) {
    update(dt, m_srt.rot.y);
}

//----------------------------------------------------------------------------
//! 移動を止めず、ダッシュと回避の入力なしで、1フレーム分の状態を進める
//----------------------------------------------------------------------------
void player::update(uint64_t dt, float cameraYaw) {
    update(dt, cameraYaw, false);
}

//----------------------------------------------------------------------------
//! ダッシュと回避の入力なしで、1フレーム分の状態を進める
//----------------------------------------------------------------------------
void player::update(uint64_t dt, float cameraYaw, bool movementLocked) {
    update(dt, cameraYaw, movementLocked, false, false);
}

//----------------------------------------------------------------------------
//! 移動の入力 (前・右) を読む。キーボードとゲームパッドの両方をまとめ、開発用の自動移動の値で置き換える
//----------------------------------------------------------------------------
void player::readMoveInput(float& forward, float& right) const
{
    // キーボード (WASD) とゲームパッド (左スティック) の入力は、GameInput::GetMove で1つの値にまとめて読み出される
    const Vector2 move = GameInput::Get().GetMove();
    forward = move.y;
    right = move.x;
    // 開発用の自動移動 (dev_settings.ini の auto_walk)。撮影ツールから送るキー入力は、ゲームが前面にないと別のアプリへ届くため、
    // キー入力を送らずに歩かせる手段として使う
    if (m_debugForcedForward != 0.0f)
        forward = m_debugForcedForward;
    if (m_debugForcedRight != 0.0f)
        right = m_debugForcedRight;
}

//----------------------------------------------------------------------------
//! 攻撃 (コンボの各段) の出だしに、入力している方向へ振り向きの目標を向ける
//----------------------------------------------------------------------------
void player::aimAttack(float cameraYaw, bool lockedOn, const Vector3& targetPosition)
{
    // 攻撃の出だしだけ、入力している方向へ向き直る (モンスターハンター・エルデンリングと同じ)
    // 攻撃中は移動を止めて振り向きもしないため、これが無いと横を押しながら斬っても、元の向きのまま何もない方向を斬る
    // ここでは目標の向きだけを変え、実際の回転は update の振り向き (数フレームで回り切る) で行う
    float forwardInput = 0.0f;
    float rightInput = 0.0f;
    readMoveInput(forwardInput, rightInput);
    if (forwardInput != 0.0f || rightInput != 0.0f)
    {
        // 移動と同じく、カメラの水平な向きを入力の向きの基準にする
        const float moveX = -std::sinf(cameraYaw) * forwardInput + std::cosf(cameraYaw) * rightInput;
        const float moveZ = std::cosf(cameraYaw) * forwardInput + std::sinf(cameraYaw) * rightInput;
        m_destrot.y = std::atan2(-moveX, -moveZ);
        return;
    }
    // ロックオン中の移動では体を敵へ向けないため、入力が無くロックオン中ならここで敵の方へ向ける
    // 向けないと、敵に背を向けて立ち止まったまま斬ったときに何もない方向を斬る
    if (lockedOn)
    {
        const float toTargetX = targetPosition.x - m_srt.pos.x;
        const float toTargetZ = targetPosition.z - m_srt.pos.z;
        if (toTargetX * toTargetX + toTargetZ * toTargetZ > 0.0001f)
            m_destrot.y = std::atan2(-toTargetX, -toTargetZ);
    }
}

//----------------------------------------------------------------------------
//! 入力と経過時間から、移動・回避・吹き飛ばし・振り向きを1フレーム分進める
//----------------------------------------------------------------------------
void player::update(uint64_t dt, float cameraYaw, bool movementLocked, bool sprinting, bool dodgeTriggered) {

    //--------------------------------------------------------------
    // 入力と経過時間をそろえる
    //--------------------------------------------------------------
    // 移動の入力は前・右の2軸。スティックでは0〜1の途中の値も入る。攻撃中などは0のままにする
    float moveForwardInput = 0.0f;
    float moveRightInput = 0.0f;
    if (!movementLocked)
        readMoveInput(moveForwardInput, moveRightInput);
    // ジャンプの入力は割り当てていないため、常に false
    const bool jumpTriggered = false;
    if (movementLocked)
    {
        // 攻撃中の体の位置は攻撃アニメーションのルートモーションで動かす
        // 攻撃を始めたフレームで移動の慣性を消し、剣を振りながら滑らないようにする
        m_move.x = 0.0f;
        m_move.z = 0.0f;
        m_moveSpeed = 0.0f;
    }

    // マイクロ秒を秒へ直す。止まっていた間の長い経過時間で一度に大きく動かさないよう、0.1秒を上限にする
    const float deltaSec = std::clamp(static_cast<float>(dt) * 0.000001f, 0.0f, 0.1f);
    // 吹き飛ばしと回避の最中は途中で return するため、間隔はその前で減らす
    m_dodgeIntervalLeft = std::max(0.0f, m_dodgeIntervalLeft - deltaSec);
    m_dodgeChainLeft = std::max(0.0f, m_dodgeChainLeft - deltaSec);
    m_move.x = 0.0f;
    m_move.z = 0.0f;
    // 攻撃の踏み込み。攻撃中は入力による移動を止めているため、入力による移動とは別に足す
    m_srt.pos += m_pendingRootMotion;
    m_pendingRootMotion = Vector3(0.0f, 0.0f, 0.0f);

    //--------------------------------------------------------------
    // 吹き飛ばしと回避の最中は、それぞれの移動だけを行う
    //--------------------------------------------------------------
    // 吹き飛ばしは回避や移動の入力より優先する。攻撃を受けた瞬間に操作を止め、攻撃を読み違えたことをプレイヤーへ伝えるため
    // 位置は回避と同じく m_srt.pos へ直接足す。壁との衝突補正は呼び出し側で更新前後の位置の差に対して行われるため、闘技場の外へは飛ばされない
    if (m_isKnockedBack)
    {
        m_moveSpeed = 0.0f;
        m_knockbackTime += deltaSec;
        m_motionState = MotionState::Knockback;
        const float progress = std::clamp(
            m_knockbackTime / std::max(0.01f, m_knockbackSeconds), 0.0f, 1.0f);
        // 出だしが最も速く、残り時間の割合の2乗で止まる。等速だと滑っているように見える
        const float remaining = 1.0f - progress;
        m_move = m_knockbackDirection * (m_knockbackSpeed * remaining * remaining * deltaSec);
        if (m_knockbackTime >= m_knockbackSeconds)
        {
            m_isKnockedBack = false;
            m_knockbackTime = 0.0f;
            m_motionState = MotionState::Idle;
        }
        m_srt.pos += m_move;
        return;
    }
    if (!m_isDodging && dodgeTriggered && !movementLocked && !m_isJumping)
    {
        m_isDodging = true;
        m_dodgeTime = 0.0f;
        // 長い間隔を空けた後の回避は1回目に戻すため、続けた2回目では m_dodgeChainLeft を 0 にする
        const bool secondInRow = m_dodgeChainLeft > 0.0f;
        m_dodgeIntervalLeft = secondInRow
            ? Combat::Tuning::PLAYER_DODGE_CHAIN_INTERVAL_SECONDS
            : Combat::Tuning::PLAYER_DODGE_INTERVAL_SECONDS;
        m_dodgeChainLeft = secondInRow ? 0.0f : Combat::Tuning::PLAYER_DODGE_CHAIN_INTERVAL_SECONDS;
        m_dodgeDirection = Vector3(-std::sinf(m_srt.rot.y), 0.0f, -std::cosf(m_srt.rot.y));
        // 回避は入力した方向へ転がる。ロックオン中は常に敵を向いているため、向いている方へ転がると、横へ避けたくても敵へ飛び込む
        const float dodgeForward = moveForwardInput;
        const float dodgeRight = moveRightInput;
        if (dodgeForward != 0.0f || dodgeRight != 0.0f)
        {
            const float length = std::sqrt(dodgeForward * dodgeForward + dodgeRight * dodgeRight);
            const float x = (-std::sinf(cameraYaw) * dodgeForward + std::cosf(cameraYaw) * dodgeRight) / length;
            const float z = (std::cosf(cameraYaw) * dodgeForward + std::sinf(cameraYaw) * dodgeRight) / length;
            m_dodgeDirection = Vector3(x, 0.0f, z);
        }
        else if (m_lockOnEnabled)
        {
            // 入力が無くロックオン中なら、敵から離れる方へ下がる (後ろへの回避)
            Vector3 away = m_srt.pos - m_lockOnTargetPosition;
            away.y = 0.0f;
            if (away.LengthSquared() > 0.0001f)
            {
                away.Normalize();
                m_dodgeDirection = away;
            }
        }
        // 回避のモーションは前へ転がる動きのため、転がる向きへ体を向ける。向きと移動方向が食い違うと横滑りして見える
        // 回避が終わると、ロックオン中は敵へ向き直る
        m_srt.rot.y = std::atan2(-m_dodgeDirection.x, -m_dodgeDirection.z);
        m_destrot.y = m_srt.rot.y;
    }
    if (m_isDodging)
    {
        m_moveSpeed = 0.0f;
        // 前転で進んだ割合を 1 - (1 - 経過の割合)^2 で求め (出だしが速く、止まり際で速さが0になる)、前のフレームとの差だけ進める
        // 等速で進めると止まる瞬間に急停止して見える。割合の差で進めるため、フレームの頻度が違っても進む距離は変わらない
        const float seconds = Combat::Tuning::PLAYER_DODGE_SECONDS;
        const float before = std::clamp(m_dodgeTime / seconds, 0.0f, 1.0f);
        m_dodgeTime += deltaSec;
        const float after = std::clamp(m_dodgeTime / seconds, 0.0f, 1.0f);
        const auto easeOut = [](float t) { return 1.0f - (1.0f - t) * (1.0f - t); };
        m_motionState = MotionState::Dodge;
        m_move = m_dodgeDirection *
            (Combat::Tuning::PLAYER_DODGE_DISTANCE * (easeOut(after) - easeOut(before)));
        if (m_dodgeTime >= seconds)
        {
            m_isDodging = false;
            m_dodgeTime = 0.0f;
        }
        m_srt.pos += m_move;
        return;
    }
    if (jumpTriggered && !m_isJumping)
    {
        m_jumpVelocity = 8.5f;
        m_isJumping = true;
    }
    if (m_isJumping)
    {
        m_srt.pos.y += m_jumpVelocity * deltaSec;
        m_jumpVelocity -= 24.0f * deltaSec;
        if (m_srt.pos.y <= 0.0f)
        {
            m_srt.pos.y = 0.0f;
            m_jumpVelocity = 0.0f;
            m_isJumping = false;
        }
    }

    //--------------------------------------------------------------
    // 入力による移動
    //--------------------------------------------------------------
    // 移動はカメラの水平な向きを基準にする。W は画面の奥、A と D は画面の左右、S は画面の手前へ進む
    // スティックの倒し具合は移動の速さに反映せず、向きだけを使う
    // 速さを倒し具合に合わせると、移動のブレンドツリーと足の運びの調整をやり直す必要があるため
    const float forwardInput = moveForwardInput;
    const float rightInput = moveRightInput;
    const float inputLength = std::sqrt(forwardInput * forwardInput + rightInput * rightInput);
    const bool isMoving = inputLength > 0.0f;
    if (m_isJumping)
    {
        m_motionState = MotionState::Jump;
    }
    else if (isMoving && sprinting)
    {
        m_motionState = MotionState::Run;
    }
    else if (isMoving)
    {
        m_motionState = MotionState::Walk;
    }
    else
    {
        m_motionState = MotionState::Idle;
    }
    if (m_motionState == MotionState::Walk || m_motionState == MotionState::Run)
    {
        m_motionTime += deltaSec;
    }
    else if (m_motionState == MotionState::Idle)
    {
        m_motionTime = 0.0f;
    }

    if (inputLength > 0.0f)
    {
        const float normalizedForward = forwardInput / inputLength;
        const float normalizedRight = rightInput / inputLength;

        const float forwardX = -std::sinf(cameraYaw);
        const float forwardZ = std::cosf(cameraYaw);
        const float rightX = std::cosf(cameraYaw);
        const float rightZ = std::sinf(cameraYaw);
        const float moveX = forwardX * normalizedForward + rightX * normalizedRight;
        const float moveZ = forwardZ * normalizedForward + rightZ * normalizedRight;

        m_moveDirection = Vector3(moveX, 0.0f, moveZ);

        // ロックオン中でダッシュしていないときは、この後で敵の方を向けるため、移動方向へは振り向かない
        if (!m_lockOnEnabled || sprinting)
            m_destrot.y = std::atan2(-moveX, -moveZ);
    }

    // 速さは目標の速さへ一定の加速度で近づける。押した瞬間に最高速、離した瞬間に0にはしない
    // 向きは入力の向きをすぐ使う。方向転換で速さを落とすと、操作が重く感じられるため
    // 離したあとは最後の向きのまま減速して止まる。足の運びはこの実際の移動から決まるため、体が少し流れる間に、踏み出した一歩を踏み切って止まる
    {
        const float targetSpeed = isMoving
            ? (sprinting ? VALUE_MOVE_MODEL * RUN_SPEED_MULTIPLIER : VALUE_MOVE_MODEL)
            : 0.0f;
        if (m_moveSpeed < targetSpeed)
            m_moveSpeed = std::min(targetSpeed, m_moveSpeed + MOVE_ACCELERATION * deltaSec);
        else
            m_moveSpeed = std::max(targetSpeed, m_moveSpeed - MOVE_DECELERATION * deltaSec);
        m_move.x = m_moveDirection.x * m_moveSpeed * deltaSec;
        m_move.z = m_moveDirection.z * m_moveSpeed * deltaSec;
    }

    //--------------------------------------------------------------
    // 振り向き
    //--------------------------------------------------------------
    // ロックオン中は、移動していてもしていなくても敵の方を向く
    // 攻撃中は向き直らない。振っている最中に体が回ると、攻撃の向きが読めなくなるため
    if (m_lockOnEnabled && !sprinting && !movementLocked)
    {
        const float toTargetX = m_lockOnTargetPosition.x - m_srt.pos.x;
        const float toTargetZ = m_lockOnTargetPosition.z - m_srt.pos.z;
        if (toTargetX * toTargetX + toTargetZ * toTargetZ > 0.0001f)
            m_destrot.y = std::atan2(-toTargetX, -toTargetZ);
    }

    // 左右の矢印キーで振り向きの目標をずらす。角度は -PI〜PI に収める
    if (!movementLocked && CInputManager::GetInstance().IsKeyPressed(DIK_RIGHT))
    {
        m_destrot.y = m_srt.rot.y - VALUE_ROTATE_MODEL;
        if (m_destrot.y < -PI)
        {
            m_destrot.y += PI * 2.0f;
        }
    }

    if (!movementLocked && CInputManager::GetInstance().IsKeyPressed(DIK_LEFT))
    {
        m_destrot.y = m_srt.rot.y + VALUE_ROTATE_MODEL;
        if (m_destrot.y > PI)
        {
            m_destrot.y -= PI * 2.0f;
        }
    }

    // 目標の向きとの差を -PI〜PI に収め、近い側へ回るようにする
    float diffrot = m_destrot.y - m_srt.rot.y;
    if (diffrot > PI)
    {
        diffrot -= PI * 2.0f;
    }
    if (diffrot < -PI)
    {
        diffrot += PI * 2.0f;
    }

    // 振り向きの速さをフレームの頻度によらず一定にするため、経過時間に対する指数補間で回す
    // 60 Hz のときは 1 - (1 - 0.4)^1 = 0.4 で、1回の更新ごとに目標との差の40%を縮める
    const float turnBlend = 1.0f - std::pow(1.0f - RATE_ROTATE_MODEL, deltaSec * 60.0f);
    m_srt.rot.y += diffrot * turnBlend;
    if (m_srt.rot.y > PI)
    {
        m_srt.rot.y -= PI * 2.0f;
    }
    if (m_srt.rot.y < -PI)
    {
        m_srt.rot.y += PI * 2.0f;
    }

    m_srt.pos += m_move;

}

//----------------------------------------------------------------------------
//! 何も描かない。モデルは getRenderSRT の値を使って呼び出し側で描く
//----------------------------------------------------------------------------
void player::draw(uint64_t dt) {

    // 下で組む行列はどこにも渡されず、描画には使われない
    Matrix4x4 tmtx;
    tmtx = Matrix4x4::CreateTranslation(m_srt.pos.x, m_srt.pos.y, 0);

    Matrix4x4 rmtx;
    rmtx = Matrix4x4::CreateRotationZ(m_srt.rot.z);

    Matrix4x4 pivotmtx1;
    Matrix4x4 pivotmtx2;
    pivotmtx1 = Matrix4x4::CreateTranslation(-m_srt.pivot.x, -m_srt.pivot.y, 0);
    pivotmtx2 = Matrix4x4::CreateTranslation(m_srt.pivot.x, m_srt.pivot.y, 0);

    Matrix4x4 smtx;
    smtx = Matrix4x4::CreateScale(m_srt.scale.x, m_srt.scale.y, m_srt.scale.z);

    Matrix4x4 mtx = smtx * pivotmtx1 * rmtx * pivotmtx2 * tmtx;

}

//----------------------------------------------------------------------------
//! 描画に使う拡大・回転・平行移動を返す。高さの補正と、吹き飛ばし中の上体の反りを加える
//----------------------------------------------------------------------------
SRT player::getRenderSRT() const
{
    SRT renderSrt = m_srt;
    renderSrt.pos.y += m_visualGroundOffsetY;
    // まだ位置へ足していない攻撃の踏み込みも含めて描く。踏み込みは姿勢を更新した後に溜まり、位置へ足すのは次の update なので、
    // 含めないと体が姿勢より1フレーム遅れて付いてくる。速く踏み込む弱1では、着いている足が1フレームごとに最大で約1 (身長は約18) 前後へ揺れた
    renderSrt.pos += m_pendingRootMotion;
    // 歩きの上下の揺れはここでは加えない。|sin| による揺れは折り返しで向きが急に変わり、実際の足の運びとも合わないため、歩きがかくついて見える
    // 上下動はクリップの姿勢と接地の計算から出る
    if (m_isKnockedBack)
    {
        // 飛ばされている間は上体を後ろへ反らせる。移動だけだと押されて滑っているように見え、攻撃を受けた衝撃が伝わらない
        // プレイヤーの正面は -Z 方向。行ベクトルの規約で X 軸の周りに正の回転を加えると、頭が +Z (後ろ) へ倒れる
        // モデルの原点は足元なので、足は地面から離れない
        const float progress = std::clamp(
            m_knockbackTime / std::max(0.01f, m_knockbackSeconds), 0.0f, 1.0f);
        // 飛ばされた時間の最初の15%で最大まで反り、残りの85%で戻す
        const float lean = progress < 0.15f
            ? progress / 0.15f
            : 1.0f - (progress - 0.15f) / 0.85f;
        // 反りの最大の角度 (ラジアン。約17度)
        constexpr float KNOCKBACK_LEAN_RADIANS = 0.30f;
        renderSrt.rot.x += KNOCKBACK_LEAN_RADIANS * std::clamp(lean, 0.0f, 1.0f);
    }
    return renderSrt;
}

//----------------------------------------------------------------------------
//! 敵の攻撃を受けたときに吹き飛ばす。飛ばされている間は操作を受け付けず、回避の最中でも回避を打ち切る
//----------------------------------------------------------------------------
void player::applyKnockback(const Vector3& direction, float speed, float seconds)
{
    Vector3 horizontal(direction.x, 0.0f, direction.z);
    if (horizontal.LengthSquared() < 0.0001f)
    {
        // 敵と完全に重なっていて向きが決まらないときは、今向いている方の反対へ飛ばす
        horizontal = Vector3(std::sinf(m_srt.rot.y), 0.0f, std::cosf(m_srt.rot.y));
    }
    horizontal.Normalize();

    m_isKnockedBack = true;
    m_knockbackTime = 0.0f;
    m_knockbackSeconds = seconds;
    m_knockbackSpeed = speed;
    m_knockbackDirection = horizontal;
    // 飛ばしてきた相手の方を向かせる。背中から飛ばされる向きにすると、何に飛ばされたのかが画面から読み取れない
    // 正面は (-sin, -cos) なので、飛ばされる向きの逆を正面にする yaw を求める
    m_srt.rot.y = std::atan2(horizontal.x, horizontal.z);
    // 目標の向きも同じ値にする。そうしないと、飛ばされ終わった直後に攻撃を受ける前の向きへ振り向き直す
    m_destrot.y = m_srt.rot.y;
    // 回避の中の無敵時間の外で攻撃を受けた場合は、回避を打ち切る
    m_isDodging = false;
    m_dodgeTime = 0.0f;
    m_motionState = MotionState::Knockback;
}

//----------------------------------------------------------------------------
//! 吹き飛ばされている最中かを返す
//----------------------------------------------------------------------------
bool player::isKnockedBack() const
{
    return m_isKnockedBack;
}

//----------------------------------------------------------------------------
//! 攻撃の踏み込み (ルートモーション) を、次の update で位置へ足す移動量として積み上げる
//----------------------------------------------------------------------------
void player::applyRootMotion(const Vector3& worldDelta)
{
    m_pendingRootMotion += Vector3(worldDelta.x, 0.0f, worldDelta.z);
}

//----------------------------------------------------------------------------
//! ロックオンの状態を設定する
//----------------------------------------------------------------------------
void player::setLockOnTarget(bool enabled, const Vector3& targetPosition)
{
    m_lockOnEnabled = enabled;
    m_lockOnTargetPosition = targetPosition;
}

//----------------------------------------------------------------------------
//! 画面表示用に、現在の動作の状態の日本語名を返す
//----------------------------------------------------------------------------
const char* player::getMotionStateName() const
{
    switch (m_motionState)
    {
    case MotionState::Walk:
        return "歩行";
    case MotionState::Run:
        return "ダッシュ";
    case MotionState::Dodge:
        return "回避";
    case MotionState::Jump:
        return "ジャンプ";
    case MotionState::Knockback:
        return "吹き飛ばし";
    default:
        return "待機";
    }
}

//----------------------------------------------------------------------------
//! 移動・回避・ジャンプ・吹き飛ばしの状態を初期値に戻す。位置と向きは変えない
//----------------------------------------------------------------------------
void player::resetMotion()
{
    m_move = Vector3(0, 0, 0);
    m_moveSpeed = 0.0f;
    m_moveDirection = Vector3(0, 0, 0);
    m_motionState = MotionState::Idle;
    m_motionTime = 0.0f;
    m_jumpVelocity = 0.0f;
    m_jumpWasPressed = false;
    m_isJumping = false;
    m_isDodging = false;
    m_dodgeTime = 0.0f;
    m_dodgeIntervalLeft = 0.0f;
    m_dodgeChainLeft = 0.0f;
    m_dodgeDirection = Vector3(0, 0, 0);
    m_isKnockedBack = false;
    m_knockbackTime = 0.0f;
}

//----------------------------------------------------------------------------
//! 解放するリソースを持たないため、何もしない
//----------------------------------------------------------------------------
void player::dispose() {

}
