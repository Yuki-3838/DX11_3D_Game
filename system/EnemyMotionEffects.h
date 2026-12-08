//----------------------------------------------------------------------------
//! @file  EnemyMotionEffects.h
//! @brief 敵の体の動きに付ける土煙、地面の輪、咆哮の衝撃波、よだれ
//----------------------------------------------------------------------------
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "EffectBatch.h"

//============================================================================
//! 敵の体の動きに付ける演出
//! @detail 土煙、地面を走る衝撃の輪、咆哮の衝撃波、よだれをまとめて扱います。
//!         いつどこに出すかはシーン側が敵の骨の位置と状態から決め、このクラスは出す、進める、描くだけを行います。
//!
//!         見た目は EffectBatch の煙と輪の画像 (Kenney Particle Pack) を回しながら重ねて作ります。
//!         煙の画像はちぎれた輪郭と中のムラを持つため、回して重ねるだけで土煙らしくなります。
//!         土煙は炎と違って自分で光らないため、加算ではなく半透明で描きます。加算にすると土煙が光って見えます。
//!
//!         深度の扱いは2通りに分けます。
//!         - 土煙、地面の輪、よだれは深度を比べるが書き込みません。敵の体の向こう側の土煙は体に隠れます。
//!         - 咆哮の衝撃波は深度を比べません。口元から広がる大きな輪のため、比べると体や床で途中が欠けます。
//!
//!         使い方は次のとおりです。
//!         - Initialize() をシーンの初期化時に1度呼びます。
//!         - SpawnDust()、SpawnGroundRing()、SpawnRoarRing()、SpawnDrip() を出したい瞬間に呼びます。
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
        m_drips.clear();
    }

    //  出ている演出が1つもないか
    //! @retval true  1つもない
    //! @retval false 1つ以上ある
    bool IsEmpty() const
    {
        return m_puffs.empty() && m_groundRings.empty() && m_roarRings.empty() && m_drips.empty();
    }

    //! 出ているよだれの数 (ログ出力用)
    std::size_t GetDripCount() const { return m_drips.size(); }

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

    //  よだれが垂れる下あごの縁を設定する。毎フレーム呼び、垂れている間のよだれはここに付いたまま動く
    //! @param [in] lip  下あごの縁 (ワールド座標)
    //! @param [in] side 口の横の向き。しずくごとに縁の少し違う所から垂らすのに使う
    void SetDroolLip(const Vector3& lip, const Vector3& side)
    {
        m_lip = lip;
        m_lipSide = side;
        m_lipValid = true;
    }

    //  よだれを1滴垂らす。下あごの縁から糸を引いて伸び、切れて落ち、床に小さく広がって消える
    //! @param [in] drift   切れて落ちるときに足す横の速さ
    //! @param [in] size    しずくの大きさ (半径)
    //! @param [in] groundY 床の高さ
    //! @detail 垂れている間は SetDroolLip() で設定した縁に付いて動き、頭が動くと遅れて揺れます。
    //!         縁を設定する前に呼んだ場合は何もしません。
    void SpawnDrip(const Vector3& drift, float size, float groundY)
    {
        if (!m_lipValid)
            return;
        if (m_drips.size() >= MAX_DRIPS)
            m_drips.erase(m_drips.begin());
        Drip drip;
        // 毎回同じ1点から垂れないよう、縁の真ん中から左右へ少しずらす
        drip.anchorOffset = m_lipSide * ((Random01() - 0.5f) * size * 2.4f);
        drip.anchor = m_lip + drip.anchorOffset;
        drip.position = drip.anchor;
        drip.drift = drift;
        drip.size = size;
        drip.groundY = groundY;
        // 糸を引いて伸びている時間と、切れる直前の糸の長さ。しずくごとに少し変える
        drip.hangSeconds = 0.55f + 0.45f * Random01();
        drip.hangLength = size * (5.0f + 4.0f * Random01());
        m_drips.push_back(drip);
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 更新と描画
    //--------------------------------------------------------------
    //!@{

    //  出ている演出を進め、時間の切れたものを消す
    //! @param [in] deltaSeconds 前のフレームからの経過時間 (秒)
    //! @detail よだれのばねの計算だけは、経過時間を 1/20 秒までに抑えて発散を防ぎます。
    void Update(float deltaSeconds)
    {
        if (deltaSeconds <= 0.0f)
            return;
        const float dt = std::min(deltaSeconds, 1.0f / 20.0f);
        for (Drip& drip : m_drips)
        {
            drip.age += deltaSeconds;
            if (drip.landedAge >= 0.0f)
            {
                drip.landedAge += deltaSeconds;
                continue;
            }
            if (!drip.broken)
            {
                // 下あごの縁に付いたまま、糸がゆっくり伸びる。しずくは縁の真下へばねで引かれるため、
                // 頭が動くと遅れて付いていき、止まると揺れ戻す
                drip.anchor = m_lip + drip.anchorOffset;
                const float t = std::clamp(drip.age / drip.hangSeconds, 0.0f, 1.0f);
                const float length = drip.size * 0.6f + (drip.hangLength - drip.size * 0.6f) * t * t;
                const Vector3 rest = drip.anchor + Vector3(0.0f, -length, 0.0f);
                drip.velocity += ((rest - drip.position) * DRIP_SPRING - drip.velocity * DRIP_DAMPING) * dt;
                drip.position += drip.velocity * dt;
                if (drip.age < drip.hangSeconds)
                    continue;
                // 糸が切れ、揺れていた勢いのまま落ちる。縁に残る短い糸の長さを保存する
                drip.broken = true;
                drip.velocity += drip.drift;
                drip.brokenLength = (drip.position - drip.anchor).Length();
            }
            drip.anchor = m_lip + drip.anchorOffset;
            drip.brokenAge += deltaSeconds;
            drip.velocity.y -= DRIP_GRAVITY * deltaSeconds;
            drip.position += drip.velocity * deltaSeconds;
            if (drip.position.y <= drip.groundY)
            {
                drip.position.y = drip.groundY;
                drip.landedAge = 0.0f;
            }
        }
        m_drips.erase(
            std::remove_if(m_drips.begin(), m_drips.end(),
                [](const Drip& d) { return d.landedAge >= DRIP_PUDDLE_SECONDS || d.age > 6.0f; }),
            m_drips.end());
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

        // 深度を比べる組 (地面の輪、土煙、よだれ)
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

        // よだれ。垂れている間は下あごの縁からしずくまで糸で結ぶ。糸は縁から1度真下へ垂れてから
        // しずくへ曲がるため、2次ベジェ曲線を短い板の数本でたどり、先へ行くほど細くする。切れた後は
        // 縁に短い糸が残って縮み、しずくは短い尾を付けて落ち、床に着いたら薄く広がって消える。光らないため
        // 半透明で描く
        const EffectBatch::Style slimeStyle{ Fx::Glow, 0.0f, 0.0f };
        const EffectBatch::Style strandStyle{ Fx::Streak, 0.0f, 0.0f };
        const auto strand = [&](const Vector3& a, const Vector3& control, const Vector3& b,
            float widthA, float widthB, const Color& color)
        {
            const auto pointAt = [&](float t)
            {
                const float u = 1.0f - t;
                return a * (u * u) + control * (2.0f * u * t) + b * (t * t);
            };
            Vector3 from = a;
            for (int s = 1; s <= STRAND_SEGMENTS; ++s)
            {
                const float t = static_cast<float>(s) / static_cast<float>(STRAND_SEGMENTS);
                const float tMid = (static_cast<float>(s) - 0.5f) / static_cast<float>(STRAND_SEGMENTS);
                const Vector3 to = pointAt(t);
                m_batch.Stretched(from, to, widthA + (widthB - widthA) * tMid, color, strandStyle);
                from = to;
            }
        };
        for (const Drip& drip : m_drips)
        {
            const Color slime = Fx::WithAlpha(DripColor(), DRIP_ALPHA);
            if (drip.landedAge >= 0.0f)
            {
                const float t = std::clamp(drip.landedAge / DRIP_PUDDLE_SECONDS, 0.0f, 1.0f);
                const float r = drip.size * (1.2f + 1.3f * std::sqrt(t));
                m_batch.Flat(drip.position + Vector3(0.0f, GROUND_RING_LIFT, 0.0f), groundX * r, groundZ * r,
                    Fx::WithAlpha(DripColor(), DRIP_ALPHA * 0.8f * (1.0f - t)), slimeStyle);
                continue;
            }
            if (!drip.broken)
            {
                const float length = (drip.position - drip.anchor).Length();
                strand(drip.anchor, drip.anchor + Vector3(0.0f, -0.5f * length, 0.0f), drip.position,
                    drip.size * 0.45f, drip.size * 0.18f, slime);
                // 先のしずくは、糸が伸びるほど大きくする
                const float grow = 0.55f + 0.45f * std::clamp(drip.age / drip.hangSeconds, 0.0f, 1.0f);
                m_batch.Sprite(drip.position, drip.size * 1.1f * grow, 0.0f, slime, slimeStyle);
                continue;
            }
            // 縁に残った糸。0.2秒で縮んで消える
            const float left = 1.0f - std::clamp(drip.brokenAge / 0.2f, 0.0f, 1.0f);
            if (left > 0.0f)
            {
                const Vector3 end = drip.anchor + Vector3(0.0f, -drip.brokenLength * 0.35f * left, 0.0f);
                m_batch.Stretched(drip.anchor, end, drip.size * 0.35f,
                    Fx::WithAlpha(DripColor(), DRIP_ALPHA * left), strandStyle);
            }
            m_batch.Stretched(drip.position, drip.position - drip.velocity * 0.035f, drip.size * 0.45f, slime, strandStyle);
            m_batch.Sprite(drip.position, drip.size * 1.1f, 0.0f, slime, slimeStyle);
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
    //! よだれの1滴
    //--------------------------------------------------------------
    struct Drip
    {
        Vector3 anchor{};           //!< 糸の付け根 (縁+anchorOffset)
        Vector3 anchorOffset{};     //!< 縁の真ん中からのずれ
        Vector3 position{};         //!< しずくの位置
        Vector3 velocity{};         //!< しずくの速さと向き
        Vector3 drift{};            //!< 切れて落ちるときに足す横の速さ
        float age = 0.0f;           //!< 垂らしてからの時間 (秒)
        float hangSeconds = 0.35f;  //!< 糸が切れるまでの時間 (秒)
        float hangLength = 4.0f;    //!< 切れる直前の糸の長さ
        bool broken = false;        //!< 糸が切れて落ちているか
        float brokenAge = 0.0f;     //!< 糸が切れてからの時間 (秒)
        float brokenLength = 0.0f;  //!< 切れたときの糸の長さ
        float size = 1.0f;          //!< しずくの半径
        float groundY = 0.0f;       //!< 床の高さ

        //! 床に着いてからの時間 (秒)。負なら落ちている途中
        float landedAge = -1.0f;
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
    static constexpr std::size_t MAX_DRIPS = 12;    //!< よだれの上限

    //! よだれの糸をたどる板の数
    static constexpr int STRAND_SEGMENTS = 4;

    //! バッチに積む板の上限。土煙1粒に1枚、輪1つに2枚、しずく1つに糸の板 (STRAND_SEGMENTS) としずくの1枚
    static constexpr std::size_t MAX_QUADS =
        MAX_PUFFS + MAX_RINGS * 2 * 2 + MAX_DRIPS * (STRAND_SEGMENTS + 1) + 8;

    //! よだれの重力。ワールドの長さは 1m が約 10 のため、約 9.8m/s²
    static constexpr float DRIP_GRAVITY = 98.0f;

    //! 床の染みが消えるまでの時間 (秒)
    static constexpr float DRIP_PUDDLE_SECONDS = 1.6f;

    static constexpr float DRIP_ALPHA = 0.85f;  //!< よだれの濃さ

    //! 垂れているしずくを下あごの縁の真下へ引くばねの強さ
    static constexpr float DRIP_SPRING = 140.0f;

    //! しずくの揺れの減衰 (1/秒)
    static constexpr float DRIP_DAMPING = 9.0f;

    //! よだれの色。濁った薄い黄緑で、明るい灰色の床の上でも見えるよう少し濃くする
    static Color DripColor() { return Color(0.78f, 0.80f, 0.62f, 1.0f); }

    //! 土煙の空気抵抗。速さが1秒で約 e^-3.5 ≒ 3% まで落ちる
    static constexpr float DUST_DRAG = 3.5f;

    static constexpr float DUST_RISE = 6.0f;    //!< 土煙が昇る加速度

    //! 床と同じ高さに置くと床とちらつくため、地面の輪とよだれの染みを浮かせる高さ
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
    std::vector<Drip> m_drips;          //!< よだれ

    //!@}
    //--------------------------------------------------------------
    //! @name 内部の状態
    //--------------------------------------------------------------
    //!@{

    Vector3 m_lip{};                        //!< よだれが垂れる下あごの縁
    Vector3 m_lipSide{ 1.0f, 0.0f, 0.0f };  //!< 口の横の向き
    bool m_lipValid = false;                //!< 下あごの縁が設定済みか
    EffectBatch m_batch;                    //!< 描画用のバッチ
    uint32_t m_random = 0x9E3779B9u;        //!< 乱数の状態
    bool m_initialized = false;             //!< 初期化済みか

    //!@}
};
