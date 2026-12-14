//----------------------------------------------------------------------------
//! @file  EnemyMotionEffects.h
//! @brief 敵の体の動きに付ける土煙、地面の輪、咆哮の衝撃波
//----------------------------------------------------------------------------
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "EffectBatch.h"

//============================================================================
//! 敵の体の動きに付ける演出
//! @detail 土煙、地面を走る衝撃の輪、咆哮の衝撃波をまとめて扱います。
//!         いつどこに出すかはシーン側が敵の骨の位置と状態から決め、このクラスは出す、進める、描くだけを行います。
//!
//!         見た目は EffectBatch の煙と輪の画像 (Kenney Particle Pack) を回しながら重ねて作ります。
//!         煙の画像はちぎれた輪郭と中のムラを持つため、回して重ねるだけで土煙らしくなります。
//!         土煙は炎と違って自分で光らないため、加算ではなく半透明で描きます。加算にすると土煙が光って見えます。
//!
//!         深度の扱いは2通りに分けます。
//!         - 土煙と地面の輪は深度を比べるが書き込みません。敵の体の向こう側の土煙は体に隠れます。
//!         - 咆哮の衝撃波は深度を比べません。口元から広がる大きな輪のため、比べると体や床で途中が欠けます。
//!
//!         使い方は次のとおりです。
//!         - Initialize() をシーンの初期化時に1度呼びます。
//!         - SpawnDust()、SpawnGroundRing()、SpawnRoarRing() を出したい瞬間に呼びます。
//!         - Update() を毎フレーム呼びます。
//!         - Draw() をキャラクターを描いた後に呼びます。
//============================================================================
class EnemyMotionEffects
{
    //--------------------------------------------------------------
    //! @name 初期化と取得
    //--------------------------------------------------------------
    //!@{

public:
    //  描画用のバッチを作る
    void Initialize()
    {
        m_batch.Initialize(MAX_QUADS);
        m_initialized = true;
    }

    //  出ている演出をすべて消す
    void Clear()
    {
        m_puffs.clear();
        m_groundRings.clear();
        m_roarRings.clear();
    }

    //  出ている演出が1つもないか
    //! @retval true  1つもない
    //! @retval false 1つ以上ある
    bool IsEmpty() const
    {
        return m_puffs.empty() && m_groundRings.empty() && m_roarRings.empty();
    }

    //! 出ている土煙の粒の数 (ログ出力用)
    std::size_t GetPuffCount() const { return m_puffs.size(); }

    //! 出ている地面の輪と咆哮の輪の合計 (ログ出力用)
    std::size_t GetRingCount() const { return m_groundRings.size() + m_roarRings.size(); }

    //!@}
    //--------------------------------------------------------------
    //! @name 演出の発生
    //--------------------------------------------------------------
    //!@{

    //  土煙を舞い上げる
    //! @param [in] position 出す場所 (地面の高さ)
    //! @param [in] push     土煙全体を流す速さと向き。足を蹴り出した向きや滑っている向きなど
    //! @param [in] count    粒の数
    //! @param [in] spread   横へ散る速さ。強く踏むほど大きくする
    //! @param [in] size     粒の大きさ (広がり切ったときの半径)
    //! @param [in] lifetime 消えるまでの時間 (秒)
    //! @param [in] alpha    濃さ
    void SpawnDust(
        const Vector3& position,
        const Vector3& push,
        int count,
        float spread,
        float size,
        float lifetime,
        float alpha)
    {
        for (int i = 0; i < count; ++i)
        {
            if (m_puffs.size() >= MAX_PUFFS)
                m_puffs.erase(m_puffs.begin());
            const float angle = Random01() * TWO_PI;
            const float speed = spread * (0.35f + 0.65f * Random01());
            Puff puff;
            // 地面の高さに置くと板の下半分が床に刺さって切れて見えるため、中心を少し持ち上げる
            puff.position = position +
                Vector3(std::cos(angle), 0.0f, std::sin(angle)) * (size * 0.25f * Random01()) +
                Vector3(0.0f, size * 0.35f, 0.0f);
            puff.velocity = push +
                Vector3(std::cos(angle) * speed, spread * (0.15f + 0.25f * Random01()), std::sin(angle) * speed);
            puff.size = size * (0.75f + 0.5f * Random01());
            puff.lifetime = lifetime * (0.8f + 0.4f * Random01());
            puff.alpha = alpha;
            // 1色の塊に見えないよう、粒ごとに明るさを少し変える
            puff.shade = 0.88f + 0.12f * Random01();
            // 同じ形が並ばないよう、煙の画像を回し、3種類から選ぶ
            puff.rotation = Random01() * TWO_PI;
            puff.spin = (Random01() - 0.5f) * 1.6f;
            const float pick = Random01();
            puff.tex = pick < 0.4f ? Fx::SmokeSoft : (pick < 0.75f ? Fx::SmokePuffy : Fx::SmokeWisp);
            m_puffs.push_back(puff);
        }
    }

    //  地面を走る衝撃の輪を出す。叩き付けや着地など、地面を強く打った瞬間に使う
    //! @param [in] center   輪の中心 (地面の高さ)
    //! @param [in] radius   広がり切ったときの半径
    //! @param [in] lifetime 消えるまでの時間 (秒)
    //! @param [in] alpha    濃さ
    void SpawnGroundRing(const Vector3& center, float radius, float lifetime, float alpha)
    {
        if (m_groundRings.size() >= MAX_RINGS)
            m_groundRings.erase(m_groundRings.begin());
        m_groundRings.push_back({ center, 0.0f, lifetime, radius, alpha });
    }

    //  咆哮の衝撃波を1つ出す。口元から画面に向いた輪が広がって消える
    //! @param [in] center   輪の中心
    //! @param [in] radius   広がり切ったときの半径
    //! @param [in] lifetime 消えるまでの時間 (秒)
    //! @param [in] alpha    濃さ
    //! @detail 咆哮の間、一定の間隔で出し続けると、輪が続けて広がる波に見えます。
    void SpawnRoarRing(const Vector3& center, float radius, float lifetime, float alpha)
    {
        if (m_roarRings.size() >= MAX_RINGS)
            m_roarRings.erase(m_roarRings.begin());
        m_roarRings.push_back({ center, 0.0f, lifetime, radius, alpha });
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 更新と描画
    //--------------------------------------------------------------
    //!@{

    //  出ている演出を進め、時間の切れたものを消す
    //! @param [in] deltaSeconds 前のフレームからの経過時間 (秒)
    void Update(float deltaSeconds)
    {
        if (deltaSeconds <= 0.0f)
            return;
        // 空気の抵抗で速さを落とし、蹴り上げた直後だけ勢いよく広がって、すぐ漂う動きにする
        const float drag = std::exp(-DUST_DRAG * deltaSeconds);
        for (Puff& puff : m_puffs)
        {
            puff.age += deltaSeconds;
            puff.velocity = puff.velocity * drag;
            // 細かい砂が舞い上がったまま、ゆっくり昇っていくようにする
            puff.velocity.y += DUST_RISE * deltaSeconds;
            puff.position += puff.velocity * deltaSeconds;
        }
        m_puffs.erase(
            std::remove_if(m_puffs.begin(), m_puffs.end(),
                [](const Puff& p) { return p.age >= p.lifetime; }),
            m_puffs.end());

        const auto ageRings = [deltaSeconds](std::vector<Ring>& rings)
        {
            for (Ring& ring : rings)
                ring.age += deltaSeconds;
            rings.erase(
                std::remove_if(rings.begin(), rings.end(),
                    [](const Ring& r) { return r.age >= r.lifetime; }),
                rings.end());
        };
        ageRings(m_groundRings);
        ageRings(m_roarRings);
    }

    //  出ている演出を描く。キャラクターを描いた後に呼ぶ
    //! @param [in] viewMatrix ビュー行列
    void Draw(const Matrix4x4& viewMatrix)
    {
        if (!m_initialized || IsEmpty())
            return;

        // 深度を比べる組 (地面の輪、土煙)
        m_batch.Begin(viewMatrix);
        const Vector3 groundX(1.0f, 0.0f, 0.0f);
        const Vector3 groundZ(0.0f, 0.0f, 1.0f);

        // 地面の輪。地面に寝かせたぼやけた輪を外へ広げ、内側に巻き上がった砂の帯を重ねる
        for (const Ring& ring : m_groundRings)
        {
            const float t = std::clamp(ring.age / ring.lifetime, 0.0f, 1.0f);
            const float grow = Fx::EaseOut(t, 2.0f);
            const float radius = ring.radius * (0.15f + 0.95f * grow);
            const float fade = (1.0f - t) * (1.0f - t);
            const Vector3 center = ring.center + Vector3(0.0f, GROUND_RING_LIFT, 0.0f);
            const float spin = ring.radius * 0.01f + t * 0.4f;
            const float c = std::cos(spin), s = std::sin(spin);
            m_batch.Flat(center, (groundX * c + groundZ * s) * radius, (groundZ * c - groundX * s) * radius,
                Fx::WithAlpha(DustColor(), ring.alpha * DUST_DENSITY * fade), { Fx::RingSoft, 0.0f, 0.0f });
            m_batch.Flat(center + Vector3(0.0f, 0.1f, 0.0f), (groundX * s - groundZ * c) * (radius * 0.9f),
                (groundZ * s + groundX * c) * (radius * 0.9f),
                Fx::WithAlpha(DustColor(), ring.alpha * DUST_DENSITY * 0.6f * fade), { Fx::SmokeRing, 0.0f, 0.0f });
        }

        // 土煙。出た直後に一気に濃くし、回しながら広げて薄れさせる
        for (const Puff& puff : m_puffs)
        {
            const float t = std::clamp(puff.age / puff.lifetime, 0.0f, 1.0f);
            const float grow = Fx::EaseOut(t, 2.0f);
            // 煙の画像は縁が薄いため、粒の大きさより少し大きく描く
            const float radius = puff.size * 1.35f * (0.35f + 0.65f * grow);
            const float fadeIn = std::min(1.0f, t * 8.0f);
            // 一様に薄めるのではなく、erode でまだらに欠けさせて消す。濃さは最後まで少しだけ下げる
            const float fadeOut = 1.0f - 0.4f * t;
            Color color = DustColor();
            color.x *= puff.shade;
            color.y *= puff.shade;
            color.z *= puff.shade;
            EffectBatch::Style style{ puff.tex, 0.0f, 0.0f };
            style.erode = t;
            style.distort = 0.05f;
            style.phase = puff.rotation * 13.0f + puff.age * 0.9f;
            m_batch.Sprite(puff.position, radius, puff.rotation + puff.spin * puff.age,
                Fx::WithAlpha(color, puff.alpha * DUST_DENSITY * fadeIn * fadeOut), style);
        }

        m_batch.Flush(true);

        // 深度を比べない組 (咆哮の衝撃波)
        // 広がるほど薄くする。白い輪にすると光って見えるため、淡い色にし、半分だけ加算にして明るさを抑える
        if (!m_roarRings.empty())
        {
            m_batch.Begin(viewMatrix);
            for (const Ring& ring : m_roarRings)
            {
                const float t = std::clamp(ring.age / ring.lifetime, 0.0f, 1.0f);
                const float grow = Fx::EaseOut(t, 3.0f);
                const float radius = ring.radius * (0.10f + 0.95f * grow);
                const float fade = (1.0f - t) * (1.0f - t);
                m_batch.Sprite(ring.center, radius, 0.0f,
                    Fx::WithAlpha(RoarColor(), ring.alpha * fade), { Fx::RingSoft, 0.5f, 0.0f });
                m_batch.Sprite(ring.center, radius * 0.97f, t * 0.6f,
                    Fx::WithAlpha(RoarColor(), ring.alpha * 0.5f * fade), { Fx::RingThin, 0.5f, 0.0f });
            }
            m_batch.Flush(false);
        }
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 内部の型
    //--------------------------------------------------------------
    //!@{

private:
    //--------------------------------------------------------------
    //! 土煙の1粒
    //--------------------------------------------------------------
    struct Puff
    {
        Vector3 position{};         //!< 位置
        Vector3 velocity{};         //!< 速さと向き
        float age = 0.0f;           //!< 出てからの時間 (秒)
        float lifetime = 1.0f;      //!< 消えるまでの時間 (秒)
        float size = 1.0f;          //!< 広がり切ったときの半径
        float alpha = 0.5f;         //!< 濃さ
        float shade = 1.0f;         //!< 色に掛ける明るさ
        float rotation = 0.0f;      //!< 出たときの回転角 (ラジアン)
        float spin = 0.0f;          //!< 回る速さ (ラジアン/秒)
        int tex = Fx::SmokeSoft;    //!< 煙の画像の種類
    };

    //--------------------------------------------------------------
    //! 地面の輪と咆哮の輪
    //--------------------------------------------------------------
    struct Ring
    {
        Vector3 center{};       //!< 輪の中心
        float age = 0.0f;       //!< 出てからの時間 (秒)
        float lifetime = 0.5f;  //!< 消えるまでの時間 (秒)
        float radius = 10.0f;   //!< 広がり切ったときの半径
        float alpha = 0.5f;     //!< 濃さ
    };

    //!@}
    //--------------------------------------------------------------
    //! @name 内部の処理
    //--------------------------------------------------------------
    //!@{

    //  色の不透明度を 0〜1 に収めて差し替える
    //! @param [in] color 元の色
    //! @param [in] alpha 不透明度
    //! @return 不透明度を差し替えた色
    static Color WithAlpha(Color color, float alpha)
    {
        color.w = std::clamp(alpha, 0.0f, 1.0f);
        return color;
    }

    //  0 以上 1 未満の乱数を返す
    //! @return 乱数
    //! @detail xorshift による簡単な乱数です。時刻を種に使わないため、毎回同じ並びになり、同じ場面を何度でも再現できます。
    float Random01()
    {
        m_random ^= m_random << 13;
        m_random ^= m_random >> 17;
        m_random ^= m_random << 5;
        return static_cast<float>(m_random & 0xFFFFFF) / static_cast<float>(0x1000000);
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 定数
    //--------------------------------------------------------------
    //!@{

    static constexpr float TWO_PI = 6.2831853f;     //!< 2π
    static constexpr std::size_t MAX_PUFFS = 220;   //!< 土煙の粒の上限
    static constexpr std::size_t MAX_RINGS = 8;     //!< 輪1種類の上限

    //! バッチに積む板の上限。土煙1粒に1枚、輪1つに2枚
    static constexpr std::size_t MAX_QUADS = MAX_PUFFS + MAX_RINGS * 2 * 2 + 8;

    //! 土煙の空気抵抗。速さが1秒で約 e^-3.5 ≒ 3% まで落ちる
    static constexpr float DUST_DRAG = 3.5f;

    static constexpr float DUST_RISE = 6.0f;    //!< 土煙が昇る加速度

    //! 床と同じ高さに置くと床とちらつくため、地面の輪を浮かせる高さ
    static constexpr float GROUND_RING_LIFT = 0.4f;

    //! 土の色。明るい灰色のマス目の床の上で見えるよう、床より暗い茶色にする
    static Color DustColor() { return Color(0.50f, 0.42f, 0.32f, 1.0f); }

    //! 土煙と地面の輪の濃さの倍率。出す側が渡す濃さはそのままに、全体の見え方をここで合わせる
    static constexpr float DUST_DENSITY = 1.6f;

    //! 咆哮の衝撃波の色
    static Color RoarColor() { return Color(0.90f, 0.90f, 0.86f, 1.0f); }

    //!@}
    //--------------------------------------------------------------
    //! @name 出ている演出
    //--------------------------------------------------------------
    //!@{

    std::vector<Puff> m_puffs;          //!< 土煙の粒
    std::vector<Ring> m_groundRings;    //!< 地面の輪
    std::vector<Ring> m_roarRings;      //!< 咆哮の輪

    //!@}
    //--------------------------------------------------------------
    //! @name 内部の状態
    //--------------------------------------------------------------
    //!@{

    EffectBatch m_batch;                    //!< 描画用のバッチ
    uint32_t m_random = 0x9E3779B9u;        //!< 乱数の状態
    bool m_initialized = false;             //!< 初期化済みか

    //!@}
};
