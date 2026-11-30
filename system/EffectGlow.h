#pragma once

#include <algorithm>
#include <array>
#include <cstring>
#include <d3d11.h>
#include <wrl/client.h>

#include "dx11helper.h"
#include "renderer.h"

/**
 * @class EffectGlow
 * @brief エフェクト(火花・炎・剣の軌跡)の光を、まわりへにじませる。
 *
 * @details
 * 光る板を画面へ足すだけだと「明るい色の板」にしか見えず、明るい砂の床の上では特に安っぽい。
 * 光っているものは、まわりの空気までぼんやり明るく見えるので、その「にじみ」を後から足す。
 *
 * 画面全体の明るい所をにじませる(一般的なブルーム)と、昼の明るい床や空までにじんでしまう。
 * そこで、エフェクトを描くときに光の分だけを別の画像(m_glow)へも書き出し(effectPS.hlsl の
 * SV_Target1)、それだけをぼかして画面へ足す。
 *
 * 流れ(1フレーム):
 *   BeginEffects() … 描画先に光の画像を足す(エフェクトを描く直前)
 *   (EffectBatch で火花・炎・軌跡を描く)
 *   EndEffects()   … 描画先を戻し、光をぼかして画面へ足す
 *
 * 初期化に失敗したとき・無効にしたときは何もしない(エフェクトは光のにじみなしで描かれる)。
 */
class EffectGlow
{
public:
    static EffectGlow& Get()
    {
        static EffectGlow instance;
        return instance;
    }

    bool Init()
    {
        m_ready = false;
        ID3D11Device* device = Renderer::GetDevice();
        if (!device || !Renderer::GetSwapChain())
            return false;

        D3D11_TEXTURE2D_DESC backDesc{};
        {
            ComPtr<ID3D11Texture2D> backBuffer;
            if (FAILED(Renderer::GetSwapChain()->GetBuffer(
                    0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(backBuffer.GetAddressOf()))))
                return false;
            backBuffer->GetDesc(&backDesc);
        }
        m_width = backDesc.Width;
        m_height = backDesc.Height;

        ComPtr<ID3DBlob> vsCode;
        if (FAILED(CompileShaderFromFile(SHADER_FILE, "VSFullscreen", "vs_5_0", vsCode.GetAddressOf())) ||
            FAILED(device->CreateVertexShader(vsCode->GetBufferPointer(), vsCode->GetBufferSize(),
                nullptr, m_fullscreenVS.ReleaseAndGetAddressOf())))
            return false;
        if (!CreatePixelShader(device, SHADER_FILE, "PSDownsample", "ps_5_0", m_downsamplePS.ReleaseAndGetAddressOf()) ||
            !CreatePixelShader(device, SHADER_FILE, "PSUpsample", "ps_5_0", m_upsamplePS.ReleaseAndGetAddressOf()))
            return false;

        // 光の画像。1より明るい値も持てる形式にする(白熱した芯は強くにじませたい)。
        // 本描画と同時に書くので、大きさは画面と同じにする。
        UINT w = m_width, h = m_height;
        for (std::size_t i = 0; i < m_levels.size(); ++i)
        {
            if (!CreateTarget(w, h, m_levels[i]))
                return false;
            w = std::max<UINT>(1, w / 2);
            h = std::max<UINT>(1, h / 2);
        }

        if (!CreateConstantBufferWrite(device, sizeof(Params), m_paramsBuffer.ReleaseAndGetAddressOf()))
            return false;

        D3D11_SAMPLER_DESC samplerDesc{};
        samplerDesc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        samplerDesc.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
        samplerDesc.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
        samplerDesc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        samplerDesc.MaxLOD = D3D11_FLOAT32_MAX;
        if (FAILED(device->CreateSamplerState(&samplerDesc, m_sampler.ReleaseAndGetAddressOf())))
            return false;

        D3D11_BLEND_DESC addDesc{};
        addDesc.RenderTarget[0].BlendEnable = TRUE;
        addDesc.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
        addDesc.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
        addDesc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        addDesc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO;
        addDesc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
        addDesc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        addDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        if (FAILED(device->CreateBlendState(&addDesc, m_blendAdd.ReleaseAndGetAddressOf())))
            return false;
        D3D11_BLEND_DESC opaqueDesc{};
        opaqueDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        if (FAILED(device->CreateBlendState(&opaqueDesc, m_blendOpaque.ReleaseAndGetAddressOf())))
            return false;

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

        m_ready = true;
        return true;
    }

    bool IsReady() const { return m_ready; }
    bool IsEnabled() const { return m_enabled; }
    void SetEnabled(bool enabled) { m_enabled = enabled; }
    float GetIntensity() const { return m_intensity; }
    void SetIntensity(float intensity) { m_intensity = intensity; }

    /** これ以降に描くエフェクトの光を、光の画像へも書き出す。 */
    void BeginEffects()
    {
        m_active = false;
        if (!m_ready || !m_enabled)
            return;
        ID3D11DeviceContext* context = Renderer::GetDeviceContext();
        const float clear[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        context->ClearRenderTargetView(m_levels[0].rtv.Get(), clear);
        ID3D11RenderTargetView* targets[2] = { Renderer::GetMainRenderTargetView(), m_levels[0].rtv.Get() };
        context->OMSetRenderTargets(2, targets, Renderer::GetMainDepthStencilView());
        m_active = true;
    }

    /** 描画先を戻し、書き出した光をぼかして画面へ足す。 */
    void EndEffects()
    {
        if (!m_active)
            return;
        m_active = false;
        ID3D11DeviceContext* context = Renderer::GetDeviceContext();

        // 今の描画の状態を控えておき、最後に戻す。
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
        context->VSGetShader(savedVS.GetAddressOf(), nullptr, nullptr);
        context->PSGetShader(savedPS.GetAddressOf(), nullptr, nullptr);
        context->GSGetShader(savedGS.GetAddressOf(), nullptr, nullptr);
        context->IAGetInputLayout(savedLayout.GetAddressOf());
        context->IAGetPrimitiveTopology(&savedTopology);
        context->RSGetState(savedRasterizer.GetAddressOf());
        context->OMGetBlendState(savedBlend.GetAddressOf(), savedBlendFactor, &savedSampleMask);
        context->OMGetDepthStencilState(savedDepth.GetAddressOf(), &savedStencilRef);

        ID3D11RenderTargetView* nullTargets[2] = { nullptr, nullptr };
        ID3D11ShaderResourceView* nullView = nullptr;
        context->OMSetRenderTargets(2, nullTargets, nullptr);
        context->IASetInputLayout(nullptr);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(m_fullscreenVS.Get(), nullptr, 0);
        context->GSSetShader(nullptr, nullptr, 0);
        context->RSSetState(m_rasterizer.Get());
        context->OMSetDepthStencilState(m_depthOff.Get(), 0);
        context->PSSetSamplers(SAMPLER_SLOT, 1, m_sampler.GetAddressOf());
        context->VSSetConstantBuffers(PARAMS_SLOT, 1, m_paramsBuffer.GetAddressOf());
        context->PSSetConstantBuffers(PARAMS_SLOT, 1, m_paramsBuffer.GetAddressOf());
        const float zero[4] = { 0.0f, 0.0f, 0.0f, 0.0f };

        // 縮めながらぼかす(上書き)。
        context->PSSetShader(m_downsamplePS.Get(), nullptr, 0);
        context->OMSetBlendState(m_blendOpaque.Get(), zero, 0xffffffff);
        for (std::size_t i = 1; i < m_levels.size(); ++i)
            Pass(m_levels[i - 1], m_levels[i], 1.0f, false);

        // 小さい方から拡大して、ひとつ大きい段へ足していく(広いにじみ+狭いにじみ)。
        context->PSSetShader(m_upsamplePS.Get(), nullptr, 0);
        context->OMSetBlendState(m_blendAdd.Get(), zero, 0xffffffff);
        for (std::size_t i = m_levels.size() - 1; i >= 2; --i)
            Pass(m_levels[i], m_levels[i - 1], 1.0f, false);

        // 半分の大きさの段を、画面へ足す。
        Level screen;
        screen.rtv = Renderer::GetMainRenderTargetView();
        screen.width = m_width;
        screen.height = m_height;
        Pass(m_levels[1], screen, m_intensity, true);

        // 元へ戻す。光の画像は外しておかないと、次のフレームに描画先として使えない。
        context->PSSetShaderResources(SRV_SLOT, 1, &nullView);
        Renderer::RestoreMainRenderTarget();
        context->VSSetShader(savedVS.Get(), nullptr, 0);
        context->PSSetShader(savedPS.Get(), nullptr, 0);
        context->GSSetShader(savedGS.Get(), nullptr, 0);
        context->IASetInputLayout(savedLayout.Get());
        context->IASetPrimitiveTopology(savedTopology);
        context->RSSetState(savedRasterizer.Get());
        context->OMSetBlendState(savedBlend.Get(), savedBlendFactor, savedSampleMask);
        context->OMSetDepthStencilState(savedDepth.Get(), savedStencilRef);
    }

private:
    EffectGlow() = default;

    struct Level
    {
        ComPtr<ID3D11RenderTargetView> rtv;
        ComPtr<ID3D11ShaderResourceView> srv;
        UINT width = 0;
        UINT height = 0;
    };

    // シェーダー側の cbuffer EffectGlowParams(b11)と対応させる。
    struct Params
    {
        float SourceTexel[2];
        float TargetSize[2];
        float Intensity;
        float Padding[3];
    };

    bool CreateTarget(UINT width, UINT height, Level& out)
    {
        ID3D11Device* device = Renderer::GetDevice();
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = width;
        desc.Height = height;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R11G11B10_FLOAT;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        ComPtr<ID3D11Texture2D> texture;
        out.width = width;
        out.height = height;
        return SUCCEEDED(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf())) &&
            SUCCEEDED(device->CreateRenderTargetView(texture.Get(), nullptr, out.rtv.ReleaseAndGetAddressOf())) &&
            SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, out.srv.ReleaseAndGetAddressOf()));
    }

    void Pass(const Level& source, const Level& target, float intensity, bool toScreen)
    {
        ID3D11DeviceContext* context = Renderer::GetDeviceContext();
        // 読む画像と書く先を入れ替える前に、前の段の割り当てを外す(同じ画像を読み書きできない)。
        ID3D11ShaderResourceView* nullView = nullptr;
        context->PSSetShaderResources(SRV_SLOT, 1, &nullView);
        context->OMSetRenderTargets(1, target.rtv.GetAddressOf(), nullptr);

        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (SUCCEEDED(context->Map(m_paramsBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
        {
            Params params{};
            params.SourceTexel[0] = 1.0f / static_cast<float>(source.width);
            params.SourceTexel[1] = 1.0f / static_cast<float>(source.height);
            params.TargetSize[0] = static_cast<float>(target.width);
            params.TargetSize[1] = static_cast<float>(target.height);
            params.Intensity = intensity;
            params.Padding[0] = toScreen ? 1.0f : 0.0f;
            std::memcpy(mapped.pData, &params, sizeof(params));
            context->Unmap(m_paramsBuffer.Get(), 0);
        }

        D3D11_VIEWPORT viewport{};
        viewport.Width = static_cast<float>(target.width);
        viewport.Height = static_cast<float>(target.height);
        viewport.MaxDepth = 1.0f;
        context->RSSetViewports(1, &viewport);
        context->PSSetShaderResources(SRV_SLOT, 1, source.srv.GetAddressOf());
        context->Draw(3, 0);
    }

    static constexpr const char* SHADER_FILE = "shader/effectGlow.hlsl";
    // 他の描画が使っていない番号(t0はマテリアル、t1は影、t2〜t4はモーションブラー)。
    static constexpr UINT SRV_SLOT = 5;
    static constexpr UINT SAMPLER_SLOT = 3;
    static constexpr UINT PARAMS_SLOT = 11;

    // 画面と同じ大きさ・半分・4分の1 … 64分の1。小さい段ほど広くにじむ。
    std::array<Level, 7> m_levels;
    ComPtr<ID3D11VertexShader> m_fullscreenVS;
    ComPtr<ID3D11PixelShader> m_downsamplePS;
    ComPtr<ID3D11PixelShader> m_upsamplePS;
    ComPtr<ID3D11Buffer> m_paramsBuffer;
    ComPtr<ID3D11SamplerState> m_sampler;
    ComPtr<ID3D11BlendState> m_blendAdd;
    ComPtr<ID3D11BlendState> m_blendOpaque;
    ComPtr<ID3D11RasterizerState> m_rasterizer;
    ComPtr<ID3D11DepthStencilState> m_depthOff;
    UINT m_width = 0;
    UINT m_height = 0;
    // 画面へ足すときの強さ。拡大の段で6段分を足し合わせるので、1より小さくする。
    float m_intensity = 0.20f;
    bool m_enabled = true;
    bool m_ready = false;
    bool m_active = false;
};
