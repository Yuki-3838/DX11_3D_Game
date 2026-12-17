//----------------------------------------------------------------------------
//! @file   EnemyFireball.h
//! @brief  敵が吐く火球の飛行・当たり判定・爆発と、その見た目
//! @detail 見た目は EffectBatch の炎・煙の画像（Kenney Particle Pack）を回しながら重ねて作ります。
//----------------------------------------------------------------------------
#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

#include "CombatAttackTable.h"
#include "EffectBatch.h"

//============================================================================
//! 敵が吐く火球。飛んでいく弾・着弾の爆発・吐く前に口に溜まる火をまとめて扱う
//! @detail 火球は敵の体から離れて飛ぶため、当たり判定を敵の攻撃の段階（OneVsOneCombat）には乗せられません。
//!         吐いた後、敵が隙に入っても火球は飛び続けます。そこで弾そのものに当たり判定を持たせ、着弾したかどうかをシーンへ返します。
//!         ダメージを入れる処理と画面を揺らす処理はシーン側で行います。
//!         狙いは吐いた瞬間のプレイヤーの足元で、飛んでいる間は追いかけません。吐く瞬間に横へずれれば外れます。
//!         見た目は次のとおりです。
//!         火球は、逆向きに回る2枚の炎と白熱した芯で、渦を巻いて燃えているように見せます。
//!         尾は、通った場所に炎を置き、炎が冷めると黒い煙に変わって昇っていきます。
//!         爆発は、閃光の後に十数個の炎の塊が飛び散り、冷めながら黒煙へ変わってちぎれて消えます。
//!         火の粉が弧を描いて飛び、床は橙に照らされ、焦げ跡が残ります。
//!         シーンの初期化時に Initialize、吐いた瞬間に Launch、予兆の間は毎フレーム SetMouthCharge、
//!         毎フレーム Update、描画時に Draw を呼びます。
//============================================================================
class EnemyFireball
{
public:
    //--------------------------------------------------------------
    //! 着弾したときの知らせ。シーンが火花・揺れ・ダメージを出すのに使う
    //--------------------------------------------------------------
    struct Impact
    {
        Vector3 position{};         //!< 爆発した位置
        Vector3 direction{};        //!< 火球が飛んでいた向き。プレイヤーを飛ばす向きに使う
        bool hitPlayer = false;     //!< 爆発にプレイヤーが巻き込まれたかどうか
    };

    //  板をまとめて描く EffectBatch を用意する。シーンの初期化時に1度呼ぶ
    void Initialize()
    {
        m_batch.Initialize(MAX_QUADS);
        m_initialized = true;
    }

    //  まだ飛んでいる火球のうち最初の1つの位置と速度を返す。自動のプレイヤーが、飛んでくる火球を見て避けるために使う
    //! @retval false 飛んでいる火球が無い
    bool GetFlyingBall(Vector3& position, Vector3& velocity) const
    {
        for (const Ball& ball : m_balls)
        {
            if (ball.exploded)
                continue;
            position = ball.position;
            velocity = ball.velocity;
            return true;
        }
        return false;
    }

    //  火球・炎・煙・爆発・火の粉・焦げ跡と口の火を全て消す
    void Clear()
    {
        m_balls.clear();
        m_puffs.clear();
        m_blasts.clear();
        m_blastPuffs.clear();
        m_sparks.clear();
        m_scorches.clear();
        m_mouthCharge = 0.0f;
    }

    //  火球を吐く。吐いた瞬間に1度呼ぶ
    //! @param  [in] mouth  口の位置（ワールド座標）
    //! @param  [in] target 狙う地面の位置（ワールド座標）。吐いた瞬間のプレイヤーの足元を渡す
    void Launch(const Vector3& mouth, const Vector3& target)
    {
        Vector3 direction = target - mouth;
        const float speed = Combat::EnemyFireballSpeedOf(direction.Length());
        if (direction.LengthSquared() < 0.0001f)
            direction = Vector3(0.0f, -1.0f, 0.0f);
        direction.Normalize();

        Ball ball;
        ball.position = mouth;
        ball.velocity = direction * speed;
        m_balls.push_back(ball);
        // 口の火は吐いたら消える
        m_mouthCharge = 0.0f;
    }

    //  吐く前に口に溜まる火を設定する。予兆の間、毎フレーム呼ぶ
    //! @param  [in] mouth  口の位置（ワールド座標）
    //! @param  [in] charge 溜まり具合（0 から 1）。0 なら出さない
    void SetMouthCharge(const Vector3& mouth, float charge)
    {
        m_mouthPosition = mouth;
        m_mouthCharge = std::clamp(charge, 0.0f, 1.0f);
    }

    //  火球と炎・煙・火の粉・焦げ跡を進め、着弾したものを events に積む。毎フレーム呼ぶ
    //! @param  [in]  deltaSeconds      前のフレームからの経過時間（秒）。0 以下なら何もしない
    //! @param  [in]  playerCenter      プレイヤーの体の中心（足元ではない）
    //! @param  [in]  playerRadius      プレイヤーの体の太さ
    //! @param  [in]  playerInvincible  無敵（前転・吹き飛ばし中）なら、巻き込まれても当たりにしない
    //! @param  [in]  groundY           地面の高さ。ここまで落ちたら爆発する
    //! @param  [out] events            着弾の知らせを積む先
    void Update(
        float deltaSeconds,
        const Vector3& playerCenter,
        float playerRadius,
        bool playerInvincible,
        float groundY,
        std::vector<Impact>& events)
    {
        if (deltaSeconds <= 0.0f)
            return;
        m_time += deltaSeconds;
        m_groundY = groundY;

        for (auto& ball : m_balls)
        {
            ball.age += deltaSeconds;
            ball.position += ball.velocity * deltaSeconds;

            // 尾を引く炎。進んだ距離で間隔を決め、通った場所へ消えていく炎の塊を置いていく
            // 時間で間隔を決めると、速い火球ほど炎の間が空き、尾が途切れて見える
            const float ballSpeed = ball.velocity.Length();
            ball.puffDistance += ballSpeed * deltaSeconds;
            while (ball.puffDistance >= PUFF_SPACING)
            {
                ball.puffDistance -= PUFF_SPACING;
                Puff puff;
                puff.position = ball.position - ball.velocity * (ball.puffDistance / ballSpeed) +
                    m_random.Direction() * (Combat::Tuning::ENEMY_FIREBALL_RADIUS * 0.4f);
                // 少しだけ上へ昇らせる。熱い煙は上へ流れる
                puff.velocity = Vector3(0.0f, 6.0f, 0.0f) + m_random.Direction() * 4.0f;
                puff.rotation = m_random.Range(0.0f, 6.28f);
                puff.spin = m_random.Range(-3.0f, 3.0f);
                puff.tex = Fx::Flame1 + static_cast<int>(m_random.Next01() * 3.0f) % 3;
                puff.smokeTex = m_random.Next01() < 0.5f ? Fx::SmokeSoft : Fx::SmokePuffy;
                m_puffs.push_back(puff);
            }

            // 着弾の条件: プレイヤーに触れた / 地面に落ちた / 飛びすぎた
            const float touchDistance = Combat::Tuning::ENEMY_FIREBALL_RADIUS + playerRadius;
            const bool touchedPlayer =
                (ball.position - playerCenter).LengthSquared() <= touchDistance * touchDistance;
            const bool touchedGround =
                ball.position.y <= groundY + Combat::Tuning::ENEMY_FIREBALL_RADIUS * 0.5f;
            if (!touchedPlayer && !touchedGround &&
                ball.age < Combat::Tuning::ENEMY_FIREBALL_LIFETIME)
            {
                continue;
            }

            ball.exploded = true;
            Impact impact;
            impact.position = ball.position;
            if (touchedGround)
                impact.position.y = groundY;
            impact.direction = ball.velocity;
            impact.direction.y = 0.0f;
            // 爆発に巻き込まれたか。地面で爆発しても、近くにいれば当たる
            // 高さは体の中心から測るので、足元の爆発でも届くよう半径に体の太さを足す
            const float blastReach =
                Combat::Tuning::ENEMY_FIREBALL_EXPLOSION_RADIUS + playerRadius;
            impact.hitPlayer = !playerInvincible &&
                (touchedPlayer ||
                 (impact.position - playerCenter).LengthSquared() <= blastReach * blastReach);
            // 寿命切れ(壁の外へ外れたもの)は爆発を見せずに消す
            if (touchedPlayer || touchedGround)
            {
                Blast blast;
                blast.position = impact.position;
                blast.rotation = m_random.Range(0.0f, 6.28f);
                blast.onGround = impact.position.y <= groundY + 0.5f;
                m_blasts.push_back(blast);
                SpawnBlastParticles(impact.position, blast.onGround);
                events.push_back(impact);
                // 地面で爆発したら焦げ跡を残す
                if (blast.onGround)
                {
                    if (m_scorches.size() >= MAX_SCORCHES)
                        m_scorches.erase(m_scorches.begin());
                    m_scorches.push_back({ Vector3(impact.position.x, groundY, impact.position.z),
                        m_random.Range(0.0f, 6.28f), 0.0f });
                }
            }
        }
        m_balls.erase(
            std::remove_if(m_balls.begin(), m_balls.end(),
                [](const Ball& b) { return b.exploded; }),
            m_balls.end());

        for (auto& puff : m_puffs)
        {
            puff.age += deltaSeconds;
            puff.position += puff.velocity * deltaSeconds;
            puff.rotation += puff.spin * deltaSeconds;
            // 炎が冷めて煙になったら、浮力で上へ昇る
            puff.velocity.y += 14.0f * deltaSeconds;
        }
        m_puffs.erase(
            std::remove_if(m_puffs.begin(), m_puffs.end(),
                [](const Puff& p) { return p.age >= PUFF_LIFETIME; }),
            m_puffs.end());

        // 爆発の炎の塊。勢いよく広がってから空気に止められ、冷めながら昇る
        for (auto& p : m_blastPuffs)
        {
            p.age += deltaSeconds;
            p.velocity *= std::exp(-BLAST_PUFF_DRAG * deltaSeconds);
            p.velocity.y += BLAST_PUFF_BUOYANCY * deltaSeconds;
            p.position += p.velocity * deltaSeconds;
            p.rotation += p.spin * deltaSeconds;
        }
        m_blastPuffs.erase(
            std::remove_if(m_blastPuffs.begin(), m_blastPuffs.end(),
                [](const BlastPuff& p) { return p.age >= p.lifetime; }),
            m_blastPuffs.end());

        // 飛び散る火の粉。重力で弧を描いて落ちる
        for (auto& s : m_sparks)
        {
            s.age += deltaSeconds;
            s.velocity *= std::exp(-SPARK_DRAG * deltaSeconds);
            s.velocity.y -= SPARK_GRAVITY * deltaSeconds;
            s.position += s.velocity * deltaSeconds;
            if (s.position.y < groundY + 0.3f && s.velocity.y < 0.0f)
            {
                // 床で跳ねて勢いを失う
                s.position.y = groundY + 0.3f;
                s.velocity.y *= -0.3f;
                s.velocity.x *= 0.5f;
                s.velocity.z *= 0.5f;
            }
        }
        m_sparks.erase(
            std::remove_if(m_sparks.begin(), m_sparks.end(),
                [](const Spark& s) { return s.age >= s.lifetime; }),
            m_sparks.end());

        for (auto& blast : m_blasts)
            blast.age += deltaSeconds;
        m_blasts.erase(
            std::remove_if(m_blasts.begin(), m_blasts.end(),
                [](const Blast& b) { return b.age >= BLAST_VISUAL_LIFETIME; }),
            m_blasts.end());

        for (auto& scorch : m_scorches)
            scorch.age += deltaSeconds;
        m_scorches.erase(
            std::remove_if(m_scorches.begin(), m_scorches.end(),
                [](const Scorch& s) { return s.age >= SCORCH_LIFETIME; }),
            m_scorches.end());
    }

    //  飛んでいる火球それぞれの位置を fn へ渡す。デバッグ表示に使う
    //! @param  [in] fn 火球の位置（const Vector3&）を受け取る関数
    template <typename Fn>
    void ForEachBall(Fn&& fn) const
    {
        for (const Ball& ball : m_balls)
            fn(ball.position);
    }

    //  床の焦げ跡と照り返し、炎・煙・爆発・火の粉を描く
    //! @param  [in] viewMatrix カメラのビュー行列
    void Draw(const Matrix4x4& viewMatrix)
    {
        if (!m_initialized)
            return;
        if (m_balls.empty() && m_puffs.empty() && m_blasts.empty() && m_scorches.empty() &&
            m_blastPuffs.empty() && m_sparks.empty() && m_mouthCharge <= 0.0f)
            return;

        const Color hot(1.0f, 0.90f, 0.62f, 1.0f);
        const Color flame(1.0f, 0.42f, 0.06f, 1.0f);
        const Color ember(0.70f, 0.12f, 0.02f, 1.0f);
        const Color soot(0.10f, 0.09f, 0.085f, 1.0f);
        const float R = Combat::Tuning::ENEMY_FIREBALL_RADIUS;
        const float BR = Combat::Tuning::ENEMY_FIREBALL_EXPLOSION_RADIUS;

        //---- 床に寝かせるもの ----
        // 焦げ跡と、炎に照らされた床。体に被らないよう深度を比べる
        m_batch.Begin(viewMatrix);
        for (const Scorch& scorch : m_scorches)
        {
            const float t = std::clamp(scorch.age / SCORCH_LIFETIME, 0.0f, 1.0f);
            const float fadeIn = std::min(1.0f, scorch.age / 0.15f);
            const float alpha = 0.75f * fadeIn * (1.0f - t * t);
            const float c = std::cos(scorch.rotation), s = std::sin(scorch.rotation);
            const float size = BR * 1.1f;
            const Vector3 ax = Vector3(c, 0.0f, s) * size;
            const Vector3 az = Vector3(-s, 0.0f, c) * size;
            const Vector3 center = scorch.position + Vector3(0.0f, 0.35f, 0.0f);
            m_batch.Flat(center, ax, az, Fx::WithAlpha(soot, alpha), { Fx::Scorch, 0.0f, 0.0f });
            // 焦げた直後は、焦げ跡がまだ赤く燃えている。まだらに欠けながら消える
            const float glow = std::max(0.0f, 1.0f - scorch.age / 2.0f);
            if (glow > 0.0f)
            {
                EffectBatch::Style embers{ Fx::Scorch, 1.0f, 0.3f };
                embers.glow = 1.2f;
                embers.erode = 1.0f - glow;
                embers.phase = scorch.rotation * 10.0f;
                m_batch.Flat(center + Vector3(0.0f, 0.05f, 0.0f), ax * 0.8f, az * 0.8f,
                    Fx::WithAlpha(ember, glow * 1.0f), embers);
            }
        }
        // 炎に照らされた床。光源を置く代わりに、床へ橙の光を寝かせて「まわりが照らされている」ように見せる
        const auto groundLight = [&](const Vector3& source, float radius, float strength)
        {
            const float height = source.y - m_groundY;
            if (strength <= 0.0f || height > radius)
                return;
            // 高いほど床に届く光は弱く、広く
            const float falloff = 1.0f - std::max(0.0f, height) / radius;
            const float r = radius * (1.0f + 0.4f * (1.0f - falloff));
            const Vector3 center(source.x, m_groundY + 0.4f, source.z);
            m_batch.Flat(center, Vector3(r, 0.0f, 0.0f), Vector3(0.0f, 0.0f, r),
                Fx::WithAlpha(Color(1.0f, 0.45f, 0.10f, 1.0f), strength * falloff * falloff),
                { Fx::Glow, GROUND_LIGHT_ADDITIVE, 0.0f, 0.1f });
        };
        for (const Ball& ball : m_balls)
            groundLight(ball.position, R * 9.0f, 0.45f);
        for (const Blast& blast : m_blasts)
        {
            const float t = std::clamp(blast.age / 0.9f, 0.0f, 1.0f);
            groundLight(blast.position + Vector3(0.0f, BR * 0.3f, 0.0f), BR * 3.2f, 0.55f * (1.0f - t) * (1.0f - t));
        }
        if (m_mouthCharge > 0.0f)
            groundLight(m_mouthPosition, R * 10.0f, 0.35f * m_mouthCharge);
        m_batch.Flush(true);

        //---- 炎・煙 ----
        // 深度を比べない。体の陰で炎が欠けると火球が見えなくなるため
        m_batch.Begin(viewMatrix);

        // 揺らぎ。炎の大きさを少しずつ変えて、燃えている感じを出す
        const auto flicker = [this](float phase)
        {
            return 1.0f + 0.12f * std::sin(m_time * 31.0f + phase) +
                0.07f * std::sin(m_time * 53.0f + phase * 1.7f);
        };
        // 炎の描き方。画像を揺らめかせ、強くにじませる
        const auto fireStyle = [this](int tex, float heat, float phase, float erode, float additive = FLAME_ADDITIVE)
        {
            EffectBatch::Style style{ tex, additive, heat };
            style.glow = 0.9f;
            style.distort = 0.07f;
            style.phase = phase + m_time * 2.5f;
            style.erode = erode;
            return style;
        };
        // 煙の描き方。光らず、うねりながらちぎれて消える
        const auto smokeStyle = [this](int tex, float phase, float erode)
        {
            EffectBatch::Style style{ tex, 0.0f, 0.0f };
            style.glow = 0.0f;
            style.distort = 0.04f;
            style.phase = phase + m_time * 0.8f;
            style.erode = erode;
            return style;
        };

        //---- 口に溜まる火（吐く前の合図） ----
        // 溜まるほど大きく明るくなり、まわりの空気を吸い込む渦が回る
        if (m_mouthCharge > 0.0f)
        {
            const float c = m_mouthCharge;
            const float size = (1.0f + 3.4f * c) * flicker(0.0f);
            EffectBatch::Style swirl{ Fx::Swirl, 1.0f, 0.3f };
            swirl.glow = 0.8f;
            m_batch.Sprite(m_mouthPosition, size * 3.2f, -m_time * 6.0f,
                Fx::WithAlpha(flame, 0.55f * c), swirl);
            m_batch.Sprite(m_mouthPosition, size * 2.6f, 0.0f,
                Fx::WithAlpha(flame, 0.45f * c), { Fx::Glow, 1.0f, 0.0f });
            m_batch.Sprite(m_mouthPosition, size * 1.6f, m_time * 4.0f,
                Fx::WithAlpha(hot, 0.95f * c), fireStyle(Fx::Fire, 0.6f, 0.0f, 0.0f));
            m_batch.Sprite(m_mouthPosition, size * 1.2f, 0.0f,
                Fx::WithAlpha(hot, 0.9f * c * c), { Fx::Flare, 1.0f, 1.0f, 2.0f });
        }

        //---- 尾を引く炎 ----
        // 出た直後は炎、半分を過ぎると黒い煙に入れ替わって昇っていく。どちらもちぎれながら消える
        for (const Puff& puff : m_puffs)
        {
            const float t = std::clamp(puff.age / PUFF_LIFETIME, 0.0f, 1.0f);
            const float seed = puff.rotation * 7.0f;
            // 煙(先に積む。遠い順に並べ替えるが、同じ場所では炎が手前に来るように)
            {
                const float smokeT = std::clamp((t - 0.25f) / 0.75f, 0.0f, 1.0f);
                const float a = 0.55f * std::min(1.0f, smokeT * 4.0f);
                m_batch.Sprite(puff.position, R * (1.2f + 2.2f * smokeT), puff.rotation * 0.5f,
                    Fx::WithAlpha(Fx::Lerp(Color(0.30f, 0.20f, 0.14f, 1.0f), soot, smokeT * 2.0f), a),
                    smokeStyle(puff.smokeTex, seed, smokeT * smokeT));
            }
            {
                const float flameT = std::clamp(t / 0.45f, 0.0f, 1.0f);
                const float a = 1.0f - flameT * flameT;
                m_batch.Sprite(puff.position, R * (1.0f + 1.0f * flameT), puff.rotation,
                    Fx::WithAlpha(Fx::Lerp(flame, ember, flameT), a),
                    fireStyle(puff.tex, 0.4f * (1.0f - flameT), seed, flameT * 0.9f));
            }
        }

        //---- 火球本体 ----
        for (std::size_t i = 0; i < m_balls.size(); ++i)
        {
            const Ball& ball = m_balls[i];
            const float f = flicker(static_cast<float>(i) * 2.1f);
            const float spin = m_time * 9.0f + static_cast<float>(i);
            m_batch.Sprite(ball.position, R * 3.4f * f, 0.0f,
                Fx::WithAlpha(flame, 0.30f), { Fx::Glow, 1.0f, 0.0f, 1.0f });
            m_batch.Sprite(ball.position, R * 2.2f * f, spin,
                Fx::WithAlpha(flame, 0.95f), fireStyle(Fx::Flame2, 0.4f, static_cast<float>(i) * 13.0f, 0.0f));
            m_batch.Sprite(ball.position, R * 1.9f * f, -spin * 1.3f,
                Fx::WithAlpha(Fx::Lerp(flame, hot, 0.4f), 0.95f), fireStyle(Fx::Fire, 0.6f, static_cast<float>(i) * 7.0f, 0.0f));
            m_batch.Sprite(ball.position, R * 1.0f, 0.0f,
                Fx::WithAlpha(hot, 0.9f), { Fx::Flare, 1.0f, 1.0f, 1.2f });
        }

        //---- 着弾の爆発 ----
        for (const Blast& blast : m_blasts)
        {
            const float age = blast.age;
            // 地面から少し浮かせる。爆発の中心が地面の高さだと、下半分が床に隠れたように見える
            const Vector3 center = blast.position + Vector3(0.0f, BR * 0.35f, 0.0f);

            // 1. 閃光(0〜0.12秒)。画面ごと白く光ったように強くにじませる
            {
                const float t = std::clamp(age / 0.12f, 0.0f, 1.0f);
                const float a = (1.0f - t) * (1.0f - t);
                m_batch.Sprite(center, BR * (1.2f + 0.6f * t), blast.rotation,
                    Fx::WithAlpha(hot, a * 0.8f), { Fx::BurstStar, 1.0f, 0.6f, 1.2f });
                m_batch.Sprite(center, BR * 2.0f, 0.0f,
                    Fx::WithAlpha(flame, 0.40f * a), { Fx::Glow, 1.0f, 0.0f, 1.0f });
            }
            // 2. 芯の火の玉(0〜0.3秒)。炎の塊(下の粒)が広がる前の、ひとかたまりの火
            {
                const float t = std::clamp(age / 0.30f, 0.0f, 1.0f);
                const float grow = Fx::EaseOut(t, 3.0f);
                m_batch.Sprite(center, BR * (0.5f + 0.7f * grow), blast.rotation,
                    Fx::WithAlpha(Fx::Lerp(hot, flame, t), 1.0f - t),
                    fireStyle(Fx::Fire, 0.5f * (1.0f - t), blast.rotation * 5.0f, t * 0.8f, BLAST_FIRE_ADDITIVE));
            }
            // 3. 地面を走る衝撃の輪(地面で爆発したときだけ)
            if (blast.onGround)
            {
                const float t = std::clamp(age / 0.35f, 0.0f, 1.0f);
                const float r = BR * (0.3f + 1.8f * Fx::EaseOut(t));
                m_batch.Flat(blast.position + Vector3(0.0f, 0.6f, 0.0f),
                    Vector3(r, 0.0f, 0.0f), Vector3(0.0f, 0.0f, r),
                    Fx::WithAlpha(flame, 0.7f * (1.0f - t) * (1.0f - t)), { Fx::RingSoft, 1.0f, 0.4f, 0.6f });
                // 巻き上がる砂。輪と一緒に外へ広がる低い土煙
                const float dustT = std::clamp(age / 1.1f, 0.0f, 1.0f);
                const float dr = BR * (0.6f + 1.6f * Fx::EaseOut(dustT, 2.5f));
                m_batch.Flat(blast.position + Vector3(0.0f, 1.2f + 2.0f * dustT, 0.0f),
                    Vector3(dr, 0.0f, 0.0f), Vector3(0.0f, 0.0f, dr),
                    Fx::WithAlpha(Color(0.62f, 0.52f, 0.40f, 1.0f), 0.5f * (1.0f - dustT)),
                    smokeStyle(Fx::SmokeRing, blast.rotation * 3.0f, dustT));
            }
            // 4. 立ち昇る黒煙(0.2〜1.6秒)。炎の塊が煙へ変わった後に残る、大きな煙の柱
            {
                const float t = std::clamp((age - 0.2f) / (BLAST_VISUAL_LIFETIME - 0.2f), 0.0f, 1.0f);
                if (age > 0.2f)
                {
                    const float a = 0.5f * std::min(1.0f, t * 5.0f);
                    const Vector3 rise(0.0f, BR * 1.6f * Fx::EaseOut(t, 2.0f), 0.0f);
                    m_batch.Sprite(center + rise, BR * (0.8f + 0.9f * Fx::EaseOut(t, 2.0f)), -blast.rotation - t,
                        Fx::WithAlpha(soot, a), smokeStyle(Fx::SmokePuffy, blast.rotation * 9.0f, t));
                }
            }
        }

        // 爆発の炎の塊。白熱→橙→赤→黒煙と冷めながら、ちぎれて消える
        for (const BlastPuff& p : m_blastPuffs)
        {
            const float t = std::clamp(p.age / p.lifetime, 0.0f, 1.0f);
            const float size = p.size * (0.55f + 0.9f * Fx::EaseOut(t, 2.5f));
            // 煙になった姿(後半)。炎と同じ場所に、少し大きく
            const float smokeT = std::clamp((t - 0.30f) / 0.70f, 0.0f, 1.0f);
            if (smokeT > 0.0f)
            {
                m_batch.Sprite(p.position, size * 1.15f, p.rotation * 0.6f,
                    Fx::WithAlpha(Fx::Lerp(Color(0.28f, 0.17f, 0.11f, 1.0f), soot, smokeT), 0.6f * std::min(1.0f, smokeT * 3.0f)),
                    smokeStyle(p.smokeTex, p.seed, smokeT * smokeT * 0.9f + 0.1f * smokeT));
            }
            // 炎の姿(前半)
            const float fireT = std::clamp(t / 0.55f, 0.0f, 1.0f);
            if (fireT < 1.0f)
            {
                Color tint = fireT < 0.3f
                    ? Fx::Lerp(Fx::Lerp(hot, flame, 0.7f), flame, fireT / 0.3f)
                    : Fx::Lerp(flame, ember, (fireT - 0.3f) / 0.7f);
                m_batch.Sprite(p.position, size, p.rotation,
                    Fx::WithAlpha(tint, 1.0f - fireT * fireT),
                    fireStyle(p.tex, 0.3f * (1.0f - fireT), p.seed, fireT * 0.85f, BLAST_FIRE_ADDITIVE));
            }
        }

        // 火の粉。速さの向きへ伸ばした光の筋にする
        for (const Spark& s : m_sparks)
        {
            const float t = std::clamp(s.age / s.lifetime, 0.0f, 1.0f);
            const float a = 1.0f - t * t;
            const Color tint = Fx::Lerp(hot, flame, std::min(1.0f, t * 2.0f));
            const Vector3 tail = s.position - s.velocity * SPARK_STREAK_SECONDS;
            EffectBatch::Style streak{ Fx::Streak, 1.0f, 0.8f };
            streak.glow = 1.8f;
            m_batch.Stretched(tail, s.position, s.width, Fx::WithAlpha(tint, a), streak);
        }

        m_batch.Flush(false);
    }

private:
    //--------------------------------------------------------------
    //! 飛んでいる火球
    //--------------------------------------------------------------
    struct Ball
    {
        Vector3 position{};         //!< 位置（ワールド座標）
        Vector3 velocity{};         //!< 速度
        float age = 0.0f;           //!< 吐いてからの時間（秒）
        float puffDistance = 0.0f;  //!< 尾の炎を置いてから進んだ距離
        bool exploded = false;      //!< 着弾して消すかどうか
    };

    //--------------------------------------------------------------
    //! 火球の尾に置く炎。冷めると黒い煙になって昇る
    //--------------------------------------------------------------
    struct Puff
    {
        Vector3 position{};             //!< 位置（ワールド座標）
        Vector3 velocity{};             //!< 速度
        float age = 0.0f;               //!< 置いてからの時間（秒）
        float rotation = 0.0f;          //!< 画面内での回転（ラジアン）
        float spin = 0.0f;              //!< 回転の速さ（ラジアン毎秒）
        int tex = Fx::Flame1;           //!< 炎の画像
        int smokeTex = Fx::SmokeSoft;   //!< 煙の画像
    };

    //--------------------------------------------------------------
    //! 着弾の爆発の見た目
    //--------------------------------------------------------------
    struct Blast
    {
        Vector3 position{};         //!< 爆発した位置（ワールド座標）
        float age = 0.0f;           //!< 爆発してからの時間（秒）
        float rotation = 0.0f;      //!< 画像の回転（ラジアン）
        bool onGround = false;      //!< 地面で爆発したかどうか
    };

    //--------------------------------------------------------------
    //! 地面に残る焦げ跡
    //--------------------------------------------------------------
    struct Scorch
    {
        Vector3 position{};         //!< 位置（ワールド座標）。高さは地面
        float rotation = 0.0f;      //!< 地面の上での回転（ラジアン）
        float age = 0.0f;           //!< 焦げてからの時間（秒）
    };

    //--------------------------------------------------------------
    //! 爆発で飛び散る炎の塊。冷めると同じ場所で煙になる
    //--------------------------------------------------------------
    struct BlastPuff
    {
        Vector3 position{};             //!< 位置（ワールド座標）
        Vector3 velocity{};             //!< 速度
        float age = 0.0f;               //!< 飛び出してからの時間（秒）
        float lifetime = 1.0f;          //!< 消えるまでの時間（秒）
        float rotation = 0.0f;          //!< 画面内での回転（ラジアン）
        float spin = 0.0f;              //!< 回転の速さ（ラジアン毎秒）
        float size = 1.0f;              //!< 大きさ
        float seed = 0.0f;              //!< 模様をずらす値。塊ごとに変える
        int tex = Fx::Flame1;           //!< 炎の画像
        int smokeTex = Fx::SmokePuffy;  //!< 煙の画像
    };

    //--------------------------------------------------------------
    //! 爆発で飛び散る火の粉
    //--------------------------------------------------------------
    struct Spark
    {
        Vector3 position{};         //!< 位置（ワールド座標）
        Vector3 velocity{};         //!< 速度
        float age = 0.0f;           //!< 飛び出してからの時間（秒）
        float lifetime = 1.0f;      //!< 消えるまでの時間（秒）
        float width = 0.3f;         //!< 光の筋の幅の半分
    };

    //  爆発の炎の塊と火の粉を出す。塊ごとに向き・速さ・大きさを変えて、もこもこした火の玉にする
    //! @param  [in] position   爆発した位置（ワールド座標）
    //! @param  [in] onGround   地面で爆発したかどうか。true なら炎の塊を下へは広げない
    void SpawnBlastParticles(const Vector3& position, bool onGround)
    {
        const float BR = Combat::Tuning::ENEMY_FIREBALL_EXPLOSION_RADIUS;
        const Vector3 center = position + Vector3(0.0f, BR * 0.3f, 0.0f);
        for (int i = 0; i < BLAST_PUFF_COUNT; ++i)
        {
            if (m_blastPuffs.size() >= MAX_BLAST_PUFFS)
                break;
            Vector3 dir = m_random.Direction();
            // 地面で爆発したら、下へは広がらず横と上へ
            if (onGround)
                dir.y = std::abs(dir.y) * 0.8f + 0.15f;
            dir.Normalize();
            BlastPuff p;
            p.position = center + dir * (BR * m_random.Range(0.05f, 0.25f));
            p.velocity = dir * (BR * m_random.Range(2.2f, 4.6f));
            p.lifetime = m_random.Range(0.75f, 1.25f);
            p.rotation = m_random.Range(0.0f, 6.28f);
            p.spin = m_random.Range(-2.0f, 2.0f);
            p.size = BR * m_random.Range(0.38f, 0.62f);
            p.seed = m_random.Range(0.0f, 100.0f);
            p.tex = Fx::Flame1 + i % 3;
            p.smokeTex = (i % 2 == 0) ? Fx::SmokePuffy : Fx::SmokeSoft;
            m_blastPuffs.push_back(p);
        }
        for (int i = 0; i < SPARK_COUNT; ++i)
        {
            if (m_sparks.size() >= MAX_SPARKS)
                break;
            Vector3 dir = m_random.Direction();
            dir.y = std::abs(dir.y) + 0.35f;
            dir.Normalize();
            Spark s;
            s.position = center + dir * (BR * 0.2f);
            s.velocity = dir * m_random.Range(70.0f, 150.0f);
            s.lifetime = m_random.Range(0.5f, 1.1f);
            s.width = m_random.Range(0.25f, 0.5f);
            m_sparks.push_back(s);
        }
    }

    //--------------------------------------------------------------
    //! @name 数の上限と動き
    //--------------------------------------------------------------
    //!@{

    //! 1回の描画で積める板の最大数。火球数個、尾の炎と煙（火球1つあたり最大で約70個×2枚）、爆発の塊と火の粉、焦げ跡の分
    static constexpr std::size_t MAX_QUADS = 1024;

    static constexpr int BLAST_PUFF_COUNT = 16;             //!< 1回の爆発で出す炎の塊の数
    static constexpr std::size_t MAX_BLAST_PUFFS = 96;      //!< 炎の塊の最大数
    static constexpr float BLAST_PUFF_DRAG = 4.5f;          //!< 炎の塊が空気で止まる速さ
    static constexpr float BLAST_PUFF_BUOYANCY = 14.0f;     //!< 炎の塊が昇る加速度
    static constexpr int SPARK_COUNT = 28;                  //!< 1回の爆発で出す火の粉の数
    static constexpr std::size_t MAX_SPARKS = 160;          //!< 火の粉の最大数
    static constexpr float SPARK_DRAG = 1.6f;               //!< 火の粉が空気で止まる速さ
    static constexpr float SPARK_GRAVITY = 140.0f;          //!< 火の粉が落ちる加速度

    //! 火の粉の筋の長さ。この秒数ぶん前の位置まで伸ばす
    static constexpr float SPARK_STREAK_SECONDS = 0.035f;

    static constexpr std::size_t MAX_SCORCHES = 6;          //!< 焦げ跡の最大数。超えたら古いものから消す
    static constexpr float PUFF_SPACING = 2.5f;             //!< 尾の炎を置く間隔（長さ）。火球の半径 4 より短くし、隣の炎と重ねる
    static constexpr float PUFF_LIFETIME = 0.90f;           //!< 尾の炎が消えるまでの時間（秒）

    //! 爆発の見た目が黒煙まで含めて消えるまでの時間（秒）。当たり判定は着弾の瞬間だけなので関係しない
    static constexpr float BLAST_VISUAL_LIFETIME = 1.6f;

    static constexpr float SCORCH_LIFETIME = 6.0f;          //!< 焦げ跡が消えるまでの時間（秒）

    //!@}
    //--------------------------------------------------------------
    //! @name 加算の度合い（1 は加算、0 は半透明）
    //--------------------------------------------------------------
    //!@{

    //! 炎の加算の度合い。1 だと明るい砂の床の上で白く飛び、炎の形も色も消えるため、
    //! 半分ほど背景を隠す半透明にして、昼の屋外でも橙の炎として見えるようにする
    static constexpr float FLAME_ADDITIVE = 0.55f;

    //! 炎に照らされた床の光の加算の度合い。明るい砂の床へそのまま足すと黄白く飛ぶだけなので、
    //! 半分以上を半透明にして、床の色を橙に近づける
    static constexpr float GROUND_LIGHT_ADDITIVE = 0.35f;

    //! 爆発の炎の塊の加算の度合い。十数枚が重なるため、FLAME_ADDITIVE のままだと真っ白な塊になるため、
    //! 大半を半透明にして、橙の炎の重なりに見せる
    static constexpr float BLAST_FIRE_ADDITIVE = 0.25f;

    //!@}
    //--------------------------------------------------------------
    //! @name 描画と乱数
    //--------------------------------------------------------------
    //!@{

    EffectBatch m_batch;    //!< 炎・煙・火の粉の板をまとめて描く
    Fx::Random m_random;    //!< 向き・大きさをばらつかせる乱数

    //!@}
    //--------------------------------------------------------------
    //! @name 飛んでいるもの・残っているもの
    //--------------------------------------------------------------
    //!@{

    std::vector<Ball> m_balls;              //!< 飛んでいる火球
    std::vector<Puff> m_puffs;              //!< 尾の炎
    std::vector<Blast> m_blasts;            //!< 爆発
    std::vector<Scorch> m_scorches;         //!< 焦げ跡
    std::vector<BlastPuff> m_blastPuffs;    //!< 爆発の炎の塊
    std::vector<Spark> m_sparks;            //!< 火の粉

    //!@}
    //--------------------------------------------------------------
    //! @name 状態
    //--------------------------------------------------------------
    //!@{

    float m_groundY = 0.0f;         //!< 最後の Update で受け取った地面の高さ
    Vector3 m_mouthPosition{};      //!< 口の位置（ワールド座標）
    float m_mouthCharge = 0.0f;     //!< 口の火の溜まり具合（0 から 1）
    float m_time = 0.0f;            //!< Update で進めた合計時間（秒）。炎の揺らぎに使う
    bool m_initialized = false;     //!< Initialize を終えたかどうか

    //!@}
};
