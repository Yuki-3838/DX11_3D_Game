#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

#include "EffectBatch.h"

/**
 * @class HitEffect
 * @brief 命中した点に出す、閃光・斬撃の跡・衝撃の輪・火花・火の粉・煙。
 *
 * @details
 * **特定の武器やキャラクターに依存しない。**
 * 必要なのは「当たったワールド座標」と「弾く向き」だけなので、
 * プレイヤーの剣・敵の攻撃・別のモデルへ差し替えた武器、どれにも同じものを使える。
 *
 * 1回の命中は、時間差のある層を重ねて作る(格闘ゲームやアクションゲームのヒット演出の定番)。
 *  1. 0〜0.1秒  … 白い閃光と光条の星。「当たった」瞬間を一番明るく見せる。
 *  2. 0〜0.2秒  … 刃の向きに沿った三日月の斬撃跡と、広がる衝撃の輪。
 *  3. 0〜0.5秒  … 筋を引いて飛ぶ火花(重力と空気抵抗で弧を描いて落ちる)。
 *  4. 0〜0.9秒  … ゆっくり漂って消える火の粉と、薄い煙。余韻を残す。
 *
 * 画像は EffectBatch のテクスチャ配列(Kenney Particle Pack)から選ぶ。
 *
 * 使い方:
 *   Initialize()               … シーンの初期化時に1度
 *   Spawn(position, direction) … 命中したフレームに1度
 *   Update(deltaSeconds)       … 毎フレーム
 *   Draw(viewMatrix)           … 描画時
 */
class HitEffect
{
public:
    /// 当たり方。斬撃は三日月の跡を出し、打撃(爆発・体当たり)は代わりに破片と煙を多めに出す。
    enum class Kind
    {
        Slash,
        Impact,
    };

    void Initialize(std::size_t maxSparks = 96)
    {
        m_maxSparks = std::max<std::size_t>(maxSparks, 1) * 2;
        m_sparks.clear();
        m_sparks.reserve(m_maxSparks);
        m_bursts.clear();
        m_smokes.clear();
        // 火花1つ=筋と光の2枚。閃光は1回あたり最大7枚。煙は1枚ずつ。
        m_batch.Initialize(m_maxSparks * 2 + MAX_BURSTS * 8 + MAX_SMOKES + 16);
        m_initialized = true;
    }

    void Clear()
    {
        m_sparks.clear();
        m_bursts.clear();
        m_smokes.clear();
    }

    /**
     * @brief 命中点から火花と閃光を出す。
     * @param position 当たったワールド座標。
     * @param direction 主に飛ばしたい向き(刃の進行方向など)。正規化不要。
     * @param count 火花の本数。
     * @param scale 大きさの倍率。強い攻撃ほど大きくする。
     * @param kind 斬撃か打撃か。
     */
    void Spawn(
        const Vector3& position,
        const Vector3& direction,
        int count = 34,
        float scale = 1.0f,
        Kind kind = Kind::Slash)
    {
        if (!m_initialized)
            return;

        Vector3 mainDir = direction;
        if (mainDir.LengthSquared() < 0.0001f)
            mainDir = Vector3(0.0f, 1.0f, 0.0f);
        mainDir.Normalize();

        if (m_bursts.size() >= MAX_BURSTS)
            m_bursts.erase(m_bursts.begin());
        Burst burst;
        burst.position = position;
        burst.direction = mainDir;
        burst.scale = scale;
        burst.kind = kind;
        burst.rotation = m_random.Range(0.0f, 6.2831853f);
        m_bursts.push_back(burst);

        // --- 火花 ---
        for (int i = 0; i < count; ++i)
        {
            if (m_sparks.size() >= m_maxSparks)
                m_sparks.erase(m_sparks.begin());

            // 主方向へ寄せつつ、全方向へも散らす。一方向へ揃えすぎると噴射に見える。
            Vector3 velocity = mainDir * m_random.Range(0.6f, 1.6f) + m_random.Direction() * 1.1f;
            if (velocity.LengthSquared() < 0.0001f)
                velocity = mainDir;
            velocity.Normalize();

            // 速さと寿命に大きな差をつける。揃っていると花火の球のように見える。
            const float r = m_random.Next01();
            const float speedRatio = 0.30f + r * r * 1.9f;
            Spark spark;
            spark.position = position;
            spark.velocity = velocity * (BURST_SPEED * speedRatio * scale);
            spark.lifetime = m_random.Range(0.20f, 0.50f);
            spark.width = m_random.Range(0.35f, 0.60f) * scale;
            spark.streak = m_random.Range(0.045f, 0.075f); // 速さ×この秒数ぶん尾を引く
            m_sparks.push_back(spark);
        }

        // --- 漂う火の粉 ---(遅く、長く残る。重力も弱い)
        const int embers = std::max(3, count / 3);
        for (int i = 0; i < embers; ++i)
        {
            if (m_sparks.size() >= m_maxSparks)
                m_sparks.erase(m_sparks.begin());
            Spark ember;
            ember.position = position + m_random.Direction() * (1.5f * scale);
            ember.velocity = (mainDir * 0.4f + m_random.Direction()) * (BURST_SPEED * 0.22f * scale);
            ember.lifetime = m_random.Range(0.45f, 0.95f);
            ember.width = m_random.Range(0.18f, 0.35f) * scale;
            ember.streak = 0.0f;
            ember.ember = true;
            ember.phase = m_random.Range(0.0f, 6.28f);
            m_sparks.push_back(ember);
        }

        // --- 煙 ---(打撃は多め。斬撃は薄く1〜2個で、余韻だけ)
        const int smokes = kind == Kind::Impact ? 6 : 1;
        for (int i = 0; i < smokes; ++i)
        {
            if (m_smokes.size() >= MAX_SMOKES)
                m_smokes.erase(m_smokes.begin());
            Smoke smoke;
            smoke.position = position + m_random.Direction() * (2.0f * scale);
            smoke.velocity = (mainDir * 0.5f + m_random.Direction() * 0.6f + Vector3(0, 0.5f, 0)) *
                (kind == Kind::Impact ? 26.0f : 12.0f) * scale;
            smoke.size = m_random.Range(5.0f, 8.0f) * scale * (kind == Kind::Impact ? 1.4f : 1.0f);
            smoke.lifetime = m_random.Range(0.6f, 1.0f);
            smoke.rotation = m_random.Range(0.0f, 6.28f);
            smoke.spin = m_random.Range(-1.2f, 1.2f);
            smoke.tex = (i % 2 == 0) ? Fx::SmokeSoft : Fx::SmokeWisp;
            smoke.alpha = kind == Kind::Impact ? 0.50f : 0.12f;
            m_smokes.push_back(smoke);
        }
    }

    void Update(float deltaSeconds)
    {
        if (deltaSeconds <= 0.0f)
            return;
        m_time += deltaSeconds;

        for (auto& burst : m_bursts)
            burst.age += deltaSeconds;
        m_bursts.erase(std::remove_if(m_bursts.begin(), m_bursts.end(),
            [](const Burst& b) { return b.age >= BURST_LIFETIME; }), m_bursts.end());

        for (auto& spark : m_sparks)
        {
            spark.age += deltaSeconds;
            spark.position += spark.velocity * deltaSeconds;
            // 空気抵抗で減速させる。等速で飛ぶと直線的で作り物に見える。
            const float drag = spark.ember ? EMBER_DRAG : DRAG;
            spark.velocity *= std::exp(-drag * deltaSeconds);
            spark.velocity.y -= (spark.ember ? EMBER_GRAVITY : GRAVITY) * deltaSeconds;
        }
        m_sparks.erase(std::remove_if(m_sparks.begin(), m_sparks.end(),
            [](const Spark& s) { return s.age >= s.lifetime; }), m_sparks.end());

        for (auto& smoke : m_smokes)
        {
            smoke.age += deltaSeconds;
            smoke.velocity *= std::exp(-2.5f * deltaSeconds);
            smoke.velocity.y += 6.0f * deltaSeconds;
            smoke.position += smoke.velocity * deltaSeconds;
            smoke.rotation += smoke.spin * deltaSeconds;
        }
        m_smokes.erase(std::remove_if(m_smokes.begin(), m_smokes.end(),
            [](const Smoke& s) { return s.age >= s.lifetime; }), m_smokes.end());
    }

    bool IsEmpty() const
    {
        return m_sparks.empty() && m_bursts.empty() && m_smokes.empty();
    }

    /**
     * @brief 描画する。
     * @param viewMatrix カメラのビュー行列。板をカメラへ正対させるために使う。
     */
    void Draw(const Matrix4x4& viewMatrix)
    {
        if (!m_initialized || IsEmpty())
            return;

        m_batch.Begin(viewMatrix);
        const Vector3 right = m_batch.CameraRight();
        const Vector3 up = m_batch.CameraUp();

        const Color white(1.0f, 1.0f, 1.0f, 1.0f);
        const Color hot(1.0f, 0.88f, 0.55f, 1.0f);
        const Color orange(1.0f, 0.52f, 0.14f, 1.0f);
        const Color red(0.80f, 0.16f, 0.04f, 1.0f);

        // --- 煙 ---(光らないので半透明。遠い順に並べて描く。うねりながら、ちぎれて消える)
        for (const Smoke& smoke : m_smokes)
        {
            const float t = std::clamp(smoke.age / smoke.lifetime, 0.0f, 1.0f);
            const float size = smoke.size * (0.6f + 0.9f * Fx::EaseOut(t, 2.0f));
            const float alpha = smoke.alpha * std::min(1.0f, t * 6.0f) * (1.0f - t * 0.5f);
            // 出たばかりは火で照らされて橙がかり、すぐ灰色へ。
            const Color tint = Fx::Lerp(Color(0.55f, 0.40f, 0.30f, 1.0f), Color(0.32f, 0.31f, 0.30f, 1.0f), t * 3.0f);
            EffectBatch::Style style{ smoke.tex, 0.0f, 0.0f };
            style.erode = t;
            style.distort = 0.04f;
            style.phase = smoke.rotation * 11.0f + m_time * 0.7f;
            m_batch.Sprite(smoke.position, size, smoke.rotation, Fx::WithAlpha(tint, alpha), style);
        }

        // --- 閃光・斬撃跡・衝撃の輪 ---
        for (const Burst& b : m_bursts)
        {
            const float s = b.scale;
            const float age = b.age;

            // 外側のにじむ光(橙)。まわりの空気が熱を持ったように見せる。
            // にじみ(EffectGlow)が広がりを足すので、板そのものは控えめにする。
            {
                const float t = std::clamp(age / 0.22f, 0.0f, 1.0f);
                m_batch.Sprite(b.position, (5.0f + 4.0f * t) * s, 0.0f,
                    Fx::WithAlpha(orange, 0.25f * (1.0f - t) * (1.0f - t)), { Fx::Glow, 1.0f, 0.0f, 1.0f });
            }
            // 白い芯の閃光。最初の数フレームだけ光る。
            // 大きく強くすると、にじみと重なって白い塊になり、斬撃の跡が隠れた(撮影で確認)。
            // 火球の爆発など打撃のときは爆発側にも閃光があるので、さらに控えめにする。
            {
                const float flash = b.kind == Kind::Impact ? 0.45f : 0.8f;
                const float t = std::clamp(age / 0.08f, 0.0f, 1.0f);
                const float a = (1.0f - t) * (1.0f - t) * flash;
                m_batch.Sprite(b.position, (5.5f - 1.5f * t) * s, b.rotation,
                    Fx::WithAlpha(white, a), { Fx::Flare, 1.0f, 1.0f, 1.0f });
                m_batch.Sprite(b.position, (4.5f + 3.0f * t) * s, b.rotation * 0.5f,
                    Fx::WithAlpha(hot, a * 0.8f), { Fx::BurstStar, 1.0f, 0.6f, 0.8f });
            }
            // トゲトゲに弾ける光(火花の塊)。すぐ広がり、欠けながら消える。
            {
                const float t = std::clamp(age / 0.16f, 0.0f, 1.0f);
                EffectBatch::Style style{ Fx::Burst, 1.0f, 0.4f, 1.0f };
                style.erode = t * 0.8f;
                style.phase = b.rotation * 20.0f;
                m_batch.Sprite(b.position, (3.0f + 7.0f * Fx::EaseOut(t)) * s, b.rotation + 0.7f,
                    Fx::WithAlpha(orange, 0.7f * (1.0f - t * 0.5f)), style);
            }
            if (b.kind == Kind::Slash)
            {
                // 斬撃の跡。刃の進む向きを画面へ写し、三日月の弧がその向きに沿うよう回す。
                // 画像の三日月は「下に膨らんだ弧」なので、弧の接線=画面の横向きを刃の向きへ合わせる。
                // 色の付いた太い弧に、白く細い芯を重ねる。消えるときは端から欠けていく。
                const float t = std::clamp(age / 0.22f, 0.0f, 1.0f);
                const float angle = std::atan2(b.direction.Dot(up), b.direction.Dot(right));
                const float w = (12.0f + 6.0f * Fx::EaseOut(t)) * s;
                const float h = w * (0.40f - 0.18f * t);
                const float a = 1.0f - t * t;
                EffectBatch::Style outer{ Fx::Slash, 1.0f, 0.3f, 1.0f };
                outer.erode = t * 0.9f;
                outer.phase = b.rotation * 17.0f;
                m_batch.Sprite(b.position, w, h, angle,
                    Fx::WithAlpha(Color(1.0f, 0.62f, 0.22f, 1.0f), a), outer);
                EffectBatch::Style core{ Fx::Slash, 1.0f, 1.0f, 1.2f };
                core.erode = std::min(1.0f, t * 1.3f);
                core.phase = outer.phase;
                m_batch.Sprite(b.position, w * 0.96f, h * 0.45f, angle,
                    Fx::WithAlpha(white, a), core);
            }
            else
            {
                // 打撃は衝撃の輪が広がり、土くれが割れて飛ぶ。
                {
                    const float t = std::clamp(age / 0.20f, 0.0f, 1.0f);
                    const float radius = (2.0f + 13.0f * Fx::EaseOut(t)) * s;
                    m_batch.Sprite(b.position, radius, 0.0f,
                        Fx::WithAlpha(Color(1.0f, 0.85f, 0.65f, 1.0f), 0.35f * (1.0f - t) * (1.0f - t)),
                        { Fx::RingThin, 1.0f, 0.3f, 0.6f });
                }
                const float t = std::clamp(age / 0.30f, 0.0f, 1.0f);
                EffectBatch::Style debris{ Fx::Debris, 0.0f, 0.0f };
                debris.erode = t;
                debris.phase = b.rotation * 9.0f;
                m_batch.Sprite(b.position + Vector3(0.0f, -2.0f * t * s, 0.0f),
                    (4.0f + 9.0f * Fx::EaseOut(t)) * s, b.rotation,
                    Fx::WithAlpha(Color(0.30f, 0.24f, 0.18f, 1.0f), 0.85f), debris);
            }
        }

        // --- 火花・火の粉 ---(強くにじませて、光の粒が飛んでいるように見せる)
        for (const Spark& spark : m_sparks)
        {
            const float t = std::clamp(spark.age / spark.lifetime, 0.0f, 1.0f);
            // 温度が下がるように色を変える。白熱 → 橙 → 赤。
            const Color tint = t < 0.4f ? Fx::Lerp(hot, orange, t / 0.4f) : Fx::Lerp(orange, red, (t - 0.4f) / 0.6f);
            if (spark.ember)
            {
                // 火の粉はまたたく。
                const float twinkle = 0.65f + 0.35f * std::sin(m_time * 28.0f + spark.phase);
                const float a = (1.0f - t) * twinkle;
                m_batch.Sprite(spark.position, spark.width * 1.6f, 0.0f,
                    Fx::WithAlpha(tint, a), { Fx::Glow, 1.0f, 0.9f, 2.0f });
                continue;
            }
            const float a = (1.0f - t) * (1.0f - t * 0.5f);
            // 尾の長さは速さに比例させる(速いものほど長い筋)。止まりかけると点に縮む。
            const Vector3 tail = spark.position - spark.velocity * spark.streak;
            m_batch.Stretched(tail, spark.position, spark.width * 2.5f,
                Fx::WithAlpha(tint, a), { Fx::Streak, 1.0f, 1.0f, 2.0f });
            // 先端の小さな光。筋だけだと細すぎて遠目に見えない。
            m_batch.Sprite(spark.position, spark.width * 1.2f, 0.0f,
                Fx::WithAlpha(tint, a *  0.8f), { Fx::Glow, 1.0f, 0.8f, 2.0f });
        }

        // 命中の閃光は体の向こうでも見せたいので、深度を比べずに描く(以前と同じ)。
        m_batch.Flush(false);
    }

private:
    struct Spark
    {
        Vector3 position{};
        Vector3 velocity{};
        float age = 0.0f;
        float lifetime = 0.3f;
        float width = 0.1f;
        float streak = 0.04f;
        float phase = 0.0f;
        bool ember = false;
    };
    struct Burst
    {
        Vector3 position{};
        Vector3 direction{};
        float age = 0.0f;
        float scale = 1.0f;
        float rotation = 0.0f;
        Kind kind = Kind::Slash;
    };
    struct Smoke
    {
        Vector3 position{};
        Vector3 velocity{};
        float age = 0.0f;
        float lifetime = 0.8f;
        float size = 5.0f;
        float rotation = 0.0f;
        float spin = 0.0f;
        float alpha = 0.3f;
        int tex = Fx::SmokeSoft;
    };

    static constexpr std::size_t MAX_BURSTS = 12;
    static constexpr std::size_t MAX_SMOKES = 48;
    static constexpr float BURST_LIFETIME = 0.32f;
    static constexpr float BURST_SPEED = 52.0f;
    static constexpr float GRAVITY = 160.0f;
    static constexpr float DRAG = 3.0f;
    static constexpr float EMBER_GRAVITY = 18.0f;
    static constexpr float EMBER_DRAG = 2.2f;

    EffectBatch m_batch;
    Fx::Random m_random;
    std::vector<Spark> m_sparks;
    std::vector<Burst> m_bursts;
    std::vector<Smoke> m_smokes;
    std::size_t m_maxSparks = 192;
    float m_time = 0.0f;
    bool m_initialized = false;
};
