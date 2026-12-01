/**
 * @file Renderer.cpp
 * @brief DirectX を用いたレンダリング処理を実装する Renderer クラスの定義（実装部）。
 *
 * このファイルでは、Direct3D デバイス、スワップチェーン、レンダーターゲット、定数バッファなどの
 * 初期化と解放、描画の開始・終了処理、各種レンダリング状態（深度、ブレンド、マトリックスなど）の設定を行います。
 */

#include <stdexcept>
#include <vector>
#include <fstream>
#include <algorithm>
#include <cstdlib>
#include <wincodec.h>
#include <dxgi1_5.h>
#include "renderer.h"

#pragma comment(lib, "windowscodecs.lib")
#include "../Application.h"

namespace
{
// dev_settings.ini(ローカル専用)から1つの設定を読む。無ければ空文字。
std::string ReadRendererSetting(const std::string& key)
{
    std::ifstream input("dev_settings.ini");
    std::string line;
    const std::string prefix = key + "=";
    while (std::getline(input, line))
    {
        if (line.rfind(prefix, 0) != 0)
            continue;
        std::string value = line.substr(prefix.size());
        while (!value.empty() && (value.back() == '\r' || value.back() == ' ' || value.back() == '\t'))
            value.pop_back();
        return value;
    }
    return {};
}
}

//------------------------------------------------------------------------------
// スタティックメンバ変数の初期化
//------------------------------------------------------------------------------

D3D_FEATURE_LEVEL       Renderer::m_FeatureLevel = D3D_FEATURE_LEVEL_11_0;

ComPtr<ID3D11Device> Renderer::m_Device;
ComPtr<ID3D11DeviceContext> Renderer::m_DeviceContext;
ComPtr<IDXGISwapChain> Renderer::m_SwapChain;
HANDLE Renderer::m_FrameLatencyWaitable = nullptr;
bool Renderer::m_FlipModel = false;
UINT Renderer::m_SyncInterval = 1;
bool Renderer::m_AllowTearing = false;
std::wstring Renderer::m_PendingFrameEndPng;
ComPtr<ID3D11RenderTargetView> Renderer::m_RenderTargetView;
ComPtr<ID3D11DepthStencilView> Renderer::m_DepthStencilView;

ComPtr<ID3D11Buffer> Renderer::m_WorldBuffer;
Matrix4x4 Renderer::m_currentWorldMatrix = Matrix4x4::Identity;
ComPtr<ID3D11Buffer> Renderer::m_ViewBuffer;
ComPtr<ID3D11Buffer> Renderer::m_ProjectionBuffer;
ComPtr<ID3D11Buffer> Renderer::m_MaterialBuffer;
ComPtr<ID3D11Buffer> Renderer::m_LightBuffer;

ComPtr<ID3D11DepthStencilState> Renderer::m_DepthStateEnable;
ComPtr<ID3D11DepthStencilState> Renderer::m_DepthStateDisable;

ComPtr<ID3D11BlendState> Renderer::m_BlendState[MAX_BLENDSTATE];
ComPtr<ID3D11BlendState> Renderer::m_BlendStateATC;

LIGHT Renderer::m_Light;

ComPtr<ID3D11Texture2D> Renderer::m_ShadowTexture;
ComPtr<ID3D11DepthStencilView> Renderer::m_ShadowDSV;
ComPtr<ID3D11ShaderResourceView> Renderer::m_ShadowSRV;
ComPtr<ID3D11SamplerState> Renderer::m_ShadowSampler;
ComPtr<ID3D11Buffer> Renderer::m_ShadowBuffer;
ComPtr<ID3D11RasterizerState> Renderer::m_ShadowRasterizer;
ComPtr<ID3D11Buffer> Renderer::m_TintBuffer;

namespace
{
    // シェーダー側のcbuffer ShadowBuffer(b7)と対応させる。
    struct SHADOWPARAM
    {
        Matrix4x4 LightViewProjection;
        // x: シャドウマップ1テクセルのUVサイズ(PCFの参照間隔に使う)
        // y: 影を有効にするか(1で有効)
        // z: 影を調べる位置を法線の向きへずらす量(ワールド単位。ノーマルオフセット)
        // w: 予備
        Vector4 Params;
    };
}

//------------------------------------------------------------------------------
// Renderer クラスの各関数の実装
//------------------------------------------------------------------------------

/**
 * @brief Renderer の初期化処理を行います。
 *
 * Direct3D デバイスとスワップチェーンの作成、レンダーターゲットビュー、デプスステンシルビュー、
 * ビューポート、ラスタライザ、ブレンドステート、深度ステンシルステート、サンプラーステート、
 * 定数バッファの生成、初期ライトおよびマテリアルの設定などを実施します。
 */
void Renderer::Init()
{
    HRESULT hr = S_OK;

    DXGI_SWAP_CHAIN_DESC swapChainDesc{};
    swapChainDesc.BufferCount = 1;
    swapChainDesc.BufferDesc.Width = Application::GetWidth();
    swapChainDesc.BufferDesc.Height = Application::GetHeight();
    swapChainDesc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    swapChainDesc.BufferDesc.RefreshRate.Numerator = 60;
    swapChainDesc.BufferDesc.RefreshRate.Denominator = 1;
    swapChainDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    swapChainDesc.OutputWindow = Application::GetWindow();
    swapChainDesc.SampleDesc.Count = 1;
    swapChainDesc.SampleDesc.Quality = 0;
    swapChainDesc.Windowed = TRUE;

    // 画面の出し方。
    // 以前は古いコピー方式(DISCARD・1枚)で、描き終えた絵が表示待ちで最大3枚溜まっていた。
    // 60fpsは出ていても、操作してから画面に出るまでに約3フレーム以上遅れる(計測では毎フレーム
    // Present で約10ms待っていた = 待ち行列がいっぱい)。
    // フリップ方式にして、溜める枚数を1枚にし、フレームの頭で「次の絵を描いてよい」合図を待つ。
    // こうすると入力を読んでから表示までが短くなる。dev_settings.ini の swap_flip=0 で以前の方式に戻せる。
    m_FlipModel = ReadRendererSetting("swap_flip") != "0";
    const bool wantVsync = ReadRendererSetting("vsync") == "1";
    m_AllowTearing = false;
    if (m_FlipModel)
    {
        swapChainDesc.BufferCount = 2;
        swapChainDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        swapChainDesc.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
        // 垂直同期を外すとき。窓のままでは、画面の合成(60Hzなら60回/秒)が絵を受け取るまで次へ進めず、
        // 垂直同期を外しても60fpsで止まる。「ティアリング許可」を付けると待たずに次を描ける
        // (窓が合成されている間は画面は裂けない。全画面と同じ扱いになったときだけ裂けることがある)。
        if (!wantVsync)
        {
            ComPtr<IDXGIFactory5> factory5;
            BOOL allowTearing = FALSE;
            if (SUCCEEDED(CreateDXGIFactory1(__uuidof(IDXGIFactory5), reinterpret_cast<void**>(factory5.GetAddressOf()))) &&
                SUCCEEDED(factory5->CheckFeatureSupport(
                    DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allowTearing, sizeof(allowTearing))) &&
                allowTearing)
            {
                m_AllowTearing = true;
                swapChainDesc.Flags |= DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
            }
        }
    }

    hr = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        nullptr, 0, D3D11_SDK_VERSION, &swapChainDesc,
        m_SwapChain.GetAddressOf(),
        m_Device.GetAddressOf(),
        &m_FeatureLevel,
        m_DeviceContext.GetAddressOf());
    if (FAILED(hr) && m_FlipModel)
    {
        // フリップ方式が使えない環境(古いWindowsなど)では、以前の方式で作り直す。
        m_FlipModel = false;
        swapChainDesc.BufferCount = 1;
        m_AllowTearing = false;
        swapChainDesc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        swapChainDesc.Flags = 0;
        hr = D3D11CreateDeviceAndSwapChain(
            nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            nullptr, 0, D3D11_SDK_VERSION, &swapChainDesc,
            m_SwapChain.ReleaseAndGetAddressOf(),
            m_Device.ReleaseAndGetAddressOf(),
            &m_FeatureLevel,
            m_DeviceContext.ReleaseAndGetAddressOf());
    }
    // 垂直同期。60Hzの画面でも120fpsで回せるよう、フリップ方式では既定で外す
    // (フリップ方式なら画面は裂けない。画面を合成する時に一番新しい絵が使われる)。
    // vsync=1 で画面の更新に揃える(60Hzなら60fps)。以前の方式(swap_flip=0)では常に揃える。
    m_SyncInterval = (!m_FlipModel || wantVsync) ? 1u : 0u;
    if (m_FlipModel)
    {
        ComPtr<IDXGISwapChain2> swapChain2;
        if (SUCCEEDED(m_SwapChain.As(&swapChain2)))
        {
            // 溜める枚数。1だと最も遅れが短いが、重いフレームが1つあるとそのまま1フレーム落ちる。
            // 2なら1フレーム分の余裕がある(遅れは約1フレーム増える)。frame_latency=1〜3 で変えられる。
            const std::string latencySetting = ReadRendererSetting("frame_latency");
            const UINT latency = latencySetting.empty()
                ? 2u
                : static_cast<UINT>((std::max)(1, (std::min)(3, std::atoi(latencySetting.c_str()))));
            swapChain2->SetMaximumFrameLatency(latency);
            m_FrameLatencyWaitable = swapChain2->GetFrameLatencyWaitableObject();
        }
    }

    ComPtr<ID3D11Texture2D> renderTarget;
    hr = m_SwapChain->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(renderTarget.GetAddressOf()));
    if (SUCCEEDED(hr) && renderTarget) {
        m_Device->CreateRenderTargetView(renderTarget.Get(), nullptr, m_RenderTargetView.GetAddressOf());
    }
    else {
        throw std::runtime_error("Failed to retrieve render target buffer.");
    }

    ComPtr<ID3D11Texture2D> depthStencil;
    D3D11_TEXTURE2D_DESC textureDesc{};
    textureDesc.Width = swapChainDesc.BufferDesc.Width;
    textureDesc.Height = swapChainDesc.BufferDesc.Height;
    textureDesc.MipLevels = 1;
    textureDesc.ArraySize = 1;
//  textureDesc.Format = DXGI_FORMAT_D16_UNORM;
    textureDesc.Format = DXGI_FORMAT_D32_FLOAT;
    textureDesc.SampleDesc = swapChainDesc.SampleDesc;
    textureDesc.Usage = D3D11_USAGE_DEFAULT;
    textureDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    hr = m_Device->CreateTexture2D(&textureDesc, nullptr, depthStencil.GetAddressOf());
    if (FAILED(hr)) {
        throw std::runtime_error("Failed to create depthStencil.");
    }

    D3D11_DEPTH_STENCIL_VIEW_DESC depthStencilViewDesc{};
    depthStencilViewDesc.Format = textureDesc.Format;
    depthStencilViewDesc.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
    hr = m_Device->CreateDepthStencilView(depthStencil.Get(), &depthStencilViewDesc, m_DepthStencilView.GetAddressOf());
    if (FAILED(hr)) {
        throw std::runtime_error("Failed to create depthStencilView.");
    }

    m_DeviceContext->OMSetRenderTargets(1, m_RenderTargetView.GetAddressOf(), m_DepthStencilView.Get());

    D3D11_VIEWPORT viewport;
    viewport.Width = static_cast<FLOAT>(Application::GetWidth());
    viewport.Height = static_cast<FLOAT>(Application::GetHeight());
    viewport.MinDepth = 0.0f;
    viewport.MaxDepth = 1.0f;
    viewport.TopLeftX = 0;
    viewport.TopLeftY = 0;
    m_DeviceContext->RSSetViewports(1, &viewport);


    // --- ラスタライザステート設定 ---
    D3D11_RASTERIZER_DESC rasterizerDesc{};
    rasterizerDesc.FillMode = D3D11_FILL_SOLID;
    rasterizerDesc.CullMode = D3D11_CULL_BACK;
    rasterizerDesc.DepthClipEnable = TRUE;

    ComPtr<ID3D11RasterizerState> rs;
    m_Device->CreateRasterizerState(&rasterizerDesc, rs.GetAddressOf());
    m_DeviceContext->RSSetState(rs.Get());

    // --- ブレンドステートの生成 ---
    D3D11_BLEND_DESC BlendDesc{};
    BlendDesc.AlphaToCoverageEnable = FALSE;
    BlendDesc.IndependentBlendEnable = TRUE;
    BlendDesc.RenderTarget[0].BlendEnable = FALSE;
    BlendDesc.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    BlendDesc.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    BlendDesc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    BlendDesc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    BlendDesc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
    BlendDesc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    BlendDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;

    m_Device->CreateBlendState(&BlendDesc, m_BlendState[0].GetAddressOf());
    BlendDesc.RenderTarget[0].BlendEnable = TRUE;
    m_Device->CreateBlendState(&BlendDesc, m_BlendState[1].GetAddressOf());
    m_Device->CreateBlendState(&BlendDesc, m_BlendStateATC.GetAddressOf());

    BlendDesc.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
    m_Device->CreateBlendState(&BlendDesc, m_BlendState[2].GetAddressOf());

    BlendDesc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_REV_SUBTRACT;
    m_Device->CreateBlendState(&BlendDesc, m_BlendState[3].GetAddressOf());

    SetBlendState(BS_ALPHABLEND);

    // --- 深度ステンシルステートの設定 ---
    D3D11_DEPTH_STENCIL_DESC depthStencilDesc{};
    depthStencilDesc.DepthEnable = TRUE;
    depthStencilDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    depthStencilDesc.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    depthStencilDesc.StencilEnable = FALSE;

    m_Device->CreateDepthStencilState(&depthStencilDesc, m_DepthStateEnable.GetAddressOf());

    depthStencilDesc.DepthEnable = FALSE;
    depthStencilDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    m_Device->CreateDepthStencilState(&depthStencilDesc, m_DepthStateDisable.GetAddressOf());

    m_DeviceContext->OMSetDepthStencilState(m_DepthStateEnable.Get(), 0);

    // --- サンプラーステート設定 ---
    D3D11_SAMPLER_DESC samplerDesc{};
    samplerDesc.Filter = D3D11_FILTER_ANISOTROPIC;
    samplerDesc.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
    samplerDesc.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
    samplerDesc.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
//    samplerDesc.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
//    samplerDesc.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
//    samplerDesc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    samplerDesc.MaxAnisotropy = 4;
    samplerDesc.MaxLOD = D3D11_FLOAT32_MAX;

    ComPtr<ID3D11SamplerState> samplerState;
    m_Device->CreateSamplerState(&samplerDesc, samplerState.GetAddressOf());
    m_DeviceContext->PSSetSamplers(0, 1, samplerState.GetAddressOf());

    // --- 定数バッファ生成 ---
    D3D11_BUFFER_DESC bufferDesc{};
    bufferDesc.ByteWidth = sizeof(Matrix4x4);
    bufferDesc.Usage = D3D11_USAGE_DEFAULT;
    bufferDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    bufferDesc.CPUAccessFlags = 0;
    bufferDesc.MiscFlags = 0;
    bufferDesc.StructureByteStride = sizeof(float);

    m_Device->CreateBuffer(&bufferDesc, nullptr, m_WorldBuffer.GetAddressOf());
    m_DeviceContext->VSSetConstantBuffers(0, 1, m_WorldBuffer.GetAddressOf());

    m_Device->CreateBuffer(&bufferDesc, nullptr, m_ViewBuffer.GetAddressOf());
    m_DeviceContext->VSSetConstantBuffers(1, 1, m_ViewBuffer.GetAddressOf());

    m_Device->CreateBuffer(&bufferDesc, nullptr, m_ProjectionBuffer.GetAddressOf());
    m_DeviceContext->VSSetConstantBuffers(2, 1, m_ProjectionBuffer.GetAddressOf());

    bufferDesc.ByteWidth = sizeof(MATERIAL);
    m_Device->CreateBuffer(&bufferDesc, nullptr, m_MaterialBuffer.GetAddressOf());

    bufferDesc.ByteWidth = sizeof(LIGHT);
    m_Device->CreateBuffer(&bufferDesc, nullptr, m_LightBuffer.GetAddressOf());

    // --- ライト初期化 ---
    LIGHT light{};
    light.Enable = true;
    light.Direction = Vector4(0.5f, -1.0f, 0.8f, 0.0f);
    light.Direction.Normalize();
    light.Ambient = Color(0.2f, 0.2f, 0.2f, 1.0f);
    light.Diffuse = Color(1.5f, 1.5f, 1.5f, 1.0f);
    SetLight(light);

    // --- マテリアル初期化 ---
    MATERIAL material{};
    material.Diffuse = Color(1.0f, 1.0f, 1.0f, 1.0f);
    material.Ambient = Color(1.0f, 1.0f, 1.0f, 1.0f);
    SetMaterial(material);

    m_DeviceContext->VSSetConstantBuffers(3, 1, m_MaterialBuffer.GetAddressOf());
    m_DeviceContext->PSSetConstantBuffers(3, 1, m_MaterialBuffer.GetAddressOf());
    
    m_DeviceContext->VSSetConstantBuffers(4, 1, m_LightBuffer.GetAddressOf());
    m_DeviceContext->PSSetConstantBuffers(4, 1, m_LightBuffer.GetAddressOf());

    // --- シャドウマップの生成 ---
    // 深度を書き込み、かつシェーダーから読みたいので、テクスチャはTYPELESSで作り
    // 深度ステンシルビュー(D32_FLOAT)とシェーダーリソースビュー(R32_FLOAT)を
    // それぞれ別のフォーマットで張る。
    D3D11_TEXTURE2D_DESC shadowTexDesc{};
    shadowTexDesc.Width = SHADOW_MAP_SIZE;
    shadowTexDesc.Height = SHADOW_MAP_SIZE;
    shadowTexDesc.MipLevels = 1;
    shadowTexDesc.ArraySize = 1;
    shadowTexDesc.Format = DXGI_FORMAT_R32_TYPELESS;
    shadowTexDesc.SampleDesc.Count = 1;
    shadowTexDesc.Usage = D3D11_USAGE_DEFAULT;
    shadowTexDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
    m_Device->CreateTexture2D(&shadowTexDesc, nullptr, m_ShadowTexture.GetAddressOf());

    D3D11_DEPTH_STENCIL_VIEW_DESC shadowDsvDesc{};
    shadowDsvDesc.Format = DXGI_FORMAT_D32_FLOAT;
    shadowDsvDesc.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
    m_Device->CreateDepthStencilView(
        m_ShadowTexture.Get(), &shadowDsvDesc, m_ShadowDSV.GetAddressOf());

    D3D11_SHADER_RESOURCE_VIEW_DESC shadowSrvDesc{};
    shadowSrvDesc.Format = DXGI_FORMAT_R32_FLOAT;
    shadowSrvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    shadowSrvDesc.Texture2D.MipLevels = 1;
    m_Device->CreateShaderResourceView(
        m_ShadowTexture.Get(), &shadowSrvDesc, m_ShadowSRV.GetAddressOf());

    // 比較サンプラー。深度比較をハードウェアに行わせ、
    // 4テクセルの結果を自動で補間させることで輪郭のジャギーを和らげる。
    D3D11_SAMPLER_DESC shadowSamplerDesc{};
    shadowSamplerDesc.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
    // 影マップの外側は「遮蔽なし」として扱いたいので、境界色1.0でクランプする。
    shadowSamplerDesc.AddressU = D3D11_TEXTURE_ADDRESS_BORDER;
    shadowSamplerDesc.AddressV = D3D11_TEXTURE_ADDRESS_BORDER;
    shadowSamplerDesc.AddressW = D3D11_TEXTURE_ADDRESS_BORDER;
    shadowSamplerDesc.BorderColor[0] = 1.0f;
    shadowSamplerDesc.BorderColor[1] = 1.0f;
    shadowSamplerDesc.BorderColor[2] = 1.0f;
    shadowSamplerDesc.BorderColor[3] = 1.0f;
    shadowSamplerDesc.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
    shadowSamplerDesc.MaxLOD = D3D11_FLOAT32_MAX;
    m_Device->CreateSamplerState(&shadowSamplerDesc, m_ShadowSampler.GetAddressOf());
    m_DeviceContext->PSSetSamplers(1, 1, m_ShadowSampler.GetAddressOf());

    // 影生成時だけ深度に傾斜バイアスを掛け、自分自身を影と誤判定する
    // シャドウアクネ(縞模様)を防ぐ。
    // 裏面も描く。ワイバーンの翼の膜のような厚みの無い(片面だけの)形は、
    // 表がライトの反対を向いた瞬間に裏面カリングで消え、地面へ骨だけの影が落ちていた。
    // 裏面はライトから見て表面より奥にあるので、光の当たる面の判定は変わらない。
    D3D11_RASTERIZER_DESC shadowRasterDesc{};
    shadowRasterDesc.FillMode = D3D11_FILL_SOLID;
    shadowRasterDesc.CullMode = D3D11_CULL_NONE;
    shadowRasterDesc.DepthClipEnable = TRUE;
    // 大きすぎると、背中のとげが胴体へ落とす影のような、近い場所への影が消える
    // (2000 / 2.0 では、とげの付け根の影がほとんど出なかった)。
    // 光に対して斜めの面の縞は、シェーダー側で境目近くの影を弱めて抑えている。
    shadowRasterDesc.DepthBias = 600;
    shadowRasterDesc.SlopeScaledDepthBias = 1.5f;
    shadowRasterDesc.DepthBiasClamp = 0.0f;
    m_Device->CreateRasterizerState(&shadowRasterDesc, m_ShadowRasterizer.GetAddressOf());

    bufferDesc.ByteWidth = sizeof(SHADOWPARAM);
    m_Device->CreateBuffer(&bufferDesc, nullptr, m_ShadowBuffer.GetAddressOf());
    m_DeviceContext->VSSetConstantBuffers(7, 1, m_ShadowBuffer.GetAddressOf());
    m_DeviceContext->PSSetConstantBuffers(7, 1, m_ShadowBuffer.GetAddressOf());

    // 影を使わないシーンでも未初期化の値を読まないよう、無効状態で初期化しておく。
    SetLightViewProjection(Matrix4x4::Identity, false);

    // キャラクターの色変化用。既定は無効(加算量0)。
    bufferDesc.ByteWidth = sizeof(Vector4);
    m_Device->CreateBuffer(&bufferDesc, nullptr, m_TintBuffer.GetAddressOf());
    m_DeviceContext->VSSetConstantBuffers(8, 1, m_TintBuffer.GetAddressOf());
    m_DeviceContext->PSSetConstantBuffers(8, 1, m_TintBuffer.GetAddressOf());
    SetCharacterTint(Vector4(0.0f, 0.0f, 0.0f, 0.0f));
}

void Renderer::SetCharacterTint(const Vector4& color)
{
    if (!m_TintBuffer)
        return;
    m_DeviceContext->UpdateSubresource(m_TintBuffer.Get(), 0, nullptr, &color, 0, 0);
}

/**
 * @brief 使用していたリソースを全て解放します。
 *
 * @details
 * Direct3Dのリソースは明示的に解放しないとメモリリークが発生するため、
 * ComPtr::Reset()で安全にリソースを開放しています。
 */
void Renderer::Dispose()
{
    for (auto& bs : m_BlendState) {
        bs.Reset();
    }
    m_BlendStateATC.Reset();
    m_DepthStateEnable.Reset();
    m_DepthStateDisable.Reset();
    m_WorldBuffer.Reset();
    m_ViewBuffer.Reset();
    m_ProjectionBuffer.Reset();
    m_LightBuffer.Reset();
    m_MaterialBuffer.Reset();
    m_RenderTargetView.Reset();
    if (m_FrameLatencyWaitable)
    {
        CloseHandle(m_FrameLatencyWaitable);
        m_FrameLatencyWaitable = nullptr;
    }
    m_SwapChain.Reset();
    m_DeviceContext.Reset();
    m_Device.Reset();
}

/**
 * @brief 1フレームの描画を開始します。
 *
 * @details
 * - 画面を指定色（青色）でクリア
 * - 深度バッファも初期化
 *
 * 毎フレーム必ず呼び出して、前のフレームの残像を消します。
 */
void Renderer::Begin()
{
    float clearColor[4] = { 0.10f, 0.18f, 0.55f, 1.0f };

    m_DeviceContext->ClearRenderTargetView(m_RenderTargetView.Get(), clearColor);
    m_DeviceContext->ClearDepthStencilView(m_DepthStencilView.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);
    // フリップ方式では Present のたびに描画先(画面)の割り当てが外れるので、毎フレーム付け直す。
    // 付け直さないと、途中で付け直す処理を通らない画面(タイトルなど)は何も描かれず、消した色だけが映った。
    RestoreMainRenderTarget();
}

/**
 * @brief 描画を終了して、画面に表示します。
 *
 * @details
 * Presentでバックバッファとフロントバッファを入れ替えます。
 */
void Renderer::End()
{
    if (!m_PendingFrameEndPng.empty())
    {
        SaveBackBufferPng(m_PendingFrameEndPng.c_str());
        m_PendingFrameEndPng.clear();
    }
    m_SwapChain->Present(m_SyncInterval, (m_SyncInterval == 0 && m_AllowTearing) ? DXGI_PRESENT_ALLOW_TEARING : 0);
}

void Renderer::WaitForNextFrame()
{
    // フリップ方式のときだけ。表示待ちの絵が1枚以下になるまで待つ(この後に入力を読むと、表示までが短い)。
    if (m_FrameLatencyWaitable)
        WaitForSingleObjectEx(m_FrameLatencyWaitable, 100, TRUE);
}

bool Renderer::SaveBackBufferPng(const wchar_t* path)
{
    // 同梱のDirectXTKのライブラリには画面保存(ScreenGrab)が入っていないため、WICで直接書き出す。
    ComPtr<ID3D11Texture2D> backBuffer;
    if (FAILED(m_SwapChain->GetBuffer(
            0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(backBuffer.GetAddressOf()))))
        return false;
    D3D11_TEXTURE2D_DESC desc{};
    backBuffer->GetDesc(&desc);
    const bool bgra = desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM ||
        desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    const bool rgba = desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM ||
        desc.Format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    if (!bgra && !rgba)
        return false;

    // CPUで読める写しを作る。マルチサンプルなら先に1枚へまとめる。
    ComPtr<ID3D11Texture2D> source = backBuffer;
    if (desc.SampleDesc.Count > 1)
    {
        D3D11_TEXTURE2D_DESC resolvedDesc = desc;
        resolvedDesc.SampleDesc = { 1, 0 };
        resolvedDesc.Usage = D3D11_USAGE_DEFAULT;
        resolvedDesc.BindFlags = 0;
        resolvedDesc.CPUAccessFlags = 0;
        resolvedDesc.MiscFlags = 0;
        ComPtr<ID3D11Texture2D> resolved;
        if (FAILED(m_Device->CreateTexture2D(&resolvedDesc, nullptr, resolved.GetAddressOf())))
            return false;
        m_DeviceContext->ResolveSubresource(resolved.Get(), 0, backBuffer.Get(), 0, desc.Format);
        source = resolved;
    }
    D3D11_TEXTURE2D_DESC stagingDesc = desc;
    stagingDesc.SampleDesc = { 1, 0 };
    stagingDesc.Usage = D3D11_USAGE_STAGING;
    stagingDesc.BindFlags = 0;
    stagingDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    stagingDesc.MiscFlags = 0;
    ComPtr<ID3D11Texture2D> staging;
    if (FAILED(m_Device->CreateTexture2D(&stagingDesc, nullptr, staging.GetAddressOf())))
        return false;
    m_DeviceContext->CopyResource(staging.Get(), source.Get());

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(m_DeviceContext->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
        return false;
    // バックバッファのアルファは0のまま残っている所があり、そのまま保存すると画像が透ける。
    // アルファを捨てて24ビット(BGR)へ詰め直す。
    const UINT width = desc.Width;
    const UINT height = desc.Height;
    const UINT stride = width * 3;
    std::vector<BYTE> pixels(static_cast<size_t>(stride) * height);
    for (UINT y = 0; y < height; ++y)
    {
        const BYTE* row = static_cast<const BYTE*>(mapped.pData) + static_cast<size_t>(mapped.RowPitch) * y;
        BYTE* out = pixels.data() + static_cast<size_t>(stride) * y;
        for (UINT x = 0; x < width; ++x)
        {
            const BYTE* p = row + x * 4;
            out[x * 3 + 0] = bgra ? p[0] : p[2];
            out[x * 3 + 1] = p[1];
            out[x * 3 + 2] = bgra ? p[2] : p[0];
        }
    }
    m_DeviceContext->Unmap(staging.Get(), 0);

    // PNGの書き出しはWIC(COM)を使う。このスレッドで初期化済みなら何もしない呼び出しになる。
    static const bool comReady = [] {
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        return SUCCEEDED(hr) || hr == RPC_E_CHANGED_MODE || hr == S_FALSE;
    }();
    if (!comReady)
        return false;
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(factory.GetAddressOf()))) ||
        FAILED(factory->CreateStream(stream.GetAddressOf())) ||
        FAILED(stream->InitializeFromFilename(path, GENERIC_WRITE)) ||
        FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.GetAddressOf())) ||
        FAILED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) ||
        FAILED(encoder->CreateNewFrame(frame.GetAddressOf(), nullptr)) ||
        FAILED(frame->Initialize(nullptr)) ||
        FAILED(frame->SetSize(width, height)))
    {
        return false;
    }
    WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
    if (FAILED(frame->SetPixelFormat(&format)) ||
        FAILED(frame->WritePixels(height, stride, static_cast<UINT>(pixels.size()), pixels.data())) ||
        FAILED(frame->Commit()) ||
        FAILED(encoder->Commit()))
    {
        return false;
    }
    return true;
}

void Renderer::BeginShadowPass()
{
    if (!m_ShadowDSV)
        return;

    // 影テクスチャがピクセルシェーダーへ割り当てられたままだと、
    // 書き込み先としてバインドできない(同じリソースの読み書き衝突)。先に外す。
    ID3D11ShaderResourceView* nullSrv[1] = { nullptr };
    m_DeviceContext->PSSetShaderResources(1, 1, nullSrv);

    // 深度だけを書くのでレンダーターゲットは割り当てない。
    ID3D11RenderTargetView* nullRtv[1] = { nullptr };
    m_DeviceContext->OMSetRenderTargets(1, nullRtv, m_ShadowDSV.Get());
    m_DeviceContext->ClearDepthStencilView(
        m_ShadowDSV.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);

    D3D11_VIEWPORT viewport{};
    viewport.Width = static_cast<float>(SHADOW_MAP_SIZE);
    viewport.Height = static_cast<float>(SHADOW_MAP_SIZE);
    viewport.MinDepth = 0.0f;
    viewport.MaxDepth = 1.0f;
    viewport.TopLeftX = 0.0f;
    viewport.TopLeftY = 0.0f;
    m_DeviceContext->RSSetViewports(1, &viewport);

    if (m_ShadowRasterizer)
        m_DeviceContext->RSSetState(m_ShadowRasterizer.Get());
}

void Renderer::EndShadowPass()
{
    RestoreMainRenderTarget();

    // 影生成用に深度バイアス付きのラスタライザへ切り替えていたので、
    // 通常の背面カリングへ戻す。戻し忘れると本描画全体にバイアスが掛かる。
    DisableCulling(true);

    // 書き込んだ深度を、本描画から参照できるようにt1へ割り当てる。
    if (m_ShadowSRV)
        m_DeviceContext->PSSetShaderResources(1, 1, m_ShadowSRV.GetAddressOf());
}

void Renderer::SetLightViewProjection(const Matrix4x4& lightViewProjection, bool enabled, float normalOffset)
{
    if (!m_ShadowBuffer)
        return;

    SHADOWPARAM param{};
    // シェーダーへは転置して渡す(このプロジェクトの他の行列と同じ扱い)。
    param.LightViewProjection = lightViewProjection.Transpose();
    param.Params = Vector4(
        1.0f / static_cast<float>(SHADOW_MAP_SIZE),
        enabled ? 1.0f : 0.0f,
        normalOffset,
        0.0f);
    m_DeviceContext->UpdateSubresource(m_ShadowBuffer.Get(), 0, nullptr, &param, 0, 0);
}

void Renderer::RestoreMainRenderTarget()
{
    ID3D11RenderTargetView* renderTarget = m_RenderTargetView.Get();
    m_DeviceContext->OMSetRenderTargets(1, &renderTarget, m_DepthStencilView.Get());

    D3D11_VIEWPORT viewport{};
    viewport.Width = static_cast<float>(Application::GetWidth());
    viewport.Height = static_cast<float>(Application::GetHeight());
    viewport.MinDepth = 0.0f;
    viewport.MaxDepth = 1.0f;
    m_DeviceContext->RSSetViewports(1, &viewport);
}

/**
 * @brief 深度テスト（Zバッファ）の有効/無効を切り替えます。
 * @param Enable trueなら有効、falseなら無効
 * @details
 * 深度テストは、奥にあるものを正しく手前のものの裏に描画するための機能です。
 */
void Renderer::SetDepthEnable(bool Enable)
{
    m_DeviceContext->OMSetDepthStencilState(
        Enable ? m_DepthStateEnable.Get() : m_DepthStateDisable.Get(), 0);
}

/**
 * @brief Alpha To Coverage（半透明表現用）のON/OFFを切り替えます。
 * @param Enable trueならATC有効、falseなら無効
 * @details
 * マルチサンプリング＋アルファブレンドの高度な合成を行う機能です。
 */
void Renderer::SetATCEnable(bool Enable)
{
    float blendFactor[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    m_DeviceContext->OMSetBlendState(
        Enable ? m_BlendStateATC.Get() : m_BlendState[0].Get(),
        blendFactor, 0xffffffff);
}

/**
 * @brief 2D描画用に、単純なワールド・ビュー・プロジェクション行列をセットします。
 *
 * @details
 * 画面左上を原点とする2D直交投影行列を生成し、各行列バッファに設定します。
 */
void Renderer::SetWorldViewProjection2D()
{
    Matrix4x4 world = Matrix4x4::Identity.Transpose();
    m_DeviceContext->UpdateSubresource(m_WorldBuffer.Get(), 0, nullptr, &world, 0, 0);

    Matrix4x4 view = Matrix4x4::Identity.Transpose();
    m_DeviceContext->UpdateSubresource(m_ViewBuffer.Get(), 0, nullptr, &view, 0, 0);

    Matrix4x4 projection =
        DirectX::XMMatrixOrthographicOffCenterLH(
        0.0f,
        static_cast<float>(Application::GetWidth()),
        static_cast<float>(Application::GetHeight()),
        0.0f,
        0.0f,
        1.0f);
    projection = projection.Transpose();
    m_DeviceContext->UpdateSubresource(m_ProjectionBuffer.Get(), 0, nullptr, &projection, 0, 0);
}

/**
 * @brief 任意のワールド行列をシェーダーにセットします。
 * @param WorldMatrix ワールド行列へのポインタ
 */
void Renderer::SetWorldMatrix(Matrix4x4* WorldMatrix)
{
    m_currentWorldMatrix = *WorldMatrix;
    Matrix4x4 mat = WorldMatrix->Transpose();
    m_DeviceContext->UpdateSubresource(m_WorldBuffer.Get(), 0, nullptr, &mat, 0, 0);
}

/**
 * @brief 任意のビュー行列をシェーダーにセットします。
 * @param ViewMatrix ビュー行列へのポインタ
 */
void Renderer::SetViewMatrix(Matrix4x4* ViewMatrix)
{
    Matrix4x4 mat = ViewMatrix->Transpose();
    m_DeviceContext->UpdateSubresource(m_ViewBuffer.Get(), 0, nullptr, &mat, 0, 0);
}

/**
 * @brief 任意のプロジェクション行列をシェーダーにセットします。
 * @param ProjectionMatrix 射影行列へのポインタ
 */
void Renderer::SetProjectionMatrix(Matrix4x4* ProjectionMatrix)
{
    Matrix4x4 mat = ProjectionMatrix->Transpose();
    m_DeviceContext->UpdateSubresource(m_ProjectionBuffer.Get(), 0, nullptr, &mat, 0, 0);
}

/**
 * @brief マテリアル（表面材質）情報をセットします。
 * @param Material マテリアル情報
 */
void Renderer::SetMaterial(MATERIAL Material)
{
    m_DeviceContext->UpdateSubresource(m_MaterialBuffer.Get(), 0, nullptr, &Material, 0, 0);
}

/**
 * @brief ライト（光源）情報をセットします。
 * @param Light ライト情報
 */
void Renderer::SetLight(LIGHT Light)
{
    m_DeviceContext->UpdateSubresource(m_LightBuffer.Get(), 0, nullptr, &Light, 0, 0);
    m_DeviceContext->VSSetConstantBuffers(4, 1, m_LightBuffer.GetAddressOf());
    m_DeviceContext->PSSetConstantBuffers(4, 1, m_LightBuffer.GetAddressOf());
    m_Light = Light;
}

/**
 * @brief ライト（光源）情報を取得します
 * @param Light ライト情報
 */
LIGHT Renderer::GetLight()
{
    return m_Light;
}

/**
 * @brief 指定したブレンドステートをセットします。
 * @param nBlendState 使用するブレンドステートの種類
 */
void Renderer::SetBlendState(int nBlendState)
{
    if (nBlendState >= 0 && nBlendState < MAX_BLENDSTATE) {
        float blendFactor[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        m_DeviceContext->OMSetBlendState(m_BlendState[nBlendState].Get(), blendFactor, 0xffffffff);
    }
}

/**
 * @brief 面の除外（カリング）を無効または有効にします。
 * @param cullflag trueでカリングON（通常）、falseでカリングOFF（両面描画）
 */
void Renderer::DisableCulling(bool cullflag)
{
    D3D11_RASTERIZER_DESC rasterizerDesc{};
    rasterizerDesc.FillMode = D3D11_FILL_SOLID;
    rasterizerDesc.CullMode = cullflag ? D3D11_CULL_BACK : D3D11_CULL_NONE;
    rasterizerDesc.FrontCounterClockwise = FALSE;
    rasterizerDesc.DepthBias = 0;
    rasterizerDesc.SlopeScaledDepthBias = 0.0f;
    rasterizerDesc.DepthClipEnable = TRUE;
    rasterizerDesc.ScissorEnable = FALSE;
    rasterizerDesc.MultisampleEnable = FALSE;
    rasterizerDesc.AntialiasedLineEnable = FALSE;

    ComPtr<ID3D11RasterizerState> pRasterizerState;
    HRESULT hr = m_Device->CreateRasterizerState(&rasterizerDesc, pRasterizerState.GetAddressOf());
    if (FAILED(hr))
        return;

    m_DeviceContext->RSSetState(pRasterizerState.Get());
}


/**
 * @brief ラスタライザステートのフィルモード（塗りつぶし/ワイヤーフレーム）を設定します。
 * @param FillMode D3D11_FILL_SOLID または D3D11_FILL_WIREFRAME
 */
void Renderer::SetFillMode(D3D11_FILL_MODE FillMode)
{
    D3D11_RASTERIZER_DESC rasterizerDesc{};
    rasterizerDesc.FillMode = FillMode;
    rasterizerDesc.CullMode = D3D11_CULL_BACK;
    rasterizerDesc.DepthClipEnable = TRUE;
    rasterizerDesc.MultisampleEnable = FALSE;

    ComPtr<ID3D11RasterizerState> rs;
    m_Device->CreateRasterizerState(&rasterizerDesc, rs.GetAddressOf());
    m_DeviceContext->RSSetState(rs.Get());
}

/**
 * @brief 深度テストを常にパスさせる設定に変更します。
 *
 * @details
 * - 深度テストは有効（DepthEnable = TRUE）
 * - ただし、常に「描画OK」（DepthFunc = D3D11_COMPARISON_ALWAYS）
 * - 深度バッファにも書き込む（DepthWriteMask = ALL）
 */
void Renderer::SetDepthAllwaysWrite()
{
    D3D11_DEPTH_STENCIL_DESC depthStencilDesc{};
    depthStencilDesc.DepthEnable = TRUE;
    depthStencilDesc.DepthFunc = D3D11_COMPARISON_ALWAYS; // 常に深度テスト成功
    depthStencilDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    depthStencilDesc.StencilEnable = FALSE; // ステンシルテストは無効

    ComPtr<ID3D11DepthStencilState> pDepthStencilState;
    HRESULT hr = m_Device->CreateDepthStencilState(&depthStencilDesc, pDepthStencilState.GetAddressOf());
    if (SUCCEEDED(hr))
    {
        m_DeviceContext->OMSetDepthStencilState(pDepthStencilState.Get(), 0);
    }
}
