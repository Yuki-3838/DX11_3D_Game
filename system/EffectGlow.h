//----------------------------------------------------------------------------
//! @file   EffectGlow.h
//! @brief  エフェクト (火花・炎・剣の軌跡) の光だけを、まわりへにじませる処理
//! @detail 画面全体の明るい所をにじませる一般的なブルームでは、昼の明るい床や空までにじむため、
//!         エフェクトの光の分だけを別の画像へ書き出し、それだけをぼかして画面へ足します。
//----------------------------------------------------------------------------
#pragma once

#include <algorithm>
#include <array>
#include <cstring>
#include <d3d11.h>
#include <wrl/client.h>

#include "dx11helper.h"
#include "renderer.h"

//============================================================================
//! エフェクトの光を別の画像へ書き出し、縮小と拡大でぼかして画面へ足すクラス
//! @detail 光る板を画面へ足すだけでは明るい色の板にしか見えないため、光のまわりの空気が明るく見える「にじみ」を後から足します。
//!         1フレームの流れは次のとおりです。
//!           BeginEffects … エフェクトを描く直前に、描画先へ光の画像を加える
//!           (エフェクトの火花・炎・軌跡を描く。ピクセルシェーダーの SV_Target1 へ光の分を書き込む)
//!           EndEffects   … 描画先を戻し、光をぼかして画面へ足す
//!         初期化に失敗した場合と無効にした場合は何もせず、エフェクトは光のにじみなしで描かれます。
//============================================================================
class EffectGlow
{
public:
    //--------------------------------------------------------------
    //! @name 初期化
    //--------------------------------------------------------------
    //!@{

    //  唯一のインスタンスを取得する
    //! @return 最初の呼び出しで生成されたインスタンス
    static EffectGlow& Get()
    {
        static EffectGlow instance;
        return instance;
    }

    //  画面の大きさに合わせて光の画像、シェーダー、描画の状態を作る
    //! @retval true  作成に成功
    //! @retval false 作成に失敗。光のにじみは無効のままになる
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

        // 光の画像の段。最初の段は本描画と同時に書き込むため、画面と同じ大きさにし、以降は半分ずつ縮める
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
        samplerDesc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;     // 縮小と拡大で隣の画素と混ぜ、ぼかしをなめらかにする
        samplerDesc.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;       // 画面の端の外の画素を反対側から読まない
        samplerDesc.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;       // 画面の端の外の画素を反対側から読まない
        samplerDesc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;       // 2D の画像では使われない
        samplerDesc.MaxLOD = D3D11_FLOAT32_MAX;                   // ミップレベルを制限しない
        if (FAILED(device->CreateSamplerState(&samplerDesc, m_sampler.ReleaseAndGetAddressOf())))
            return false;

        // 拡大の段と画面へ光を足すための加算合成。アルファは書き込み先の値を残す
        D3D11_BLEND_DESC addDesc{};
        addDesc.RenderTarget[0].BlendEnable = TRUE;
        addDesc.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;                         // 光の値をそのまま足す
        addDesc.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;                        // 書き込み先の値を残す
        addDesc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        addDesc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO;                   // 光のアルファは足さない
        addDesc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;                   // 書き込み先のアルファを残す
        addDesc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        addDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        if (FAILED(device->CreateBlendState(&addDesc, m_blendAdd.ReleaseAndGetAddressOf())))
            return false;
        // 縮小の段で前の値を上書きするための、合成なしの状態
        D3D11_BLEND_DESC opaqueDesc{};
        opaqueDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        if (FAILED(device->CreateBlendState(&opaqueDesc, m_blendOpaque.ReleaseAndGetAddressOf())))
            return false;

        D3D11_RASTERIZER_DESC rasterizerDesc{};
        rasterizerDesc.FillMode = D3D11_FILL_SOLID;
        rasterizerDesc.CullMode = D3D11_CULL_NONE;                // 画面全体を覆う三角形の向きに依存しない
        rasterizerDesc.DepthClipEnable = TRUE;
        if (FAILED(device->CreateRasterizerState(&rasterizerDesc, m_rasterizer.ReleaseAndGetAddressOf())))
            return false;

        // 画面全体を覆う三角形を描くため、深度は判定も書き込みもしない
        D3D11_DEPTH_STENCIL_DESC depthDesc{};
        depthDesc.DepthEnable = FALSE;
        depthDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        depthDesc.DepthFunc = D3D11_COMPARISON_ALWAYS;
        if (FAILED(device->CreateDepthStencilState(&depthDesc, m_depthOff.ReleaseAndGetAddressOf())))
            return false;

        m_ready = true;
        return true;
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 設定と取得
    //--------------------------------------------------------------
    //!@{

    //  Init に成功したかを取得する
    //! @return Init に成功していれば true
    bool IsReady() const { return m_ready; }

    //  光のにじみが有効かを取得する
    //! @return 有効なら true
    bool IsEnabled() const { return m_enabled; }

    //  光のにじみを有効にするかを設定する
    //! @param [in] enabled false の場合は BeginEffects と EndEffects で何もしない
    void SetEnabled(bool enabled) { m_enabled = enabled; }

    //  画面へ足すときの強さを取得する
    //! @return 強さの倍率
    float GetIntensity() const { return m_intensity; }

    //  画面へ足すときの強さを設定する
    //! @param [in] intensity 強さの倍率
    void SetIntensity(float intensity) { m_intensity = intensity; }

    //!@}
    //--------------------------------------------------------------
    //! @name 描画
    //--------------------------------------------------------------
    //!@{

    //  これ以降に描くエフェクトの光を、光の画像へも書き出す。エフェクトを描く直前に呼ぶ
    void BeginEffects()
    {
        m_active = false;
        if (!m_ready || !m_enabled)
            return;
        ID3D11DeviceContext* context = Renderer::GetDeviceContext();
        // 前のフレームの光を残さないよう、書き出す前に光の画像を消す
        const float clear[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        context->ClearRenderTargetView(m_levels[0].rtv.Get(), clear);
        // 本描画の描画先を1番目に残し、2番目 (SV_Target1) に光の画像を加える
        ID3D11RenderTargetView* targets[2] = { Renderer::GetMainRenderTargetView(), m_levels[0].rtv.Get() };
        context->OMSetRenderTargets(2, targets, Renderer::GetMainDepthStencilView());
        m_active = true;
    }

    //  描画先を戻し、書き出した光をぼかして画面へ足す。エフェクトを描き終えた直後に呼ぶ
    void EndEffects()
    {
        if (!m_active)
            return;
        m_active = false;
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

        // 半分ずつ縮めながらぼかす。各段は前の値を残さず上書きする
        context->PSSetShader(m_downsamplePS.Get(), nullptr, 0);
        context->OMSetBlendState(m_blendOpaque.Get(), zero, 0xffffffff);
        for (std::size_t i = 1; i < m_levels.size(); ++i)
            Pass(m_levels[i - 1], m_levels[i], 1.0f, false);

        // 小さい段から拡大して1つ大きい段へ足し、広いにじみと狭いにじみを重ねる
        context->PSSetShader(m_upsamplePS.Get(), nullptr, 0);
        context->OMSetBlendState(m_blendAdd.Get(), zero, 0xffffffff);
        for (std::size_t i = m_levels.size() - 1; i >= 2; --i)
            Pass(m_levels[i], m_levels[i - 1], 1.0f, false);

        // 半分の大きさの段を、画面の大きさへ拡大して画面へ足す
        Level screen;
        screen.rtv = Renderer::GetMainRenderTargetView();
        screen.width = m_width;
        screen.height = m_height;
        Pass(m_levels[1], screen, m_intensity, true);

        // 光の画像をシェーダーリソースから外さないと、次のフレームで描画先として使えないため、外してから状態を戻す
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

    //!@}
    //--------------------------------------------------------------
    //! @name 内部の型
    //--------------------------------------------------------------
    //!@{

private:
    //  シングルトンのため、外からは作れない
    EffectGlow() = default;

    //--------------------------------------------------------------
    //! ぼかしの1段分の画像
    //--------------------------------------------------------------
    struct Level
    {
        ComPtr<ID3D11RenderTargetView> rtv;     //!< 書き込み用のビュー
        ComPtr<ID3D11ShaderResourceView> srv;   //!< 読み込み用のビュー
        UINT width = 0;                         //!< 幅 (ピクセル)
        UINT height = 0;                        //!< 高さ (ピクセル)
    };

    //--------------------------------------------------------------
    //! シェーダーへ渡す定数
    //! @detail シェーダー側の cbuffer EffectGlowParams (b11) と並びを合わせます。
    //--------------------------------------------------------------
    struct Params
    {
        float SourceTexel[2];   //!< 読む画像の1ピクセルの大きさ (UV)
        float TargetSize[2];    //!< 書く先の大きさ (ピクセル)
        float Intensity;        //!< 足すときの強さ

        //! [0] は画面へ足す最後の段のとき 1。[1] と [2] は未使用
        float Padding[3];

    };

    //!@}
    //--------------------------------------------------------------
    //! @name 内部の処理
    //--------------------------------------------------------------
    //!@{

    //  指定の大きさで、描画先と読み込みの両方に使える画像を作る
    //! @param [in]  width  幅 (ピクセル)
    //! @param [in]  height 高さ (ピクセル)
    //! @param [out] out    作った画像
    //! @retval      true   作成に成功
    //! @retval      false  作成に失敗
    bool CreateTarget(UINT width, UINT height, Level& out)
    {
        ID3D11Device* device = Renderer::GetDevice();
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = width;
        desc.Height = height;
        desc.MipLevels = 1;                     // ミップマップなし
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R11G11B10_FLOAT;  // 1 を超える明るさも保てる形式
        desc.SampleDesc.Count = 1;              // マルチサンプルなし
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;  // 描画先とテクスチャの両方に使う
        ComPtr<ID3D11Texture2D> texture;
        out.width = width;
        out.height = height;
        return SUCCEEDED(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf())) &&
            SUCCEEDED(device->CreateRenderTargetView(texture.Get(), nullptr, out.rtv.ReleaseAndGetAddressOf())) &&
            SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, out.srv.ReleaseAndGetAddressOf()));
    }

    //  source を読み、画面全体を覆う三角形1枚で target へ描く
    //! @param [in] source    読む段
    //! @param [in] target    書く先の段
    //! @param [in] intensity 足すときの強さ
    //! @param [in] toScreen  画面へ足す最後の段のとき true
    void Pass(const Level& source, const Level& target, float intensity, bool toScreen)
    {
        ID3D11DeviceContext* context = Renderer::GetDeviceContext();
        // 同じ画像を同時に読み書きできないため、書く先を設定する前に前の段の割り当てを外す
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

    //!@}
    //--------------------------------------------------------------
    //! @name 定数
    //--------------------------------------------------------------
    //!@{

    //! シェーダーのファイル
    static constexpr const char* SHADER_FILE = "shader/effectGlow.hlsl";

    //! テクスチャの番号。t0 はマテリアル、t1 は影、t2〜t4 はモーションブラーが使う
    static constexpr UINT SRV_SLOT = 5;

    static constexpr UINT SAMPLER_SLOT = 3;  //!< サンプラーの番号
    static constexpr UINT PARAMS_SLOT = 11;  //!< 定数バッファの番号

    //!@}
    //--------------------------------------------------------------
    //! @name 保持する資源と状態
    //--------------------------------------------------------------
    //!@{

    //! 画面と同じ大きさから半分ずつ縮めた64分の1までの7段。小さい段ほど広くにじむ
    std::array<Level, 7> m_levels;

    //! 画面全体を覆う頂点シェーダー
    ComPtr<ID3D11VertexShader> m_fullscreenVS;

    ComPtr<ID3D11PixelShader> m_downsamplePS;   //!< 縮小用のシェーダー
    ComPtr<ID3D11PixelShader> m_upsamplePS;     //!< 拡大用のシェーダー
    ComPtr<ID3D11Buffer> m_paramsBuffer;        //!< 定数バッファ
    ComPtr<ID3D11SamplerState> m_sampler;       //!< 縮小と拡大のサンプラー
    ComPtr<ID3D11BlendState> m_blendAdd;        //!< 足し合わせ
    ComPtr<ID3D11BlendState> m_blendOpaque;     //!< 上書き

    //! 裏面も描くラスタライザー状態
    ComPtr<ID3D11RasterizerState> m_rasterizer;

    ComPtr<ID3D11DepthStencilState> m_depthOff;  //!< 深度を使わない状態
    UINT m_width = 0;                            //!< 画面の幅
    UINT m_height = 0;                           //!< 画面の高さ

    //! 画面へ足すときの強さ。拡大の段で6段分を足し合わせるため、1より小さくする
    float m_intensity = 0.20f;

    bool m_enabled = true;  //!< 光らせるか
    bool m_ready = false;   //!< 初期化に成功したか
    bool m_active = false;  //!< 光の画像へ書き出している途中か

    //!@}
};
