//----------------------------------------------------------------------------
//! @file   RoarScreenDistortion.h
//! @brief  竜の咆哮の間、画面を歪ませて声の圧を見せる処理
//! @detail 衝撃波の輪・白い風切り・空気の震え・色収差・放射状のぶれ・集中線・周辺の暗さを、画面全体の描き直し1回で重ねます。
//!         シェーダーは shader/roarDistortion.hlsl です。
//----------------------------------------------------------------------------
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <d3d11.h>
#include <wrl/client.h>

#include "dx11helper.h"
#include "renderer.h"

//============================================================================
//! 咆哮の声の圧を、画面の歪みで見せるクラス
//! @detail 1フレームの流れは次のとおりです。
//!           Start      … 吠え始めた瞬間に、圧を掛ける秒数を渡す
//!           SpawnWave  … 口から衝撃波の輪を出すたびに呼ぶ。最初の輪は強く、続く輪は弱い
//!           Update     … 毎フレーム時間を進める
//!           Apply      … 3D の描画とエフェクトを描き終えた後、HUD を描く前に呼ぶ。口の画面上の位置を渡す
//!         吠えていない間は Apply で何もせず、負荷はかかりません。
//============================================================================
class RoarScreenDistortion
{
public:
    //--------------------------------------------------------------
    //! @name 初期化
    //--------------------------------------------------------------
    //!@{

    //  シェーダーと、画面の複製の画像を作る
    //! @retval true  作成に成功
    //! @retval false 作成に失敗。以降は何も描かない
    //! @detail デバイスだけを使い、デバイスコンテキストを使わないため、描画とは別のスレッドから呼び出せます。
    bool Init()
    {
        m_ready = false;
        ID3D11Device* device = Renderer::GetDevice();
        if (!device || !Renderer::GetSwapChain())
            return false;

        // 画面の複製は CopyResource で作るため、形式と大きさをバックバッファと同じにする
        D3D11_TEXTURE2D_DESC sceneDesc{};
        {
            ComPtr<ID3D11Texture2D> backBuffer;
            if (FAILED(Renderer::GetSwapChain()->GetBuffer(
                    0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(backBuffer.GetAddressOf()))))
                return false;
            backBuffer->GetDesc(&sceneDesc);
        }
        m_width = sceneDesc.Width;
        m_height = sceneDesc.Height;
        sceneDesc.Usage = D3D11_USAGE_DEFAULT;               // GPU だけで読み書きする
        sceneDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;    // 描画先にはせず、シェーダーから読み出すだけ
        sceneDesc.CPUAccessFlags = 0;                        // CPU からは読み書きしない
        sceneDesc.MiscFlags = 0;                             // バックバッファの設定を引き継がない
        if (FAILED(device->CreateTexture2D(&sceneDesc, nullptr, m_sceneTexture.ReleaseAndGetAddressOf())) ||
            FAILED(device->CreateShaderResourceView(m_sceneTexture.Get(), nullptr, m_sceneSRV.ReleaseAndGetAddressOf())))
            return false;

        ComPtr<ID3DBlob> vsCode;
        if (FAILED(CompileShaderFromFile(SHADER_FILE, "VSFullscreen", "vs_5_0", vsCode.GetAddressOf())) ||
            FAILED(device->CreateVertexShader(vsCode->GetBufferPointer(), vsCode->GetBufferSize(),
                nullptr, m_fullscreenVS.ReleaseAndGetAddressOf())))
            return false;
        if (!CreatePixelShader(device, SHADER_FILE, "PSRoar", "ps_5_0", m_roarPS.ReleaseAndGetAddressOf()))
            return false;
        if (!CreateConstantBufferWrite(device, sizeof(Params), m_paramsBuffer.ReleaseAndGetAddressOf()))
            return false;

        D3D11_SAMPLER_DESC samplerDesc{};
        samplerDesc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;     // ずらした位置の色を、隣の画素と線形補間して読み出す
        samplerDesc.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;       // 画面の外は端の画素の色を使い、反対側の色を混ぜない
        samplerDesc.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;       // 画面の外は端の画素の色を使い、反対側の色を混ぜない
        samplerDesc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;       // 2D の画像では使われない
        samplerDesc.MaxLOD = D3D11_FLOAT32_MAX;                   // ミップレベルを制限しない
        if (FAILED(device->CreateSamplerState(&samplerDesc, m_sampler.ReleaseAndGetAddressOf())))
            return false;

        // 画面全体を覆う三角形を描くため、面の向きによらず描き、深度は判定も書き込みもしない。合成もしない
        D3D11_RASTERIZER_DESC rasterizerDesc{};
        rasterizerDesc.FillMode = D3D11_FILL_SOLID;
        rasterizerDesc.CullMode = D3D11_CULL_NONE;
        rasterizerDesc.DepthClipEnable = TRUE;
        if (FAILED(device->CreateRasterizerState(&rasterizerDesc, m_rasterizer.ReleaseAndGetAddressOf())))
            return false;
        D3D11_DEPTH_STENCIL_DESC depthDesc{};
        depthDesc.DepthEnable = FALSE;
        depthDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        depthDesc.DepthFunc = D3D11_COMPARISON_ALWAYS;
        if (FAILED(device->CreateDepthStencilState(&depthDesc, m_depthOff.ReleaseAndGetAddressOf())))
            return false;
        D3D11_BLEND_DESC opaqueDesc{};
        opaqueDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        if (FAILED(device->CreateBlendState(&opaqueDesc, m_blendOpaque.ReleaseAndGetAddressOf())))
            return false;

        m_ready = true;
        return true;
    }

    //  出ている歪みをすべて消す
    void Clear()
    {
        m_elapsed = 0.0f;
        m_duration = 0.0f;
        m_wavesSpawned = 0;
        for (Wave& wave : m_waves)
            wave = Wave{};
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 設定と取得
    //--------------------------------------------------------------
    //!@{

    //  歪みを掛けるかを設定する (見比べ用)
    //! @param [in] enabled false の場合は Apply で何もしない
    void SetEnabled(bool enabled) { m_enabled = enabled; }

    //  歪みを掛けるかを取得する
    //! @return 掛けるなら true
    bool IsEnabled() const { return m_enabled; }

    //  今の声の圧の強さ (0〜1) を取得する (記録用)
    //! @return 強さ
    float GetIntensity() const { return Intensity(); }

    //  描くものがあるかを取得する
    //! @return 吠えている間か、輪が残っている間は true
    bool IsActive() const
    {
        if (Intensity() > 0.0f)
            return true;
        for (const Wave& wave : m_waves)
        {
            if (wave.life > 0.0f)
                return true;
        }
        return false;
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 出す・進める
    //--------------------------------------------------------------
    //!@{

    //  吠え始めた。指定の秒数のあいだ声の圧を掛ける
    //! @param [in] seconds 圧を掛ける秒数。終わりの FADE_OUT_SECONDS で弱めて消す
    //! @detail 吠えている途中で呼ばれたときは、残りの長い方に合わせ、立ち上がりはやり直さない
    void Start(float seconds)
    {
        if (Intensity() > 0.0f)
        {
            m_duration = std::max(m_duration, m_elapsed + seconds);
            return;
        }
        m_elapsed = 0.0f;
        m_duration = seconds;
        m_wavesSpawned = 0;
    }

    //  口から衝撃波の輪を1つ出す
    //! @detail 吠えた瞬間の1つめを強く、続く輪は弱くする。毎回同じ強さだと、画面が揺れ続けて何が起きたか分からなくなる
    void SpawnWave()
    {
        const bool first = m_wavesSpawned == 0;
        ++m_wavesSpawned;
        // 一番古い (残りの短い) 輪を上書きする
        Wave* slot = &m_waves[0];
        for (Wave& wave : m_waves)
        {
            if (wave.life <= 0.0f)
            {
                slot = &wave;
                break;
            }
            if (wave.life - wave.age < slot->life - slot->age)
                slot = &wave;
        }
        slot->age = 0.0f;
        slot->life = first ? FIRST_WAVE_SECONDS : WAVE_SECONDS;
        slot->strength = first ? FIRST_WAVE_PUSH : WAVE_PUSH;
        slot->vapor = first ? FIRST_WAVE_VAPOR : WAVE_VAPOR;
    }

    //  時間を進める
    //! @param [in] deltaSeconds 前のフレームからの秒数
    void Update(float deltaSeconds)
    {
        if (m_duration > 0.0f)
        {
            m_elapsed += deltaSeconds;
            if (m_elapsed >= m_duration)
            {
                m_elapsed = 0.0f;
                m_duration = 0.0f;
            }
        }
        for (Wave& wave : m_waves)
        {
            if (wave.life <= 0.0f)
                continue;
            wave.age += deltaSeconds;
            if (wave.age >= wave.life)
                wave = Wave{};
        }
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 描画
    //--------------------------------------------------------------
    //!@{

    //  今の画面へ歪みを掛ける。3D の描画とエフェクトを描き終えた後、HUD を描く前に呼ぶ
    //! @param [in] centerU 口の画面上の横の位置 (UV、0〜1)
    //! @param [in] centerV 口の画面上の縦の位置 (UV、0〜1)
    //! @param [in] visible 口が画面の前方にあるか。後ろにあるときは衝撃波の輪を弱め、画面の中心から広げる
    void Apply(float centerU, float centerV, bool visible)
    {
        if (!m_ready || !m_enabled || !IsActive())
            return;
        ID3D11DeviceContext* context = Renderer::GetDeviceContext();

        // 後に続く描画へ影響しないよう、今の描画の状態を保存しておき、最後に戻す
        ComPtr<ID3D11VertexShader> savedVS;
        ComPtr<ID3D11PixelShader> savedPS;
        ComPtr<ID3D11GeometryShader> savedGS;
        ComPtr<ID3D11InputLayout> savedLayout;
        ComPtr<ID3D11RasterizerState> savedRasterizer;
        ComPtr<ID3D11BlendState> savedBlend;
        ComPtr<ID3D11DepthStencilState> savedDepth;
        float savedBlendFactor[4]{};
        UINT savedSampleMask = 0xffffffff;
        UINT savedStencilRef = 0;
        D3D11_PRIMITIVE_TOPOLOGY savedTopology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
        UINT viewportCount = 1;
        D3D11_VIEWPORT savedViewport{};
        context->VSGetShader(savedVS.GetAddressOf(), nullptr, nullptr);
        context->PSGetShader(savedPS.GetAddressOf(), nullptr, nullptr);
        context->GSGetShader(savedGS.GetAddressOf(), nullptr, nullptr);
        context->IAGetInputLayout(savedLayout.GetAddressOf());
        context->IAGetPrimitiveTopology(&savedTopology);
        context->RSGetState(savedRasterizer.GetAddressOf());
        context->RSGetViewports(&viewportCount, &savedViewport);
        context->OMGetBlendState(savedBlend.GetAddressOf(), savedBlendFactor, &savedSampleMask);
        context->OMGetDepthStencilState(savedDepth.GetAddressOf(), &savedStencilRef);

        // バックバッファは読み出しと書き込みを同時にできないため、今の画面を複製してから、歪ませた色で上書きする
        ComPtr<ID3D11Texture2D> backBuffer;
        if (SUCCEEDED(Renderer::GetSwapChain()->GetBuffer(
                0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(backBuffer.GetAddressOf()))))
        {
            context->CopyResource(m_sceneTexture.Get(), backBuffer.Get());
            UploadParams(centerU, centerV, visible);

            ID3D11RenderTargetView* mainTarget = Renderer::GetMainRenderTargetView();
            context->OMSetRenderTargets(1, &mainTarget, nullptr);
            context->IASetInputLayout(nullptr);
            context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            context->VSSetShader(m_fullscreenVS.Get(), nullptr, 0);
            context->GSSetShader(nullptr, nullptr, 0);
            context->PSSetShader(m_roarPS.Get(), nullptr, 0);
            context->RSSetState(m_rasterizer.Get());
            const float zero[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
            context->OMSetBlendState(m_blendOpaque.Get(), zero, 0xffffffff);
            context->OMSetDepthStencilState(m_depthOff.Get(), 0);
            D3D11_VIEWPORT viewport{};
            viewport.Width = static_cast<float>(m_width);
            viewport.Height = static_cast<float>(m_height);
            viewport.MaxDepth = 1.0f;
            context->RSSetViewports(1, &viewport);
            context->PSSetConstantBuffers(PARAMS_SLOT, 1, m_paramsBuffer.GetAddressOf());
            context->PSSetSamplers(SAMPLER_SLOT, 1, m_sampler.GetAddressOf());
            context->PSSetShaderResources(SRV_SLOT, 1, m_sceneSRV.GetAddressOf());
            context->Draw(3, 0);
        }

        // 画面の複製をシェーダーから外し、状態を戻す
        ID3D11ShaderResourceView* nullView = nullptr;
        context->PSSetShaderResources(SRV_SLOT, 1, &nullView);
        Renderer::RestoreMainRenderTarget();
        if (viewportCount > 0)
            context->RSSetViewports(1, &savedViewport);
        context->VSSetShader(savedVS.Get(), nullptr, 0);
        context->PSSetShader(savedPS.Get(), nullptr, 0);
        context->GSSetShader(savedGS.Get(), nullptr, 0);
        context->IASetInputLayout(savedLayout.Get());
        context->IASetPrimitiveTopology(savedTopology);
        context->RSSetState(savedRasterizer.Get());
        context->OMSetBlendState(savedBlend.Get(), savedBlendFactor, savedSampleMask);
        context->OMSetDepthStencilState(savedDepth.Get(), savedStencilRef);
    }

    //!@}

private:
    //--------------------------------------------------------------
    //! @name 内部の型
    //--------------------------------------------------------------
    //!@{

    //! 同時に描く衝撃波の輪の数。shader/roarDistortion.hlsl の MAX_WAVES と合わせる
    static constexpr int MAX_WAVES = 4;

    //--------------------------------------------------------------
    //! 衝撃波の輪1つ
    //--------------------------------------------------------------
    struct Wave
    {
        float age = 0.0f;         //!< 出てからの秒数
        float life = 0.0f;        //!< 消えるまでの秒数。0 なら使っていない
        float strength = 0.0f;    //!< 出た瞬間に押し出す量 (画面の高さを1とする)
        float vapor = 0.0f;       //!< 白い風切りの濃さの最大
    };

    //--------------------------------------------------------------
    //! シェーダーへ渡す定数
    //! @detail シェーダー側の cbuffer RoarDistortionParams (b12) と並びを合わせます。
    //--------------------------------------------------------------
    struct Params
    {
        float Center[2];             //!< 口の画面上の位置 (UV)
        float Texel[2];              //!< 画面の1ピクセルの UV の大きさ
        float Aspect;                //!< 画面の幅 ÷ 高さ
        float Intensity;             //!< 声の圧の強さ (0〜1)
        float Time;                  //!< 吠え始めてからの秒数
        float Lines;                 //!< 集中線の強さ (0〜1)
        float Waves[MAX_WAVES][4];   //!< 衝撃波の輪。半径・帯の幅・押し出す量・白い風切りの濃さ
    };

    //!@}
    //--------------------------------------------------------------
    //! @name 内部の処理
    //--------------------------------------------------------------
    //!@{

    //  0〜1 をなめらかにつなぐ
    static float SmoothStep01(float x)
    {
        x = std::clamp(x, 0.0f, 1.0f);
        return x * x * (3.0f - 2.0f * x);
    }

    //  今の声の圧の強さ (0〜1) を求める
    //! @detail 吠えた瞬間に一気に立ち上げ、吠えている間は声の震えに合わせて脈打たせ、終わり際に弱めて消す
    float Intensity() const
    {
        if (m_duration <= 0.0f)
            return 0.0f;
        const float rise = SmoothStep01(m_elapsed / RISE_SECONDS);
        const float fall = SmoothStep01((m_duration - m_elapsed) / FADE_OUT_SECONDS);
        // 立ち上がりの直後に一段強く打ち、その後は少し下げた強さで震えさせる
        const float punch = 1.0f + PUNCH * std::exp(-m_elapsed / PUNCH_SECONDS);
        const float tremble = 1.0f - TREMBLE * (0.5f + 0.5f * std::sin(m_elapsed * TREMBLE_HZ * 6.2831853f));
        return std::clamp(rise * fall * SUSTAIN * punch * tremble, 0.0f, 1.0f);
    }

    //  集中線の強さ (0〜1) を求める
    //! @detail 最初の衝撃波が画面に広がった後から入れ、吠えている間は出し続け、終わり際に消す
    float LinesAmount() const
    {
        if (m_duration <= 0.0f)
            return 0.0f;
        const float rise = SmoothStep01((m_elapsed - LINES_DELAY_SECONDS) / LINES_RISE_SECONDS);
        const float fall = SmoothStep01((m_duration - m_elapsed) / FADE_OUT_SECONDS);
        return rise * fall;
    }

    //  シェーダーへ渡す値を書き込む
    void UploadParams(float centerU, float centerV, bool visible)
    {
        Params params{};
        // 口が後ろにあるときは画面の中心から広げる
        params.Center[0] = visible ? centerU : 0.5f;
        params.Center[1] = visible ? centerV : 0.5f;
        params.Texel[0] = 1.0f / static_cast<float>(m_width);
        params.Texel[1] = 1.0f / static_cast<float>(m_height);
        params.Aspect = static_cast<float>(m_width) / static_cast<float>(m_height);
        params.Intensity = Intensity();
        params.Time = m_elapsed;
        params.Lines = LinesAmount();
        for (int i = 0; i < MAX_WAVES; ++i)
        {
            const Wave& wave = m_waves[i];
            if (wave.life <= 0.0f)
                continue;
            const float t = std::clamp(wave.age / wave.life, 0.0f, 1.0f);
            // 出た直後ほど速く広がり、だんだん遅くなる。画面の端を越えるまで広げる
            const float spread = 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
            params.Waves[i][0] = WAVE_MAX_RADIUS * spread;
            params.Waves[i][1] = WAVE_WIDTH_START + (WAVE_WIDTH_END - WAVE_WIDTH_START) * t;
            // 広がるほど弱める。最初の一瞬で消えないよう、2乗ではなく1.5乗で弱める
            params.Waves[i][2] = wave.strength * std::pow(1.0f - t, 1.5f) * (visible ? 1.0f : 0.5f);
            // 白い風切りは出た瞬間に一気に濃くし、広がるにつれて薄くする。押し出しより早く消し、画面の端で白い枠にならないようにする
            params.Waves[i][3] = wave.vapor * SmoothStep01(t / VAPOR_RISE) * (1.0f - SmoothStep01(t / VAPOR_FADE_END)) *
                (visible ? 1.0f : 0.5f);
        }
        ID3D11DeviceContext* context = Renderer::GetDeviceContext();
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (SUCCEEDED(context->Map(m_paramsBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
        {
            std::memcpy(mapped.pData, &params, sizeof(params));
            context->Unmap(m_paramsBuffer.Get(), 0);
        }
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 定数
    //--------------------------------------------------------------
    //!@{

    //! シェーダーのファイル
    static constexpr const char* SHADER_FILE = "shader/roarDistortion.hlsl";

    //! テクスチャの番号。t0 はマテリアル、t1 は影、t2〜t4 はモーションブラー、t5 は光のにじみが使う
    static constexpr UINT SRV_SLOT = 6;
    static constexpr UINT SAMPLER_SLOT = 4;   //!< サンプラーの番号。s2 はモーションブラー、s3 は光のにじみが使う
    static constexpr UINT PARAMS_SLOT = 12;   //!< 定数バッファの番号。b10 はモーションブラー、b11 は光のにじみが使う

    static constexpr float RISE_SECONDS = 0.06f;       //!< 吠えた瞬間から最大になるまでの秒数
    static constexpr float FADE_OUT_SECONDS = 0.45f;   //!< 終わり際に弱めて消す秒数
    static constexpr float SUSTAIN = 0.72f;            //!< 吠えている間の強さ
    static constexpr float PUNCH = 0.40f;              //!< 吠えた瞬間に上乗せする強さ (SUSTAIN に対する割合)
    static constexpr float PUNCH_SECONDS = 0.18f;      //!< 上乗せが引くまでの秒数
    static constexpr float TREMBLE = 0.30f;            //!< 声の震えで強さを下げる量
    static constexpr float TREMBLE_HZ = 11.0f;         //!< 声の震えの速さ (1秒の回数)

    static constexpr float FIRST_WAVE_SECONDS = 0.70f; //!< 吠えた瞬間の衝撃波が画面の外へ抜けるまでの秒数
    static constexpr float FIRST_WAVE_PUSH = 0.045f;   //!< 吠えた瞬間の衝撃波が押し出す量 (画面の高さを1とする)
    static constexpr float WAVE_SECONDS = 0.55f;       //!< 続く衝撃波が抜けるまでの秒数
    static constexpr float WAVE_PUSH = 0.018f;         //!< 続く衝撃波が押し出す量
    static constexpr float WAVE_MAX_RADIUS = 1.9f;     //!< 衝撃波が広がる半径の最大 (画面の高さを1とする。画面の隅まで届く)
    static constexpr float WAVE_WIDTH_START = 0.05f;   //!< 出た瞬間の帯の幅
    static constexpr float WAVE_WIDTH_END = 0.16f;     //!< 抜けるときの帯の幅

    static constexpr float FIRST_WAVE_VAPOR = 0.85f;   //!< 吠えた瞬間の衝撃波の白い風切りの濃さ
    static constexpr float WAVE_VAPOR = 0.35f;         //!< 続く衝撃波の白い風切りの濃さ
    static constexpr float VAPOR_RISE = 0.06f;         //!< 白い風切りが最大になるまで (輪の寿命に対する割合)
    static constexpr float VAPOR_FADE_END = 0.85f;     //!< 白い風切りが消えきるまで (輪の寿命に対する割合)

    static constexpr float LINES_DELAY_SECONDS = 0.15f; //!< 吠えてから集中線を入れ始めるまでの秒数 (最初の衝撃波が画面に広がった後)
    static constexpr float LINES_RISE_SECONDS = 0.20f;  //!< 集中線が最大になるまでの秒数

    //!@}
    //--------------------------------------------------------------
    //! @name 保持する資源と状態
    //--------------------------------------------------------------
    //!@{

    ComPtr<ID3D11Texture2D> m_sceneTexture;          //!< 歪ませる前の画面の複製
    ComPtr<ID3D11ShaderResourceView> m_sceneSRV;     //!< 画面の複製の読み込み用のビュー
    ComPtr<ID3D11VertexShader> m_fullscreenVS;       //!< 画面全体を覆う頂点シェーダー
    ComPtr<ID3D11PixelShader> m_roarPS;              //!< 歪ませるシェーダー
    ComPtr<ID3D11Buffer> m_paramsBuffer;             //!< 定数バッファ
    ComPtr<ID3D11SamplerState> m_sampler;            //!< 線形、クランプのサンプラー
    ComPtr<ID3D11RasterizerState> m_rasterizer;      //!< 裏面も描くラスタライザー状態
    ComPtr<ID3D11DepthStencilState> m_depthOff;      //!< 深度を使わない状態
    ComPtr<ID3D11BlendState> m_blendOpaque;          //!< 上書き

    std::array<Wave, MAX_WAVES> m_waves{};           //!< 出ている衝撃波の輪
    float m_elapsed = 0.0f;                          //!< 吠え始めてからの秒数
    float m_duration = 0.0f;                         //!< 圧を掛ける秒数。0 なら吠えていない
    int m_wavesSpawned = 0;                          //!< 吠え始めてから出した輪の数
    UINT m_width = 0;                                //!< 画面の幅
    UINT m_height = 0;                               //!< 画面の高さ
    bool m_ready = false;                            //!< Init に成功したか
    bool m_enabled = true;                           //!< 歪みを掛けるか

    //!@}
};
