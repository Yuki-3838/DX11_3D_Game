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

player::player(IScene* scene)
    : gameobject(scene)
{
}

Vector3 player::getVel() const
{
    return m_move;
}

Vector3 player::getPos() const
{
    return m_srt.pos;
}

void player::setVisualGroundOffsetY(float offsetY)
{
    m_visualGroundOffsetY = offsetY;
}

player::MotionState player::getMotionState() const
{
    return m_motionState;
}

float player::getMotionTime() const
{
    return m_motionTime;
}

bool player::isDodging() const
{
    return m_isDodging;
}

bool player::isInvincible() const
{
    return m_isDodging;
}

int player::getDodgeFrame() const
{
    return static_cast<int>(m_dodgeTime * 60.0f);
}

float player::getDodgeProgress() const
{
    if (!m_isDodging)
        return 0.0f;
    return std::clamp(m_dodgeTime / Combat::Tuning::PLAYER_DODGE_SECONDS, 0.0f, 1.0f);
}

void player::setVel(const Vector3& vel)
{
    m_move = vel;
}

void player::init() {

    m_srt.pos = Vector3(0, 0, 0);
    m_srt.scale = Vector3(1.0f, 1.0f, 1.0f);
    m_srt.rot = Vector3(0, 0, 0);
    resetMotion();
}
void player::update(uint64_t dt) {
    update(dt, m_srt.rot.y);
}

void player::update(uint64_t dt, float cameraYaw) {
    update(dt, cameraYaw, false);
}

void player::update(uint64_t dt, float cameraYaw, bool movementLocked) {
    update(dt, cameraYaw, movementLocked, false, false);
}

void player::readMoveInput(float& forward, float& right) const
{
    // キーボード(WASD)とゲームパッド(左スティック)のどちらからでも、GameInputがまとめて返す。
    const Vector2 move = GameInput::Get().GetMove();
    forward = move.y;
    right = move.x;
    // 調整用の自動移動(dev_settings.iniのauto_walk)。撮影で確認するときに、外からキー入力を
    // 送らずに歩かせるためのもの。撮影ツールのキー入力は、ゲームが前面でないと別のアプリへ飛んでしまう。
    if (m_debugForcedForward != 0.0f)
        forward = m_debugForcedForward;
    if (m_debugForcedRight != 0.0f)
        right = m_debugForcedRight;
}

void player::aimAttack(float cameraYaw, bool lockedOn, const Vector3& targetPosition)
{
    // 攻撃の出だしだけ、入力している方向へ向き直る(モンスターハンター・エルデンリングと同じ)。
    // 攻撃中は移動を止めて振り向きもしないため、これが無いと
    // 横を押しながら斬っても、元の向きのまま空を斬ってしまう。
    // 向きは目標角度だけ変え、実際の回転はupdate()の振り向き(数フレームで回り切る)に任せる。
    float forwardInput = 0.0f;
    float rightInput = 0.0f;
    readMoveInput(forwardInput, rightInput);
    if (forwardInput != 0.0f || rightInput != 0.0f)
    {
        // 移動と同じく、カメラの水平な向きを基準にする。
        const float moveX = -std::sinf(cameraYaw) * forwardInput + std::cosf(cameraYaw) * rightInput;
        const float moveZ = std::cosf(cameraYaw) * forwardInput + std::sinf(cameraYaw) * rightInput;
        m_destrot.y = std::atan2(-moveX, -moveZ);
        return;
    }
    // 入力が無くロックオン中なら、敵の方へ振る。
    // ロックオン中の移動では体を敵へ向けない作りなので、ここで向けないと
    // 敵に背を向けて立ち止まったまま斬ったとき、空を斬ってしまう。
    if (lockedOn)
    {
        const float toTargetX = targetPosition.x - m_srt.pos.x;
        const float toTargetZ = targetPosition.z - m_srt.pos.z;
        if (toTargetX * toTargetX + toTargetZ * toTargetZ > 0.0001f)
            m_destrot.y = std::atan2(-toTargetX, -toTargetZ);
    }
}

void player::update(uint64_t dt, float cameraYaw, bool movementLocked, bool sprinting, bool dodgeTriggered) {

    // 移動の入力(前・右。スティックなら0〜1の途中の値も来る)。攻撃中などは0にする。
    float moveForwardInput = 0.0f;
    float moveRightInput = 0.0f;
    if (!movementLocked)
        readMoveInput(moveForwardInput, moveRightInput);
    const bool jumpTriggered = false;
    if (movementLocked)
    {
        // 攻撃中は攻撃アニメーションがルート姿勢を管理する。
        // 攻撃開始フレームで移動の慣性を消し、剣を振りながら滑らないようにする。
        m_move.x = 0.0f;
        m_move.z = 0.0f;
        m_moveSpeed = 0.0f;
    }

    const float deltaSec = std::clamp(static_cast<float>(dt) * 0.000001f, 0.0f, 0.1f);
    m_move.x = 0.0f;
    m_move.z = 0.0f;
    // 攻撃の踏み込み。入力による移動とは別に足す(攻撃中は入力による移動を止めているため)。
    m_srt.pos += m_pendingRootMotion;
    m_pendingRootMotion = Vector3(0.0f, 0.0f, 0.0f);
    // 吹き飛ばしは回避や移動入力より優先する。食らった瞬間に操作を奪い、
    // 「読み違えた」ことを体で分からせる。
    // 位置の変更は回避と同じくm_srt.posへ直接足す。壁との衝突補正は
    // GameScene側が更新前後の差分で行うので、闘技場の外へは飛ばされない。
    if (m_isKnockedBack)
    {
        m_moveSpeed = 0.0f;
        m_knockbackTime += deltaSec;
        m_motionState = MotionState::Knockback;
        const float progress = std::clamp(
            m_knockbackTime / std::max(0.01f, m_knockbackSeconds), 0.0f, 1.0f);
        // 出だしが最も速く、二乗で止まる。等速だと滑っているように見える。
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
        m_dodgeDirection = Vector3(-std::sinf(m_srt.rot.y), 0.0f, -std::cosf(m_srt.rot.y));
        // 回避は入力した方向へ転がる。ロックオン中は常に敵を向いているので、
        // 向いている方へ転がる作りのままだと、横へ避けたくても敵へ飛び込んでしまう。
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
            // 入力が無くロックオン中なら、敵から離れる方へ下がる(後ろへの回避)。
            Vector3 away = m_srt.pos - m_lockOnTargetPosition;
            away.y = 0.0f;
            if (away.LengthSquared() > 0.0001f)
            {
                away.Normalize();
                m_dodgeDirection = away;
            }
        }
        // 転がる向きへ体を向ける。回避のモーションは前へ転がる動きなので、
        // 向きと移動方向が食い違うと横滑りして見える。回避が終われば敵へ向き直る。
        m_srt.rot.y = std::atan2(-m_dodgeDirection.x, -m_dodgeDirection.z);
        m_destrot.y = m_srt.rot.y;
    }
    if (m_isDodging)
    {
        m_moveSpeed = 0.0f;
        // 前転の移動。進んだ割合を「1 - (1 - 経過の割合)^2」(出だしが速く、止まり際で0になる)で決め、
        // 前のフレームとの差だけ進める。以前は速さ180の等速で0.4秒(約72)進み、
        // 体格に対して飛びすぎていたうえ、止まる瞬間に急停止して見えた。
        // 割合の差で進めるので、fpsが違っても進む距離は変わらない。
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

    // WASDはカメラの水平な向きを基準に移動する。
    // Wは画面奥、A/Dは画面左右、Sは画面手前へ移動する。
    // スティックを少しだけ倒しても、移動の速さは変えない(向きだけを使う)。
    // 速さを倒し具合に合わせると、移動のブレンドツリーと足の運びの調整をやり直す必要があるため。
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

        // カメラの水平な前方向と右方向を移動軸にする。
        const float forwardX = -std::sinf(cameraYaw);
        const float forwardZ = std::cosf(cameraYaw);
        const float rightX = std::cosf(cameraYaw);
        const float rightZ = std::sinf(cameraYaw);
        const float moveX = forwardX * normalizedForward + rightX * normalizedRight;
        const float moveZ = forwardZ * normalizedForward + rightZ * normalizedRight;

        m_moveDirection = Vector3(moveX, 0.0f, moveZ);

        // 移動方向へプレイヤーを滑らかに振り向かせる。
        // ロックオン中(ダッシュしていないとき)は、下で敵の方を向かせるので回さない。
        if (!m_lockOnEnabled || sprinting)
            m_destrot.y = std::atan2(-moveX, -moveZ);
    }

    // 速さは目標へ一定の加速度で近づける(押した瞬間に最高速・離した瞬間に0、にしない)。
    // 向きは入力の向きをすぐ使う(方向転換で速さを落とすと、操作が重く感じる)。
    // 離したあとは最後の向きのまま減速して止まる。足の運びはこの実際の移動から決まるので、
    // 体が少し流れる間に、踏み出した一歩を踏み切って止まる。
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

    // ロックオン中は、移動していてもしていなくても敵の方を向く。
    // 攻撃中は向き直らない(振っている最中に体が回ると、攻撃の向きが読めなくなる)。
    if (m_lockOnEnabled && !sprinting && !movementLocked)
    {
        const float toTargetX = m_lockOnTargetPosition.x - m_srt.pos.x;
        const float toTargetZ = m_lockOnTargetPosition.z - m_srt.pos.z;
        if (toTargetX * toTargetX + toTargetZ * toTargetZ > 0.0001f)
            m_destrot.y = std::atan2(-toTargetX, -toTargetZ);
    }

    if (!movementLocked && CInputManager::GetInstance().IsKeyPressed(DIK_RIGHT))
    {// 左回転
        m_destrot.y = m_srt.rot.y - VALUE_ROTATE_MODEL;
        if (m_destrot.y < -PI)
        {
            m_destrot.y += PI * 2.0f;
        }
    }

    if (!movementLocked && CInputManager::GetInstance().IsKeyPressed(DIK_LEFT))
    {// 右回転
        m_destrot.y = m_srt.rot.y + VALUE_ROTATE_MODEL;
        if (m_destrot.y > PI)
        {
            m_destrot.y -= PI * 2.0f;
        }
    }

    // 目標角度と現在角度との差分を求める
    float diffrot = m_destrot.y - m_srt.rot.y;
    if (diffrot > PI)
    {
        diffrot -= PI * 2.0f;
    }
    if (diffrot < -PI)
    {
        diffrot += PI * 2.0f;
    }

    // 振り向き。以前は更新1回ごとに差分のRATE_ROTATE_MODEL(40%)ずつ回していたため、
    // fpsが違う機種では振り向きの速さが変わっていた。
    // 60Hzで1回あたり40%だった速さを保ったまま、経過時間に対する指数補間へ直す。
    // (60Hzのとき 1 - (1 - 0.4)^1 = 0.4 になり、従来と同じ見た目になる)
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

    /// 位置移動
    m_srt.pos += m_move;

    // 移動量に慣性をかける(減速率)

}

void player::draw(uint64_t dt) {

    // 平行移動
    Matrix4x4 tmtx;
    tmtx = Matrix4x4::CreateTranslation(m_srt.pos.x, m_srt.pos.y, 0);

    // Z軸回転
    Matrix4x4 rmtx;
    rmtx = Matrix4x4::CreateRotationZ(m_srt.rot.z);

    // ピボット処理
    Matrix4x4 pivotmtx1;
    Matrix4x4 pivotmtx2;
    pivotmtx1 = Matrix4x4::CreateTranslation(-m_srt.pivot.x, -m_srt.pivot.y, 0);
    pivotmtx2 = Matrix4x4::CreateTranslation(m_srt.pivot.x, m_srt.pivot.y, 0);

    // 拡大縮小
    Matrix4x4 smtx;
    smtx = Matrix4x4::CreateScale(m_srt.scale.x, m_srt.scale.y, m_srt.scale.z);

    // 行列
    Matrix4x4 mtx = smtx * pivotmtx1 * rmtx * pivotmtx2 * tmtx;

}

SRT player::getRenderSRT() const
{
    SRT renderSrt = m_srt;
    renderSrt.pos.y += m_visualGroundOffsetY;
    // ここで上下に揺らすのはやめた(2026-09-29)。
    // |sin|は折り返しで向きが急に変わるうえ、実際の足の運びとも合っていないため、
    // 歩きがかくついて見える原因になっていた。
    // 上下動はクリップの姿勢から接地の計算(GameScene)を通して出る。
    if (m_isKnockedBack)
    {
        // 飛ばされている間は上体を後ろへ反らせる。移動だけだと押されて滑っているように見え、
        // 「食らった」衝撃が伝わらない。
        // プレイヤーの正面は-Z方向。行ベクトル規約でX軸へ正の回転を加えると
        // 頭が+Z(後ろ)へ倒れる。モデルの原点は足元なので、足は地面から離れない。
        const float progress = std::clamp(
            m_knockbackTime / std::max(0.01f, m_knockbackSeconds), 0.0f, 1.0f);
        // 食らった瞬間に最大まで反り、飛ばされ終わるまでに戻す。
        const float lean = progress < 0.15f
            ? progress / 0.15f
            : 1.0f - (progress - 0.15f) / 0.85f;
        constexpr float KNOCKBACK_LEAN_RADIANS = 0.30f;
        renderSrt.rot.x += KNOCKBACK_LEAN_RADIANS * std::clamp(lean, 0.0f, 1.0f);
    }
    return renderSrt;
}

void player::applyKnockback(const Vector3& direction, float speed, float seconds)
{
    Vector3 horizontal(direction.x, 0.0f, direction.z);
    if (horizontal.LengthSquared() < 0.0001f)
    {
        // 敵と完全に重なっていて向きが決まらないときは、今向いている方の反対へ飛ばす。
        horizontal = Vector3(std::sinf(m_srt.rot.y), 0.0f, std::cosf(m_srt.rot.y));
    }
    horizontal.Normalize();

    m_isKnockedBack = true;
    m_knockbackTime = 0.0f;
    m_knockbackSeconds = seconds;
    m_knockbackSpeed = speed;
    m_knockbackDirection = horizontal;
    // 飛ばしてきた相手の方を向かせる。背中から飛ばされる向きにすると、
    // 何に飛ばされたのかが画面から読めない。
    // 正面は(-sin, -cos)なので、飛ばされる向きの逆を正面にするyawを求める。
    m_srt.rot.y = std::atan2(horizontal.x, horizontal.z);
    // 目標の向きも揃えておく。揃えないと、飛ばされ終わった直後に
    // 食らう前の向きへ振り向き直してしまう。
    m_destrot.y = m_srt.rot.y;
    // 回避中に食らった場合(無敵時間の外)は、回避を打ち切る。
    m_isDodging = false;
    m_dodgeTime = 0.0f;
    m_motionState = MotionState::Knockback;
}

bool player::isKnockedBack() const
{
    return m_isKnockedBack;
}

void player::applyRootMotion(const Vector3& worldDelta)
{
    m_pendingRootMotion += Vector3(worldDelta.x, 0.0f, worldDelta.z);
}

void player::setLockOnTarget(bool enabled, const Vector3& targetPosition)
{
    m_lockOnEnabled = enabled;
    m_lockOnTargetPosition = targetPosition;
}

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
    m_dodgeDirection = Vector3(0, 0, 0);
    m_isKnockedBack = false;
    m_knockbackTime = 0.0f;
}

void player::dispose() {

}
