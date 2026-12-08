//----------------------------------------------------------------------------
//! @file   WeaponTrail.h
//! @brief  武器の刃が通った軌跡をリボン状に描画するクラス
//----------------------------------------------------------------------------
#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

#include "EffectBatch.h"

//============================================================================
//! 武器の刃が通った軌跡をリボン状に描画するクラス
//! @detail 特定の武器やキャラクターに依存せず、毎フレーム刃の根元と先端のワールド座標を渡すだけで軌跡を作ります。
//!         敵やほかのキャラクターの武器にも、インスタンスを1つ持たせれば使えます。
//!         記録した点の間を Catmull-Rom 曲線で細かく補い、速い振りでも角ばった折れ線にならない弧にします。
//!         帯は3層重ねます。
//!           1. 色の付いた本体: 半透明にして、明るい床の上でも色が沈まないようにする
//!           2. 流れる模様:     煙の画像を帯に沿って流し、帯の中にムラ(気流)を出す
//!           3. 刃先の白い線:   先端側の細い帯を白く光らせ、刃が通った縁をはっきりさせる
//!         先端の新しい側ほど明るく、古い側と根元側は透明へ消します。
//!         Initialize() をシーンの初期化時に1度、Push() を攻撃判定が出ている間に毎フレーム、
//!         Update() を毎フレーム、Draw() を描画時に呼びます。
//============================================================================
class WeaponTrail
{
public:
    //--------------------------------------------------------------
    //! @name 初期化
    //--------------------------------------------------------------
    //!@{

    //  軌跡の記録と描画の準備をする
    //! @param [in] maxNodes        保持する点の数。多いほど長く滑らかになる。2 未満は 2 にする
    //! @param [in] lifetimeSeconds 1つの点が消えるまでの時間(秒)。0.01 秒未満は 0.01 秒にする
    void Initialize(std::size_t maxNodes = 24, float lifetimeSeconds = 0.16f)
    {
        m_maxNodes = std::max<std::size_t>(maxNodes, 2);
        m_lifetime = std::max(lifetimeSeconds, 0.01f);
        m_nodes.clear();
        m_nodes.reserve(m_maxNodes);
        // 区間ごとに SUBDIVISION 分割し、本体2枚、模様1枚、刃先2枚の合計5枚を張る。余裕を見て6枚ぶん確保する
        m_batch.Initialize(m_maxNodes * SUBDIVISION * 6 + 8);
        m_initialized = true;
    }

    //  軌跡を消す。攻撃の開始時やリセット時に呼ぶ
    void Clear() { m_nodes.clear(); }

    //!@}

    //  記録した点が無いか
    bool IsEmpty() const { return m_nodes.empty(); }

    //--------------------------------------------------------------
    //! @name 更新と描画
    //--------------------------------------------------------------
    //!@{

    //  今の刃の位置を軌跡へ追加する
    //! @param [in] base 刃の根元(柄側)のワールド座標
    //! @param [in] tip  刃の先端のワールド座標
    void Push(const Vector3& base, const Vector3& tip)
    {
        if (!m_initialized)
            return;

        // ほとんど動いていないフレームで点を増やすと、同じ位置に重なった面ができて濃さがまだらになるため、
        // 先端が 0.5 (距離の2乗で 0.25)以上動いたときだけ点を増やす
        if (!m_nodes.empty())
        {
            const Vector3 delta = tip - m_nodes.back().tip;
            if (delta.LengthSquared() < 0.25f)
                return;
        }

        if (m_nodes.size() >= m_maxNodes)
            m_nodes.erase(m_nodes.begin());
        // リボンは刃の途中から張る。根元(手元)から張ると、体の周りを回す振りで腕や胴体の上に帯がかかる
        const Vector3 ribbonBase = base + (tip - base) * RIBBON_START_ON_BLADE;
        m_nodes.push_back({ ribbonBase, tip, 0.0f });
        m_distance += (m_nodes.size() >= 2)
            ? (m_nodes.back().tip - m_nodes[m_nodes.size() - 2].tip).Length()
            : 0.0f;
        m_nodes.back().distance = m_distance;
    }

    //  時間を進め、寿命を過ぎた点を消す。毎フレーム呼ぶ
    //! @param [in] deltaSeconds 経過時間(秒)。0 以下なら何もしない
    void Update(float deltaSeconds)
    {
        if (deltaSeconds <= 0.0f)
            return;
        m_time += deltaSeconds;
        for (auto& node : m_nodes)
            node.age += deltaSeconds;
        m_nodes.erase(
            std::remove_if(
                m_nodes.begin(),
                m_nodes.end(),
                [this](const Node& n) { return n.age >= m_lifetime; }),
            m_nodes.end());
    }

    //  軌跡を描画する
    //! @param [in] color 軌跡の色。アルファは古さと刃の根元へ向けて小さくする
    void Draw(const Color& color)
    {
        if (!m_initialized || m_nodes.size() < 2)
            return;

        // 記録した点だけで帯を張ると速い振りで角ばった折れ線になるため、Catmull-Rom 曲線で点の間を補う
        // 両端の区間は、端の点を繰り返して制御点の代わりにする
        m_samples.clear();
        const std::size_t n = m_nodes.size();
        for (std::size_t i = 0; i + 1 < n; ++i)
        {
            const Node& p0 = m_nodes[i == 0 ? 0 : i - 1];
            const Node& p1 = m_nodes[i];
            const Node& p2 = m_nodes[i + 1];
            const Node& p3 = m_nodes[std::min(i + 2, n - 1)];
            for (std::size_t s = 0; s < SUBDIVISION; ++s)
            {
                const float t = static_cast<float>(s) / static_cast<float>(SUBDIVISION);
                Sample sample;
                sample.base = CatmullRom(p0.base, p1.base, p2.base, p3.base, t);
                sample.tip = CatmullRom(p0.tip, p1.tip, p2.tip, p3.tip, t);
                sample.age = p1.age + (p2.age - p1.age) * t;
                sample.distance = p1.distance + (p2.distance - p1.distance) * t;
                m_samples.push_back(sample);
            }
        }
        m_samples.push_back({ m_nodes.back().base, m_nodes.back().tip, m_nodes.back().age, m_nodes.back().distance });

        m_batch.Begin(Matrix4x4::Identity);
        const Color white(1.0f, 1.0f, 1.0f, 1.0f);
        // 刃先の線の色。軌跡の色と白を 2:8 で混ぜる
        const Color edgeColor = Fx::Lerp(color, white, 0.80f);

        for (std::size_t i = 0; i + 1 < m_samples.size(); ++i)
        {
            const Sample& a = m_samples[i];        // 古い側
            const Sample& b = m_samples[i + 1];    // 新しい側
            const float fadeA = LifeFade(a.age);
            const float fadeB = LifeFade(b.age);
            if (fadeA <= 0.0f && fadeB <= 0.0f)
                continue;

            // 帯を根元(0)から先端(1)へ段に分けた位置。0.70 までが本体の薄い側、0.80〜0.95 が刃先の線の明るくなる区間
            const auto along = [](const Sample& s, float k) { return s.base + (s.tip - s.base) * k; };
            const Vector3 aMid = along(a, 0.70f), bMid = along(b, 0.70f);
            const Vector3 aEdge = along(a, 0.80f), bEdge = along(b, 0.80f);
            const Vector3 aLine = along(a, 0.95f), bLine = along(b, 0.95f);

            // 1. 本体。根元は透明で、先端へ向けて濃くなる
            //    ほとんど半透明(加算 0.2)にして、色の濃い帯として見せる
            //    加算を多くすると、明るい砂の床の上で白っぽい薄い板に見える
            const EffectBatch::Style body{ Fx::None, 0.2f, 0.0f, 0.35f };
            const Color bodyColor(color.x * 0.95f, color.y * 0.72f, color.z * 0.45f, 1.0f);
            const float bodyAlpha = color.w * 0.75f;
            m_batch.Quad(a.base, b.base, aMid, bMid,
                Vector2(0, 0), Vector2(0, 0), Vector2(0, 0), Vector2(0, 0),
                Fx::WithAlpha(bodyColor, 0.0f), Fx::WithAlpha(bodyColor, 0.0f),
                Fx::WithAlpha(bodyColor, bodyAlpha * 0.8f * fadeA), Fx::WithAlpha(bodyColor, bodyAlpha * 0.8f * fadeB), body);
            m_batch.Quad(aMid, bMid, a.tip, b.tip,
                Vector2(0, 0), Vector2(0, 0), Vector2(0, 0), Vector2(0, 0),
                Fx::WithAlpha(bodyColor, bodyAlpha * 0.8f * fadeA), Fx::WithAlpha(bodyColor, bodyAlpha * 0.8f * fadeB),
                Fx::WithAlpha(bodyColor, bodyAlpha * fadeA), Fx::WithAlpha(bodyColor, bodyAlpha * fadeB), body);

            // 2. 流れる模様。帯に沿った距離で画像を貼り、時間で少しずつずらす
            //    加算で足すので、模様の濃いところが光の筋として見える
            const float scroll = m_time * 0.8f;
            const float ua = a.distance * TEXTURE_PER_UNIT - scroll;
            const float ub = b.distance * TEXTURE_PER_UNIT - scroll;
            const EffectBatch::Style streaks{ Fx::SmokeWisp, 1.0f, 0.5f };
            const Color glow = Fx::Lerp(color, white, 0.35f);
            const float streakAlpha = color.w * 0.9f;
            m_batch.Quad(a.base, b.base, a.tip, b.tip,
                Vector2(ua, 0.15f), Vector2(ub, 0.15f), Vector2(ua, 0.85f), Vector2(ub, 0.85f),
                Fx::WithAlpha(glow, 0.0f), Fx::WithAlpha(glow, 0.0f),
                Fx::WithAlpha(glow, streakAlpha * fadeA), Fx::WithAlpha(glow, streakAlpha * fadeB), streaks);

            // 3. 刃先の白い線。80% の位置から明るくなり、95% で最も明るく、先端でやや落とす
            //    薄れ方を 1.5 乗して、新しい側ほど強く光らせる
            const float edgeA = std::pow(fadeA, 1.5f) * color.w;
            const float edgeB = std::pow(fadeB, 1.5f) * color.w;
            // 刃先の線は強くにじませ、光の刃が通った跡に見せる
            const EffectBatch::Style edge{ Fx::None, 1.0f, 0.0f, 1.8f };
            m_batch.Quad(aEdge, bEdge, aLine, bLine,
                Vector2(0, 0), Vector2(0, 0), Vector2(0, 0), Vector2(0, 0),
                Fx::WithAlpha(edgeColor, 0.0f), Fx::WithAlpha(edgeColor, 0.0f),
                Fx::WithAlpha(edgeColor, edgeA), Fx::WithAlpha(edgeColor, edgeB), edge);
            m_batch.Quad(aLine, bLine, a.tip, b.tip,
                Vector2(0, 0), Vector2(0, 0), Vector2(0, 0), Vector2(0, 0),
                Fx::WithAlpha(edgeColor, edgeA), Fx::WithAlpha(edgeColor, edgeB),
                Fx::WithAlpha(edgeColor, edgeA * 0.6f), Fx::WithAlpha(edgeColor, edgeB * 0.6f), edge);
        }

        // 深度は比べるが書き込まない
        // 比べないと、体の向こう側を通った軌跡まで体の手前に描かれ、キャラクターに被って見える
        // 帯は描いた順(古い側から新しい側)で重ねたいので、並べ替えない
        m_batch.Flush(true, false);
    }

    //!@}

private:
    //--------------------------------------------------------------
    //! 記録した刃の位置1つぶん
    //--------------------------------------------------------------
    struct Node
    {
        Vector3 base{};          //!< リボンの根元側のワールド座標
        Vector3 tip{};           //!< 刃の先端のワールド座標
        float age = 0.0f;        //!< 記録してからの時間(秒)

        //! 軌跡の始まりから先端が進んだ長さ。模様を貼る位置に使う
        float distance = 0.0f;
    };

    //--------------------------------------------------------------
    //! 曲線で補った点1つぶん。意味は Node と同じ
    //--------------------------------------------------------------
    struct Sample
    {
        Vector3 base{};
        Vector3 tip{};
        float age = 0.0f;
        float distance = 0.0f;
    };

    //  古さによる薄れ方を求める。新しいうちはほぼそのまま、消え際に一気に落とす
    //! @param  [in] age 記録してからの時間(秒)
    //! @return 1(記録した直後)から 0(寿命)までの濃さ
    float LifeFade(float age) const
    {
        const float t = std::clamp(age / m_lifetime, 0.0f, 1.0f);
        return (1.0f - t) * (1.0f - t);
    }

    //  Catmull-Rom 曲線で p1 と p2 の間の点を求める
    //! @param  [in] p0 p1 の前の制御点
    //! @param  [in] p1 区間の始点
    //! @param  [in] p2 区間の終点
    //! @param  [in] p3 p2 の後の制御点
    //! @param  [in] t  区間の中の位置(0 で p1、1 で p2)
    //! @return 曲線上の点
    static Vector3 CatmullRom(const Vector3& p0, const Vector3& p1, const Vector3& p2, const Vector3& p3, float t)
    {
        const float t2 = t * t;
        const float t3 = t2 * t;
        return (p1 * 2.0f + (p2 - p0) * t + (p0 * 2.0f - p1 * 5.0f + p2 * 4.0f - p3) * t2 +
            (p1 * 3.0f - p0 - p2 * 3.0f + p3) * t3) * 0.5f;
    }

    //--------------------------------------------------------------
    //! @name 帯の形の定数
    //--------------------------------------------------------------
    //!@{

    //! 刃の根元を 0、先端を 1 としたときの、リボンを張り始める位置
    static constexpr float RIBBON_START_ON_BLADE = 0.35f;

    //! 記録した点の間を曲線で補うときの分割数
    static constexpr std::size_t SUBDIVISION = 4;

    //! 軌跡の長さ1あたりの模様の画像の繰り返し数。逆数の約 29 ごとに画像を1回貼る
    static constexpr float TEXTURE_PER_UNIT = 0.035f;

    //!@}
    //--------------------------------------------------------------
    //! @name 軌跡の状態
    //--------------------------------------------------------------
    //!@{

    EffectBatch m_batch;
    std::vector<Node> m_nodes;          //!< 古い順に並べた記録
    std::vector<Sample> m_samples;      //!< Draw() で作る、曲線で補った点
    std::size_t m_maxNodes = 24;
    float m_lifetime = 0.16f;           //!< 点の寿命(秒)
    float m_time = 0.0f;                //!< 模様を流すための経過時間(秒)
    float m_distance = 0.0f;            //!< 先端が進んだ長さの合計
    bool m_initialized = false;

    //!@}
};
