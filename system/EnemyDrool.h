//----------------------------------------------------------------------------
//! @file  EnemyDrool.h
//! @brief 敵の口のよだれ。開いた口の上下の歯の間に張る糸と、口の両脇から垂れる糸
//----------------------------------------------------------------------------
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>
#include <wrl/client.h>

#include "CIndexBuffer.h"
#include "CShader.h"
#include "CVertexBuffer.h"
#include "CommonTypes.h"
#include "renderer.h"

//============================================================================
//! 敵の口のよだれ
//! @detail よだれは、次の2種類の糸で表します。
//!         - 口の中の糸: 開いた口の上あごと下あごの間に張る。口を開けるほど細く伸び、伸び切ると真ん中で切れて、
//!           上の片は上あごから、下の片は下あごへ縮みます。口の中で上下に引く糸は、鼻からは出ないため、よだれと分かります。
//!         - 垂れる糸: 口の両脇の縁から垂れる。ゆっくり伸びて先にしずくが溜まり、途中で切れてしずくが落ちます。
//!           口先の真ん中から1本だけ垂らすと鼻水に見えるため、口の両脇から垂らします。
//!
//!         糸は、点を糸でつないだ紐として計算します (ベルレ積分と長さの拘束)。
//!         糸の端は口の縁の点に固定し、毎フレーム縁へ動かします。ほかの点は重力と糸の張りだけで動くため、
//!         頭を振れば糸は遅れて振れ、歩けば一緒に付いていきます。
//!
//!         口の縁の点は SLOTS 個あり、左右それぞれ奥から前へ並びます。上あごと下あごに1組ずつ、同じ番号の点が上下に向かい合います。
//!
//!         描画は専用のシェーダー (shader/droolVS.hlsl、shader/droolPS.hlsl) で行います。
//!         糸はカメラへ向けた帯、しずくはカメラへ向けた板ですが、ピクセルごとに円柱や球の面の向きを求めて光を当てるため、
//!         細い管と玉に見えます。体はほとんど透かし、細い照り返しと縁だけで見せるため、透明な液体に見えます。
//!
//!         使い方は次のとおりです。
//!         - Initialize() をシーンの初期化時に1度呼びます。
//!         - SetMouth() と Update() を毎フレーム呼びます。
//!         - SpawnWeb() と SpawnHanging() を糸を出したい瞬間に呼びます。
//!         - Draw() をキャラクターを描いた後に呼びます。
//============================================================================
class EnemyDrool
{
public:
    //! 口の縁の点の数。番号 0〜2 が片側、3〜5 が反対側で、それぞれ奥から前へ並ぶ
    static constexpr int SLOTS = 6;

    //! 口の縁の点の並び (ワールド座標)
    using MouthPoints = std::array<Vector3, SLOTS>;

    //--------------------------------------------------------------
    //! @name 初期化と取得
    //--------------------------------------------------------------
    //!@{

    //  頂点バッファー・インデックスバッファー・シェーダー・合成の設定を作る
    void Initialize()
    {
        m_vertices.assign(MAX_QUADS * 4, VERTEX_3D{});
        m_vertexBuffer.Create(m_vertices);
        std::vector<unsigned int> indices;
        indices.reserve(MAX_QUADS * 6);
        for (unsigned int i = 0; i < MAX_QUADS; ++i)
        {
            const unsigned int base = i * 4;
            indices.insert(indices.end(), { base + 0, base + 1, base + 2, base + 2, base + 1, base + 3 });
        }
        m_indexBuffer.Create(indices);
        m_shader.Create("shader/droolVS.hlsl", "shader/droolPS.hlsl");

        ID3D11Device* device = Renderer::GetDevice();
        D3D11_DEPTH_STENCIL_DESC depthDesc{};
        depthDesc.DepthEnable = TRUE;                              // 体の向こう側の糸を隠す
        depthDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;    // 半透明の糸同士が隠し合わないよう、深度は書き込まない
        depthDesc.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
        m_depthTestNoWrite.Reset();
        device->CreateDepthStencilState(&depthDesc, m_depthTestNoWrite.GetAddressOf());

        // 乗算済みアルファの合成。透けた体は背景を少しだけ隠し、照り返しは背景に足す
        // 2枚目の描画先 (にじむ光) には何も足さない
        D3D11_BLEND_DESC blendDesc{};
        blendDesc.IndependentBlendEnable = TRUE;
        blendDesc.RenderTarget[0].BlendEnable = TRUE;
        blendDesc.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
        blendDesc.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        blendDesc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        blendDesc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO;
        blendDesc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
        blendDesc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        blendDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        blendDesc.RenderTarget[1].BlendEnable = FALSE;
        blendDesc.RenderTarget[1].RenderTargetWriteMask = 0;
        m_blend.Reset();
        device->CreateBlendState(&blendDesc, m_blend.GetAddressOf());
        m_initialized = true;
    }

    //  出ている糸をすべて消す
    void Clear() { m_strands.clear(); }

    //! 出ている糸の数 (ログ出力用)
    std::size_t GetStrandCount() const { return m_strands.size(); }

    //! 口の中に張っている糸の数
    int GetWebCount() const
    {
        int count = 0;
        for (const Strand& s : m_strands)
            count += s.phase == Phase::Web ? 1 : 0;
        return count;
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 発生と更新
    //--------------------------------------------------------------
    //!@{

    //  口の縁の点を設定する。毎フレーム、Update() より先に呼ぶ
    //! @param [in] lower 下あごの縁の点
    //! @param [in] upper 上あごの縁の点。同じ番号の下あごの点と向かい合う
    void SetMouth(const MouthPoints& lower, const MouthPoints& upper)
    {
        m_lower = lower;
        m_upper = upper;
        m_mouthValid = true;
    }

    //  口の中の、上あごと下あごの間に糸を1本張る
    //! @param [in] size 太さの目安
    //! @detail 縁を設定する前に呼んだ場合や、どの点にも糸が張っている場合は何もしません。
    void SpawnWeb(float size)
    {
        if (!m_mouthValid)
            return;
        // まだ糸が張っていない点から選ぶ
        std::array<int, SLOTS> free{};
        int freeCount = 0;
        for (int slot = 0; slot < SLOTS; ++slot)
        {
            bool used = false;
            for (const Strand& s : m_strands)
                used = used || (s.phase == Phase::Web && s.slot == slot);
            if (!used)
                free[freeCount++] = slot;
        }
        if (freeCount == 0)
            return;
        Strand s;
        s.phase = Phase::Web;
        s.fromWeb = true;
        s.rootUpper = true;
        s.slot = free[std::min(static_cast<int>(Random01() * freeCount), freeCount - 1)];
        s.size = size;
        const Vector3 top = m_upper[s.slot];
        const Vector3 bottom = m_lower[s.slot];
        const float chord = (bottom - top).Length();
        s.length = std::max(chord * WEB_SAG_MIN, size * 0.1f);
        // この長さまでは太さを保ち、これより伸びると細くなる
        s.startLength = std::max(s.length, size * 0.5f);
        s.breakLength = size * (1.6f + 1.6f * Random01());
        s.hangSeconds = 2.0f + 3.0f * Random01();
        s.count = POINTS;
        for (int i = 0; i < POINTS; ++i)
        {
            const float t = static_cast<float>(i) / static_cast<float>(POINTS - 1);
            s.pos[i] = top + (bottom - top) * t;
            s.prev[i] = s.pos[i];
            s.along[i] = t;
        }
        s.restLength = s.length / static_cast<float>(POINTS - 1);
        Push(s);
    }

    //  口の中に張っている糸をすべて切る。喘ぐのをやめて攻撃などで口を動かすときに呼ぶ
    //! @detail 切れた糸は、上あごと下あごの片に分かれて縁へ縮んで消えます。
    void BreakWebs()
    {
        for (Strand& s : m_strands)
        {
            if (s.phase == Phase::Web)
                s.breakNow = true;
        }
        SplitBrokenStrands();
    }

    //  口の脇の縁から糸を1本垂らす
    //! @param [in] size    太さの目安
    //! @param [in] groundY 床の高さ
    //! @detail 縁を設定する前に呼んだ場合は何もしません。
    void SpawnHanging(float size, float groundY)
    {
        if (!m_mouthValid)
            return;
        // 左右どちらかの縁の、前寄りの所から垂らす
        const int side = Random01() < 0.5f ? 0 : SLOTS / 2;
        const float pick = Random01();
        Strand s;
        s.phase = Phase::Hanging;
        s.rootUpper = false;
        s.slot = side + (pick < 0.25f ? 0 : (pick < 0.6f ? 1 : 2));
        s.size = size;
        s.groundY = groundY;
        s.hangSeconds = 1.2f + 1.4f * Random01();
        s.startLength = size * 0.5f;
        s.breakLength = size * (4.0f + 5.0f * Random01());
        s.count = POINTS;
        const Vector3 anchor = m_lower[s.slot];
        for (int i = 0; i < POINTS; ++i)
        {
            const float t = static_cast<float>(i) / static_cast<float>(POINTS - 1);
            s.pos[i] = anchor + Vector3(0.0f, -s.startLength * t, 0.0f);
            s.prev[i] = s.pos[i];
            s.along[i] = t;
        }
        s.length = s.startLength;
        s.restLength = s.startLength / static_cast<float>(POINTS - 1);
        Push(s);
    }

    //  糸を進め、消えたものを取り除く
    //! @param [in] deltaSeconds 前のフレームからの経過時間 (秒)
    //! @detail 計算は 1/120 秒ずつに区切って行います。区切りが粗いと、頭を速く振ったときに糸が伸び切って暴れます。
    void Update(float deltaSeconds)
    {
        if (deltaSeconds <= 0.0f)
            return;
        if (m_strands.empty())
        {
            m_prevLower = m_lower;
            m_prevUpper = m_upper;
            m_prevMouthValid = m_mouthValid;
            return;
        }
        // 長い停止の後に何十回も計算しないよう、1回に進める時間を抑える
        m_stepCarry += std::min(deltaSeconds, 0.1f);
        // 糸の端は縁へ動かすが、区切った計算の途中も滑らかに動くよう、前のフレームの縁から補間する
        const MouthPoints& lowerFrom = m_prevMouthValid ? m_prevLower : m_lower;
        const MouthPoints& upperFrom = m_prevMouthValid ? m_prevUpper : m_upper;
        const float total = m_stepCarry;
        float done = 0.0f;
        MouthPoints lower{};
        MouthPoints upper{};
        while (m_stepCarry >= STEP)
        {
            m_stepCarry -= STEP;
            done += STEP;
            const float blend = total > 0.0f ? std::clamp(done / total, 0.0f, 1.0f) : 1.0f;
            for (int k = 0; k < SLOTS; ++k)
            {
                lower[k] = lowerFrom[k] + (m_lower[k] - lowerFrom[k]) * blend;
                upper[k] = upperFrom[k] + (m_upper[k] - upperFrom[k]) * blend;
            }
            for (Strand& s : m_strands)
                Step(s, lower, upper);
            SplitBrokenStrands();
        }
        m_prevLower = m_lower;
        m_prevUpper = m_upper;
        m_prevMouthValid = m_mouthValid;
        m_strands.erase(
            std::remove_if(m_strands.begin(), m_strands.end(), [](const Strand& s) { return s.dead; }),
            m_strands.end());
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 描画
    //--------------------------------------------------------------
    //!@{

    //  糸を描く。キャラクターを描いた後に呼ぶ
    //! @param [in] viewMatrix       ビュー行列
    //! @param [in] projectionMatrix 透視投影行列。遠くの糸が1ピクセルより細くならないよう、画面での太さを求めるのに使う
    //! @param [in] screenHeight     画面の高さ (ピクセル)
    void Draw(const Matrix4x4& viewMatrix, const Matrix4x4& projectionMatrix, float screenHeight)
    {
        // カメラから距離 1 の所での 1 ピクセルの長さ
        m_pixelPerDistance = 2.0f / std::max(projectionMatrix._22 * screenHeight, 1e-3f);
        if (!m_initialized || m_strands.empty())
            return;
        // ビュー行列は行ベクトルの規約なので、列がカメラの基底になる
        m_right = Vector3(viewMatrix._11, viewMatrix._21, viewMatrix._31);
        m_up = Vector3(viewMatrix._12, viewMatrix._22, viewMatrix._32);
        m_camera = viewMatrix.Invert().Translation();
        m_quadCount = 0;
        for (const Strand& s : m_strands)
            AddStrand(s);
        if (m_quadCount == 0)
            return;
        // 前のフレームの板が残らないよう、使わない頂点は潰す
        for (std::size_t i = m_quadCount * 4; i < m_drawnVertices; ++i)
        {
            m_vertices[i].Position = Vector3(0.0f, 0.0f, 0.0f);
            m_vertices[i].Diffuse = Color(0.0f, 0.0f, 0.0f, 0.0f);
        }
        m_drawnVertices = m_quadCount * 4;
        m_vertexBuffer.Modify(m_vertices);

        m_shader.SetGPU();
        m_vertexBuffer.SetGPU();
        m_indexBuffer.SetGPU();
        Matrix4x4 world = Matrix4x4::Identity;
        Renderer::SetWorldMatrix(&world);
        ID3D11DeviceContext* context = Renderer::GetDeviceContext();
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        Renderer::DisableCulling(false);
        const float blendFactor[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        context->OMSetBlendState(m_blend.Get(), blendFactor, 0xffffffff);
        context->OMSetDepthStencilState(m_depthTestNoWrite.Get(), 0);
        context->DrawIndexed(static_cast<unsigned int>(m_quadCount * 6), 0, 0);
        Renderer::SetDepthEnable(true);
        Renderer::SetBlendState(BS_ALPHABLEND);
        Renderer::DisableCulling(true);
    }

    //!@}

private:
    //--------------------------------------------------------------
    //! @name 内部の型と定数
    //--------------------------------------------------------------
    //!@{

    static constexpr int POINTS = 10;                   //!< 1本の糸の点の数
    static constexpr std::size_t MAX_STRANDS = 16;      //!< 糸の上限 (切れた上下の片も1本と数える)
    static constexpr int SUBDIVIDE = 3;                 //!< 描くときに点の間を曲線で分ける数
    //! 板の上限。糸1本に、点の間の帯と、両端の玉と、しずくの玉
    static constexpr std::size_t MAX_QUADS = MAX_STRANDS * ((POINTS - 1) * SUBDIVIDE + 3);
    static constexpr float STEP = 1.0f / 120.0f;        //!< 計算を区切る時間 (秒)
    static constexpr int ITERATIONS = 8;                //!< 長さの拘束を解く回数

    //! 重力。ワールドの長さは 1m が約 10 のため、約 9.8m/s²
    static constexpr float GRAVITY = 98.0f;

    //! 1回の計算で残す速さの割合。粘りのある糸は空気より自分の粘りで揺れが収まる
    static constexpr float DAMPING = 0.992f;

    //! 先のしずくの重さ (糸の点の何倍か)。重いほど糸が先から伸び、しずくが振り子のように揺れる
    static constexpr float TIP_MASS = 3.0f;

    //! 頭に強く引かれて、本来の長さのこの倍まで伸ばされたら切れる
    static constexpr float SNAP_STRETCH = 1.9f;

    //! 垂れている糸がたるんだときに押し戻す強さ (伸ばされたときを 1 とした割合)
    static constexpr float SLACK_STIFFNESS = 0.25f;

    //! 1つ飛ばしの点の間を、本来の長さのこの倍より縮めない。2 でまっすぐ、小さいほど曲がりやすい
    static constexpr float BEND_MIN_RATIO = 1.5f;

    //! 曲がりにくさを効かせる強さ
    static constexpr float BEND_STIFFNESS = 0.35f;

    //! 付け根からしずくまでの直線の距離が、本来の長さのこの割合より短くなったら、糸を縮めてたるみを取る
    static constexpr float CONTRACT_RATIO = 0.9f;

    //! 口の中の糸の長さを、上下の縁の間の距離のこの倍の範囲に保つ。少したるんで下へ弧を描く
    //! 口を開けると下の値に引かれて伸び、閉じると上の値に押されて縮む
    static constexpr float WEB_SAG_MIN = 1.08f;
    static constexpr float WEB_SAG_MAX = 1.25f;

    //! 切れた後の片が縮み切るまでの時間 (秒)。口の中の糸の片は、垂れ下がる様子が見えるよう長めにする
    static constexpr float RECOIL_SECONDS = 0.22f;
    static constexpr float WEB_RECOIL_SECONDS = 0.45f;

    //! よだれの色。ほぼ無色の、わずかに青みのある透明
    static Color SalivaColor() { return Color(0.80f, 0.85f, 0.88f, 1.0f); }

    //--------------------------------------------------------------
    //! 糸の状態
    //--------------------------------------------------------------
    enum class Phase
    {
        Web,        //!< 口の中で、上あごと下あごの間に張っている
        Hanging,    //!< 口の脇の縁から垂れて伸びている
        Recoil,     //!< 切れた後、縁に残った片が縮んでいる
        Falling,    //!< 切れた後、下の片がしずくになって落ちている
    };

    //--------------------------------------------------------------
    //! よだれの糸1本
    //--------------------------------------------------------------
    struct Strand
    {
        std::array<Vector3, POINTS> pos{};      //!< 点の位置
        std::array<Vector3, POINTS> prev{};     //!< 1回前の計算での点の位置 (速さの代わり)
        std::array<float, POINTS> along{};      //!< 元の糸の端の一方を 0、もう一方を 1 とした位置。太さを決める
        int count = POINTS;                     //!< 使っている点の数
        Phase phase = Phase::Hanging;           //!< 状態
        bool fromWeb = false;                   //!< 口の中の糸 (と、それが切れた片) か
        int slot = 0;                           //!< 端を付ける口の縁の点の番号
        bool rootUpper = false;                 //!< 先頭の点を上あごに付けるか (false なら下あご)
        float age = 0.0f;                       //!< 状態が変わってからの時間 (秒)
        float size = 1.0f;                      //!< 太さの目安
        float hangSeconds = 1.5f;               //!< 出てから切れるまでの時間 (秒)
        float startLength = 1.0f;               //!< 出たときの長さ。口の中の糸は、これより伸びると細くなる
        float breakLength = 8.0f;               //!< 切れる長さ
        float length = 1.0f;                    //!< 糸の本来の長さ
        float restLength = 0.1f;                //!< 点の間の本来の長さ
        float shrinkFrom = 0.1f;                //!< 切れたときの点の間の長さ (縮む前)
        float groundY = 0.0f;                   //!< 床の高さ
        bool breakNow = false;                  //!< この計算で切る
        bool dead = false;                      //!< 消す
    };

    //!@}

    //  糸を加える。上限に達していたら一番古い糸を消す
    void Push(const Strand& s)
    {
        if (m_strands.size() >= MAX_STRANDS)
            m_strands.erase(m_strands.begin());
        m_strands.push_back(s);
    }

    //  糸を1区切り進める
    //! @param [in,out] s     糸
    //! @param [in]     lower この区切りでの下あごの縁の点
    //! @param [in]     upper この区切りでの上あごの縁の点
    void Step(Strand& s, const MouthPoints& lower, const MouthPoints& upper)
    {
        if (s.dead)
            return;
        s.age += STEP;
        const bool rootPinned = s.phase != Phase::Falling;
        const bool tipPinned = s.phase == Phase::Web;
        const Vector3 root = s.rootUpper ? upper[s.slot] : lower[s.slot];
        const Vector3 tipAnchor = lower[s.slot];

        // 本来の長さ
        // - 垂れる糸: 粘って少しずつ、終わり近くほど速く伸びる。頭が重力より速く下がって糸がたるんだら、
        //   糸は折れ曲がらずに縮んで短くなる (粘る液体はたるみを自分の中へ引き戻す)
        // - 口の中の糸: 上下の縁の間の距離に合わせて伸び縮みし、いつも少したるむ
        // - 切れた後の片: 上は縁へ、下はしずくへ縮む
        if (s.phase == Phase::Hanging)
        {
            const float t = std::clamp(s.age / s.hangSeconds, 0.0f, 1.0f);
            s.length += (s.breakLength - s.startLength) * 2.0f * t / s.hangSeconds * STEP;
            const float chord = (s.pos[s.count - 1] - root).Length();
            if (chord < s.length * CONTRACT_RATIO)
                s.length = std::max(chord / CONTRACT_RATIO, s.startLength);
            s.restLength = s.length / static_cast<float>(POINTS - 1);
        }
        else if (s.phase == Phase::Web)
        {
            const float chord = (tipAnchor - root).Length();
            s.length = std::clamp(s.length, chord * WEB_SAG_MIN, std::max(chord * WEB_SAG_MAX, s.size * 0.1f));
            s.restLength = s.length / static_cast<float>(POINTS - 1);
        }
        else
        {
            const float shrinkSeconds = s.phase == Phase::Falling ? 0.12f : (s.fromWeb ? WEB_RECOIL_SECONDS : RECOIL_SECONDS);
            const float t = std::clamp(s.age / shrinkSeconds, 0.0f, 1.0f);
            s.restLength = s.shrinkFrom * (1.0f - t) * (1.0f - t) + s.size * 0.02f;
            if (s.phase == Phase::Recoil && s.age >= shrinkSeconds + 0.05f)
            {
                s.dead = true;
                return;
            }
        }

        // ベルレ積分。前の位置との差を速さとみなすため、端が頭と一緒に動いた分の勢いも糸へ伝わる
        const Vector3 gravity(0.0f, -GRAVITY * STEP * STEP, 0.0f);
        const int last = s.count - 1;
        for (int i = 0; i < s.count; ++i)
        {
            if ((i == 0 && rootPinned) || (i == last && tipPinned))
            {
                s.prev[i] = s.pos[i];
                s.pos[i] = i == 0 ? root : tipAnchor;
                continue;
            }
            const Vector3 velocity = (s.pos[i] - s.prev[i]) * DAMPING;
            s.prev[i] = s.pos[i];
            s.pos[i] += velocity + gravity;
        }

        // 長さの拘束。切れた片は縮んで1つにまとまるよう、伸びにも縮みにも強く効かせる
        // 垂れている糸と口の中の糸は、伸ばされたときに強く縮め、たるんだときは弱く押し戻す。
        // 粘りのある糸は自分の重さでたるみ切らず、頭を上下に揺すっても折れ曲がって丸まらない
        // 垂れる糸の先の点は重いしずくなので、引き戻す量を小さくする
        const bool stretchy = s.phase == Phase::Hanging || s.phase == Phase::Web;
        for (int it = 0; it < ITERATIONS; ++it)
        {
            for (int i = 0; i < last; ++i)
            {
                const Vector3 d = s.pos[i + 1] - s.pos[i];
                const float length = d.Length();
                if (length < 1e-5f)
                    continue;
                const float stiffness = (stretchy && length < s.restLength) ? SLACK_STIFFNESS : 1.0f;
                const float wa = (i == 0 && rootPinned) ? 0.0f : 1.0f;
                float wb = 1.0f;
                if (i + 1 == last)
                    wb = tipPinned ? 0.0f : ((s.phase == Phase::Recoil) ? 1.0f : 1.0f / TIP_MASS);
                const float w = wa + wb;
                if (w <= 0.0f)
                    continue;
                const Vector3 correction = d * (stiffness * (length - s.restLength) / (length * w));
                s.pos[i] += correction * wa;
                s.pos[i + 1] -= correction * wb;
            }
            // 曲がりにくさ。1つ飛ばしの点の間が縮み過ぎたら押し広げ、糸が鋭く折れて鉤やぎざぎざの形にならないようにする
            if (!stretchy)
                continue;
            for (int i = 0; i + 2 < s.count; ++i)
            {
                const Vector3 d = s.pos[i + 2] - s.pos[i];
                const float length = d.Length();
                const float minLength = s.restLength * BEND_MIN_RATIO;
                if (length < 1e-5f || length >= minLength)
                    continue;
                const float wa = (i == 0 && rootPinned) ? 0.0f : 1.0f;
                const float wb = (i + 2 == last) ? (tipPinned ? 0.0f : 1.0f / TIP_MASS) : 1.0f;
                if (wa + wb <= 0.0f)
                    continue;
                const Vector3 correction = d * (BEND_STIFFNESS * (length - minLength) / (length * (wa + wb)));
                s.pos[i] += correction * wa;
                s.pos[i + 2] -= correction * wb;
            }
        }

        if (s.phase == Phase::Hanging)
        {
            // 時間が来たか、頭に強く引かれて伸ばされたら切れる
            float actual = 0.0f;
            for (int i = 0; i < last; ++i)
                actual += (s.pos[i + 1] - s.pos[i]).Length();
            const float rest = s.restLength * static_cast<float>(last);
            // 頭を床近くまで下げて先が床に着いた場合も、床に引かれて切れる
            const bool touched = s.pos[last].y <= s.groundY + s.size * 0.3f;
            if (s.age >= s.hangSeconds || actual > rest * SNAP_STRETCH || touched)
                s.breakNow = true;
        }
        else if (s.phase == Phase::Web)
        {
            // 口を大きく開けて伸ばされ切ったか、時間が来たら切れる
            if ((tipAnchor - root).Length() > s.breakLength || s.age >= s.hangSeconds)
                s.breakNow = true;
        }
        else if (s.phase == Phase::Falling)
        {
            // 床に着いたしずくは床に吸われたように消す。床に残る染みは敵が歩き去った後も残って目立つため描かない
            for (int i = 0; i < s.count; ++i)
            {
                if (s.pos[i].y <= s.groundY)
                {
                    s.dead = true;
                    break;
                }
            }
            if (s.age > 4.0f)
                s.dead = true;
        }
    }

    //  切れる糸を2本の片に分ける
    //! @detail 垂れる糸は、縁に残る上の片と、落ちる下の片に分けます。
    //!         口の中の糸は真ん中あたりで切り、上あごに残る片と下あごに残る片に分けます。どちらも縁へ縮みます。
    void SplitBrokenStrands()
    {
        const std::size_t n = m_strands.size();
        for (std::size_t k = 0; k < n; ++k)
        {
            if (!m_strands[k].breakNow)
                continue;
            Strand& s = m_strands[k];
            s.breakNow = false;
            Strand other = s;
            other.age = 0.0f;
            other.shrinkFrom = s.restLength;
            int cut = 0;
            if (s.phase == Phase::Web)
            {
                // 細く伸びた真ん中あたりで切れる。下の片は点の並びを逆にし、先頭の点を下あごに付ける
                cut = std::clamp(static_cast<int>(std::round((s.count - 1) * (0.35f + 0.3f * Random01()))), 1, s.count - 2);
                other.phase = Phase::Recoil;
                other.rootUpper = false;
                other.count = s.count - cut;
                for (int i = 0; i < other.count; ++i)
                {
                    other.pos[i] = s.pos[s.count - 1 - i];
                    other.prev[i] = s.prev[s.count - 1 - i];
                    other.along[i] = s.along[s.count - 1 - i];
                }
            }
            else
            {
                // 垂れる糸は付け根より細い真ん中あたりで切れる。上から 4 割の所
                cut = std::clamp(static_cast<int>(std::round((s.count - 1) * 0.4f)), 1, s.count - 2);
                other.phase = Phase::Falling;
                other.count = s.count - cut;
                for (int i = 0; i < other.count; ++i)
                {
                    other.pos[i] = s.pos[cut + i];
                    other.prev[i] = s.prev[cut + i];
                    other.along[i] = s.along[cut + i];
                }
            }
            s.phase = Phase::Recoil;
            s.age = 0.0f;
            s.count = cut + 1;
            s.shrinkFrom = s.restLength;
            if (m_strands.size() < MAX_STRANDS)
                m_strands.push_back(other);
        }
    }

    //  糸の太さ (半径) を求める
    //! @param [in] s     糸
    //! @param [in] along 元の糸の端の一方を 0、もう一方を 1 とした位置
    //! @detail 垂れる糸は、付け根は縁に溜まって太く、真ん中は細く伸ばされ、先の近くで急に太くなってしずくになります。
    //!         口の中の糸は、両端が縁に溜まって太く、真ん中は細く、伸びるほど全体が細くなります。
    static float Radius(const Strand& s, float along)
    {
        if (s.fromWeb)
        {
            const float e = std::abs(2.0f * along - 1.0f);
            const float e2 = e * e;
            const float thin = std::clamp(std::sqrt(s.startLength / std::max(s.length, 1e-3f)), 0.35f, 1.0f);
            return s.size * (0.04f + 0.06f * e2 * e2) * thin;
        }
        const float top = 1.0f - along;
        const float tip = along * along * along * along * along * along;
        float r = s.size * (0.045f + 0.07f * top * top * top + 0.10f * tip);
        // 垂れている間は、伸びるほど細くなる
        if (s.phase == Phase::Hanging)
        {
            const float stretch = std::clamp(s.restLength * (POINTS - 1) / std::max(s.breakLength, 1e-3f), 0.0f, 1.0f);
            r *= 1.15f - 0.35f * stretch;
        }
        return r;
    }

    //  Catmull-Rom 曲線で点の間を補間する
    static Vector3 CatmullRom(const Vector3& p0, const Vector3& p1, const Vector3& p2, const Vector3& p3, float t)
    {
        const float t2 = t * t;
        const float t3 = t2 * t;
        return (p1 * 2.0f + (p2 - p0) * t + (p0 * 2.0f - p1 * 5.0f + p2 * 4.0f - p3) * t2 +
            (p1 * 3.0f - p0 - p2 * 3.0f + p3) * t3) * 0.5f;
    }

    //  糸1本の板を積む。点の間を曲線で細かく分けた帯と、端の玉
    void AddStrand(const Strand& s)
    {
        if (s.count < 2)
            return;
        // 出たばかりの糸は、急に現れないよう薄い所から濃くする。切れて縁に残った片は、縮み切る前に薄れて消える
        float opacity = 1.0f;
        if (s.phase == Phase::Web || s.phase == Phase::Hanging)
            opacity = std::clamp(s.age / 0.12f, 0.0f, 1.0f);
        else if (s.phase == Phase::Recoil)
        {
            const float shrinkSeconds = s.fromWeb ? WEB_RECOIL_SECONDS : RECOIL_SECONDS;
            opacity = 1.0f - std::clamp((s.age - (shrinkSeconds - 0.1f)) / 0.15f, 0.0f, 1.0f);
        }

        // 曲線上の点と太さを並べる
        std::array<Vector3, POINTS * SUBDIVIDE + 1> points{};
        std::array<float, POINTS * SUBDIVIDE + 1> radii{};
        int pointCount = 0;
        for (int i = 0; i + 1 < s.count; ++i)
        {
            const Vector3& p0 = s.pos[std::max(i - 1, 0)];
            const Vector3& p1 = s.pos[i];
            const Vector3& p2 = s.pos[i + 1];
            const Vector3& p3 = s.pos[std::min(i + 2, s.count - 1)];
            for (int j = 0; j < SUBDIVIDE; ++j)
            {
                const float t = static_cast<float>(j) / static_cast<float>(SUBDIVIDE);
                points[pointCount] = CatmullRom(p0, p1, p2, p3, t);
                radii[pointCount] = Radius(s, s.along[i] + (s.along[i + 1] - s.along[i]) * t);
                ++pointCount;
            }
        }
        points[pointCount] = s.pos[s.count - 1];
        radii[pointCount] = Radius(s, s.along[s.count - 1]);
        ++pointCount;

        // 落ちている片は縮んで丸いしずくになっていくため、帯を細くする
        float strandScale = 1.0f;
        if (s.phase == Phase::Falling)
            strandScale = 1.0f - 0.7f * std::clamp(s.age / 0.12f, 0.0f, 1.0f);

        // 帯。点ごとに「糸の向き」と「カメラへの向き」の両方に直交する横向きへ太さ分広げる
        // 遠くで1ピクセルより細くなる所は、幅を2ピクセルに保ち、その分だけ薄くする (細い糸がちらついて消えないようにする)
        for (int i = 0; i + 1 < pointCount; ++i)
        {
            const Vector3 a = points[i];
            const Vector3 b = points[i + 1];
            const Vector3 ta = (points[std::min(i + 1, pointCount - 1)] - points[std::max(i - 1, 0)]);
            const Vector3 tb = (points[std::min(i + 2, pointCount - 1)] - points[i]);
            const Vector3 sa = SideAxis(a, ta);
            const Vector3 sb = SideAxis(b, tb);
            float ra = radii[i] * strandScale;
            float rb = radii[i + 1] * strandScale;
            const float alphaA = KeepPixelWidth(a, ra) * opacity;
            const float alphaB = KeepPixelWidth(b, rb) * opacity;
            PushQuad(a + sa * ra, a - sa * ra, b + sb * rb, b - sb * rb,
                sa, sa, sb, sb,
                Vector2(1.0f, 0.0f), Vector2(-1.0f, 0.0f), Vector2(1.0f, 0.0f), Vector2(-1.0f, 0.0f),
                Fx_WithAlpha(SalivaColor(), alphaA), Fx_WithAlpha(SalivaColor(), alphaB), 0.0f);
        }

        // 縁に付いている端には、帯と同じ太さの玉を置いて端を丸める (帯より大きいと白い玉が並んで見える)
        const int last = s.count - 1;
        if (s.phase != Phase::Falling)
            PushEndSphere(s.pos[0], Radius(s, s.along[0]), opacity);
        if (s.phase == Phase::Web)
            PushEndSphere(s.pos[last], Radius(s, s.along[last]), opacity);

        // 先のしずく。垂れる糸の先と落ちる片には帯の先の太さに合わせた玉を、
        // 口の中の糸が切れて縁に残った片には、切れ端に溜まる小さな玉を置く
        float tipRadius = 0.0f;
        if (s.phase == Phase::Hanging)
            tipRadius = Radius(s, 1.0f) * (0.85f + 0.25f * std::clamp(s.age / s.hangSeconds, 0.0f, 1.0f));
        else if (s.phase == Phase::Falling)
            tipRadius = s.size * 0.12f;
        else if (s.phase == Phase::Recoil && s.fromWeb)
            tipRadius = Radius(s, s.along[last]) * 1.8f;
        if (tipRadius > 0.0f)
            PushEndSphere(s.pos[last], tipRadius, opacity);
    }

    //  糸の端の玉を積む。画面で細すぎる玉は、幅を保ったまま薄くする
    void PushEndSphere(const Vector3& center, float radius, float opacity)
    {
        float r = radius;
        const float alpha = KeepPixelWidth(center, r) * opacity;
        PushSphere(center, r, Fx_WithAlpha(SalivaColor(), alpha));
    }

    //  帯を広げる横向きを求める。糸の向きとカメラへの向きの両方に直交する
    Vector3 SideAxis(const Vector3& point, const Vector3& tangent) const
    {
        Vector3 toCamera = m_camera - point;
        Vector3 side = tangent.Cross(toCamera);
        if (side.LengthSquared() < 1e-10f)
            side = m_right;
        side.Normalize();
        return side;
    }

    //  画面で細すぎる帯を、幅を保ったまま薄くする
    //! @param [in]     point  帯の点
    //! @param [in,out] radius 太さ (半径)。画面で 1 ピクセルより細ければ 1 ピクセル分に広げる
    //! @return 濃さに掛ける値。広げた割合だけ薄くし、画面に乗る量を元の細さと同じにする
    float KeepPixelWidth(const Vector3& point, float& radius) const
    {
        const float minRadius = (point - m_camera).Length() * m_pixelPerDistance * 1.0f;
        if (radius >= minRadius || minRadius <= 0.0f)
            return 1.0f;
        const float keep = radius / minRadius;
        radius = minRadius;
        return keep;
    }

    //  カメラへ向けた玉の板を積む
    void PushSphere(const Vector3& center, float radius, const Color& color)
    {
        const Vector3 r = m_right * radius;
        const Vector3 u = m_up * radius;
        PushQuad(center - r + u, center + r + u, center - r - u, center + r - u,
            m_right, m_right, m_right, m_right,
            Vector2(-1.0f, 1.0f), Vector2(1.0f, 1.0f), Vector2(-1.0f, -1.0f), Vector2(1.0f, -1.0f),
            color, color, 1.0f);
    }

    //  板を1枚積む
    //! @param [in] axis* 帯なら横向き、玉ならカメラの右向き。ピクセルステージで面の向きを求めるのに使う
    //! @param [in] uv*   帯なら x が横の位置 (-1〜1)、玉なら xy が板の中の位置 (-1〜1)
    //! @param [in] colorA 前の2頂点 (p0、p1) の色、colorB は後の2頂点の色
    //! @param [in] kind  0 で帯、1 で玉
    void PushQuad(const Vector3& p0, const Vector3& p1, const Vector3& p2, const Vector3& p3,
        const Vector3& a0, const Vector3& a1, const Vector3& a2, const Vector3& a3,
        const Vector2& t0, const Vector2& t1, const Vector2& t2, const Vector2& t3,
        const Color& colorA, const Color& colorB, float kind)
    {
        if (m_quadCount >= MAX_QUADS || (colorA.w <= 0.002f && colorB.w <= 0.002f))
            return;
        const Vector3 positions[4] = { p0, p1, p2, p3 };
        const Vector3 axes[4] = { a0, a1, a2, a3 };
        const Vector2 uvs[4] = { t0, t1, t2, t3 };
        for (int k = 0; k < 4; ++k)
        {
            VERTEX_3D& v = m_vertices[m_quadCount * 4 + k];
            v = VERTEX_3D{};
            v.Position = positions[k];
            v.Normal = axes[k];
            v.Diffuse = k < 2 ? colorA : colorB;
            v.TexCoord = uvs[k];
            v.BoneWeight[0] = m_camera.x;
            v.BoneWeight[1] = m_camera.y;
            v.BoneWeight[2] = m_camera.z;
            v.BoneWeight[3] = kind;
        }
        ++m_quadCount;
    }

    //  色の不透明度だけを置き換える
    static Color Fx_WithAlpha(Color c, float a)
    {
        c.w = std::clamp(a, 0.0f, 1.0f);
        return c;
    }

    //  0 以上 1 未満の乱数を返す。種が固定なので、同じ場面を何度でも再現できる
    float Random01()
    {
        m_random ^= m_random << 13;
        m_random ^= m_random >> 17;
        m_random ^= m_random << 5;
        return static_cast<float>(m_random & 0xFFFFFF) / static_cast<float>(0x1000000);
    }

    //--------------------------------------------------------------
    //! @name 状態
    //--------------------------------------------------------------
    //!@{

    std::vector<Strand> m_strands;              //!< 出ている糸
    MouthPoints m_lower{};                      //!< 下あごの縁の点
    MouthPoints m_upper{};                      //!< 上あごの縁の点
    bool m_mouthValid = false;                  //!< 縁の点が設定済みか
    MouthPoints m_prevLower{};                  //!< 前のフレームの下あごの縁の点
    MouthPoints m_prevUpper{};                  //!< 前のフレームの上あごの縁の点
    bool m_prevMouthValid = false;              //!< 前のフレームの縁の点があるか
    float m_stepCarry = 0.0f;                   //!< 区切りに満たず、次のフレームへ持ち越す時間
    uint32_t m_random = 0x2545F491u;            //!< 乱数の状態

    Vector3 m_right{ 1, 0, 0 };                 //!< カメラの右向き
    Vector3 m_up{ 0, 1, 0 };                    //!< カメラの上向き
    Vector3 m_camera{};                         //!< カメラの位置
    float m_pixelPerDistance = 0.001f;          //!< カメラから距離 1 の所での 1 ピクセルの長さ

    std::vector<VERTEX_3D> m_vertices;          //!< 頂点バッファーへ送る頂点
    std::size_t m_quadCount = 0;                //!< このフレームに積んだ板の数
    std::size_t m_drawnVertices = 0;            //!< 前のフレームに描いた頂点の数
    CVertexBuffer<VERTEX_3D> m_vertexBuffer;    //!< 頂点バッファー
    CIndexBuffer m_indexBuffer;                 //!< 頂点の並び
    CShader m_shader;                           //!< よだれを描くシェーダー
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> m_depthTestNoWrite;    //!< 深度を比べるが書き込まない設定
    Microsoft::WRL::ComPtr<ID3D11BlendState> m_blend;                      //!< 乗算済みアルファの合成
    bool m_initialized = false;                 //!< Initialize を終えたか

    //!@}
};
