//----------------------------------------------------------------------------
//! @file   renderer.cpp
//! @brief  Direct3D 11 のデバイス、スワップチェーン、描画の状態、定数バッファーを管理する Renderer の実装
//! @detail 画面の表示はフリップ方式を既定とし、表示待ちのフレームの数を制限して、入力から表示までの遅延を短くしています。
//----------------------------------------------------------------------------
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

//----------------------------------------------------------------------------
//! 開発用の設定ファイル dev_settings.ini から、キーに対応する値を1つ読み出す
//! @param  [in] key 設定のキー。ファイルの行は「キー=値」の形
//! @return 行末の改行と空白を除いた値。ファイルやキーがない場合は空の文字列
//----------------------------------------------------------------------------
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

}    // namespace

//============================================================================
//! @name Renderer の静的メンバー変数の定義
//============================================================================
//!@{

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

//!@}

namespace
{

    //--------------------------------------------------------------
    //! 影の描画と参照に使う定数バッファーの値
    //! @detail シェーダーの cbuffer ShadowBuffer (b7) と、メンバーの型と並び順を一致させてください。
    //--------------------------------------------------------------
    struct SHADOWPARAM
    {
        //! ワールド座標からライトのクリップ空間への行列
        Matrix4x4 LightViewProjection;

        //! [x___]: シャドウマップ1テクセルの UV の大きさ。PCF の参照の間隔に使う
        //! [_y__]: 1 で影を有効にする
        //! [__z_]: 影を調べる位置を法線の向きへずらす量 (ワールド単位)。ノーマルオフセット
        //! [___w]: 未使用
        Vector4 Params;
    };

}    // namespace

//----------------------------------------------------------------------------
//! デバイス、スワップチェーン、描画先、描画の状態、定数バッファーを作成する
//----------------------------------------------------------------------------
void Renderer::Init()
{
    HRESULT hr = S_OK;

    //--------------------------------------------------------------
    // 画面の表示方式を決めて、デバイスとスワップチェーンを作成する
    //--------------------------------------------------------------
    DXGI_SWAP_CHAIN_DESC swapChainDesc{};
    swapChainDesc.BufferCount = 1;                                     // コピー方式のバッファー数。フリップ方式では下で 2 に変える
    swapChainDesc.BufferDesc.Width = Application::GetWidth();          // ウィンドウのクライアント領域の幅 (ピクセル)
    swapChainDesc.BufferDesc.Height = Application::GetHeight();        // ウィンドウのクライアント領域の高さ (ピクセル)
    swapChainDesc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;      // 各色 8 ビットの表示用の形式
    swapChainDesc.BufferDesc.RefreshRate.Numerator = 60;               // 全画面表示のときのリフレッシュレート 60 Hz の分子
    swapChainDesc.BufferDesc.RefreshRate.Denominator = 1;              // リフレッシュレートの分母
    swapChainDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;       // 描画先として使う
    swapChainDesc.OutputWindow = Application::GetWindow();             // 表示先のウィンドウ
    swapChainDesc.SampleDesc.Count = 1;                                // マルチサンプリングを使わない
    swapChainDesc.SampleDesc.Quality = 0;                              // マルチサンプリングを使わないときの品質
    swapChainDesc.Windowed = TRUE;                                     // ウィンドウ表示で始める

    // コピー方式 (DXGI_SWAP_EFFECT_DISCARD、バッファー1枚) では、描き終えたフレームが表示待ちで最大3枚たまり、操作してから表示されるまでに約3フレーム以上遅れる
    // 計測では毎フレーム Present で約 10 ms 待っており、表示待ちの列が満杯だった
    // フリップ方式にして表示待ちのフレームの数を制限し、フレームの最初に次のフレームを描いてよい合図を待つと、入力を読んでから表示されるまでが短くなる
    // dev_settings.ini の swap_flip=0 でコピー方式にできる
    m_FlipModel = ReadRendererSetting("swap_flip") != "0";
    const bool wantVsync = ReadRendererSetting("vsync") == "1";
    m_AllowTearing = false;
    if (m_FlipModel)
    {
        swapChainDesc.BufferCount = 2;                                                  // フリップ方式で必要な最小の数
        swapChainDesc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;                       // フリップ方式
        swapChainDesc.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;       // 次のフレームを描いてよい合図を待てるようにする
        // ウィンドウ表示では、画面の合成 (60 Hz なら毎秒60回) でフレームが受け取られるまで次へ進めず、垂直同期を外しても 60 fps で止まる
        // ティアリングの許可を付けると、待たずに次のフレームを描ける
        // ウィンドウが合成されている間は画面は裂けない。全画面と同じ扱いになったときだけ裂けることがある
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
        // フリップ方式が使えない環境 (古い Windows など) では、コピー方式で作り直す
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
    // 60 Hz の画面でも 120 fps で回せるように、フリップ方式では既定で垂直同期を外す
    // フリップ方式では画面は裂けず、画面を合成するときに一番新しいフレームが使われる
    // vsync=1 で画面の更新に合わせる (60 Hz なら 60 fps)。コピー方式 (swap_flip=0) では常に合わせる
    m_SyncInterval = (!m_FlipModel || wantVsync) ? 1u : 0u;
    if (m_FlipModel)
    {
        ComPtr<IDXGISwapChain2> swapChain2;
        if (SUCCEEDED(m_SwapChain.As(&swapChain2)))
        {
            // 表示待ちにできるフレームの数。1 は遅延が最も短いが、重いフレームが1つあるとそのまま1フレーム落ちる
            // 2 なら1フレーム分の余裕がある (遅延は約1フレーム増える)。dev_settings.ini の frame_latency=1〜3 で変えられる
            const std::string latencySetting = ReadRendererSetting("frame_latency");
            const UINT latency = latencySetting.empty()
                ? 2u
                : static_cast<UINT>((std::max)(1, (std::min)(3, std::atoi(latencySetting.c_str()))));
            swapChain2->SetMaximumFrameLatency(latency);
            m_FrameLatencyWaitable = swapChain2->GetFrameLatencyWaitableObject();
        }
    }

    //--------------------------------------------------------------
    // 本描画の描画先と深度バッファーを作成し、描画の状態の既定値を設定する
    //--------------------------------------------------------------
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
    textureDesc.Width = swapChainDesc.BufferDesc.Width;          // バックバッファーと同じ幅
    textureDesc.Height = swapChainDesc.BufferDesc.Height;        // バックバッファーと同じ高さ
    textureDesc.MipLevels = 1;                                   // 深度バッファーにミップマップは不要
    textureDesc.ArraySize = 1;                                   // 配列にしない
    textureDesc.Format = DXGI_FORMAT_D32_FLOAT;                  // 32ビット浮動小数点の深度。ステンシルは使わない
    textureDesc.SampleDesc = swapChainDesc.SampleDesc;           // バックバッファーとサンプル数を一致させる
    textureDesc.Usage = D3D11_USAGE_DEFAULT;                     // GPU でだけ読み書きする
    textureDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL;            // 深度バッファーとして使う
    hr = m_Device->CreateTexture2D(&textureDesc, nullptr, depthStencil.GetAddressOf());
    if (FAILED(hr)) {
        throw std::runtime_error("Failed to create depthStencil.");
    }

    D3D11_DEPTH_STENCIL_VIEW_DESC depthStencilViewDesc{};
    depthStencilViewDesc.Format = textureDesc.Format;                       // テクスチャと同じ形式
    depthStencilViewDesc.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;     // マルチサンプリングなしの2次元テクスチャ
    hr = m_Device->CreateDepthStencilView(depthStencil.Get(), &depthStencilViewDesc, m_DepthStencilView.GetAddressOf());
    if (FAILED(hr)) {
        throw std::runtime_error("Failed to create depthStencilView.");
    }

    m_DeviceContext->OMSetRenderTargets(1, m_RenderTargetView.GetAddressOf(), m_DepthStencilView.Get());

    D3D11_VIEWPORT viewport;
    viewport.Width = static_cast<FLOAT>(Application::GetWidth());       // クライアント領域全体に描く
    viewport.Height = static_cast<FLOAT>(Application::GetHeight());     // クライアント領域全体に描く
    viewport.MinDepth = 0.0f;                                           // 深度の範囲の最小
    viewport.MaxDepth = 1.0f;                                           // 深度の範囲の最大
    viewport.TopLeftX = 0;                                              // 左上の角から描く
    viewport.TopLeftY = 0;                                              // 左上の角から描く
    m_DeviceContext->RSSetViewports(1, &viewport);


    D3D11_RASTERIZER_DESC rasterizerDesc{};
    rasterizerDesc.FillMode = D3D11_FILL_SOLID;      // 面を塗りつぶす
    rasterizerDesc.CullMode = D3D11_CULL_BACK;       // 裏向きの面を描かない
    rasterizerDesc.DepthClipEnable = TRUE;           // 視錐台の前後の面の外側を描かない

    ComPtr<ID3D11RasterizerState> rs;
    m_Device->CreateRasterizerState(&rasterizerDesc, rs.GetAddressOf());
    m_DeviceContext->RSSetState(rs.Get());

    // EBlendState の順に作る。1つの記述を少しずつ変えて、合成なし、半透明合成、加算合成、減算合成の順に作成する
    D3D11_BLEND_DESC BlendDesc{};
    BlendDesc.AlphaToCoverageEnable = FALSE;                                            // アルファから被覆率を求めない
    BlendDesc.IndependentBlendEnable = TRUE;                                            // 描画先ごとに別の合成を設定できるようにする
    BlendDesc.RenderTarget[0].BlendEnable = FALSE;                                      // BS_NONE では合成しない
    BlendDesc.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;                         // 描く色にアルファを掛ける
    BlendDesc.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;                    // 描画先の色に (1 - アルファ) を掛ける
    BlendDesc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;                             // 2つの色を足す
    BlendDesc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;                          // 描くアルファをそのまま書き込む
    BlendDesc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;                        // 描画先のアルファは残さない
    BlendDesc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;                        // アルファも足す
    BlendDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;     // RGBA の全てを書き込む

    m_Device->CreateBlendState(&BlendDesc, m_BlendState[0].GetAddressOf());
    BlendDesc.RenderTarget[0].BlendEnable = TRUE;
    m_Device->CreateBlendState(&BlendDesc, m_BlendState[1].GetAddressOf());
    m_Device->CreateBlendState(&BlendDesc, m_BlendStateATC.GetAddressOf());

    BlendDesc.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
    m_Device->CreateBlendState(&BlendDesc, m_BlendState[2].GetAddressOf());

    BlendDesc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_REV_SUBTRACT;
    m_Device->CreateBlendState(&BlendDesc, m_BlendState[3].GetAddressOf());

    SetBlendState(BS_ALPHABLEND);

    // 深度テストありとなしの2つを作り、SetDepthEnable で切り替える
    D3D11_DEPTH_STENCIL_DESC depthStencilDesc{};
    depthStencilDesc.DepthEnable = TRUE;                                // 深度テストを行う
    depthStencilDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;       // 深度を書き込む
    depthStencilDesc.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;           // 同じ深度の面も重ねて描けるようにする
    depthStencilDesc.StencilEnable = FALSE;                             // ステンシルは使わない

    m_Device->CreateDepthStencilState(&depthStencilDesc, m_DepthStateEnable.GetAddressOf());

    depthStencilDesc.DepthEnable = FALSE;
    depthStencilDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    m_Device->CreateDepthStencilState(&depthStencilDesc, m_DepthStateDisable.GetAddressOf());

    m_DeviceContext->OMSetDepthStencilState(m_DepthStateEnable.Get(), 0);

    // ピクセルステージのスロット s0 に置く、通常のテクスチャ用のサンプラー
    D3D11_SAMPLER_DESC samplerDesc{};
    samplerDesc.Filter = D3D11_FILTER_ANISOTROPIC;          // 斜めから見た面のテクスチャをぼやけにくくする
    samplerDesc.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;      // 0〜1 の外側はテクスチャを繰り返す
    samplerDesc.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;      // 0〜1 の外側はテクスチャを繰り返す
    samplerDesc.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;      // 0〜1 の外側はテクスチャを繰り返す
    samplerDesc.MaxAnisotropy = 4;                          // 異方性フィルタリングの最大の段階
    samplerDesc.MaxLOD = D3D11_FLOAT32_MAX;                 // 全てのミップマップのレベルを使う

    ComPtr<ID3D11SamplerState> samplerState;
    m_Device->CreateSamplerState(&samplerDesc, samplerState.GetAddressOf());
    m_DeviceContext->PSSetSamplers(0, 1, samplerState.GetAddressOf());

    // 定数バッファーのスロットは b0 ワールド、b1 ビュー、b2 射影、b3 マテリアル、b4 ライト、b7 影、b8 キャラクターの色の変化。シェーダーの cbuffer の register と一致させる
    D3D11_BUFFER_DESC bufferDesc{};
    bufferDesc.ByteWidth = sizeof(Matrix4x4);               // 行列1つ分。後で用途ごとに大きさを変える
    bufferDesc.Usage = D3D11_USAGE_DEFAULT;                 // UpdateSubresource で書き換える
    bufferDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;      // 定数バッファーとして使う
    bufferDesc.CPUAccessFlags = 0;                          // Map で書き換えない
    bufferDesc.MiscFlags = 0;                               // 特別な用途はない
    bufferDesc.StructureByteStride = sizeof(float);         // 構造化バッファーではないため読み出されない値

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

    // 各場面で SetLight を呼ぶ前にも描画できるように、既定のライトとマテリアルを書き込んでおく
    LIGHT light{};
    light.Enable = true;                                        // ライトを使う
    light.Direction = Vector4(0.5f, -1.0f, 0.8f, 0.0f);         // 斜め上から差す向き。w は方向のため 0
    light.Direction.Normalize();
    light.Ambient = Color(0.2f, 0.2f, 0.2f, 1.0f);              // 光が当たらない面も真っ黒にしない明るさ
    light.Diffuse = Color(1.5f, 1.5f, 1.5f, 1.0f);              // 1 を超える値で、光が当たる面を明るくする
    SetLight(light);

    MATERIAL material{};
    material.Diffuse = Color(1.0f, 1.0f, 1.0f, 1.0f);           // 白。ライトの色をそのまま反映する
    material.Ambient = Color(1.0f, 1.0f, 1.0f, 1.0f);           // 白。環境光をそのまま反映する
    SetMaterial(material);

    m_DeviceContext->VSSetConstantBuffers(3, 1, m_MaterialBuffer.GetAddressOf());
    m_DeviceContext->PSSetConstantBuffers(3, 1, m_MaterialBuffer.GetAddressOf());
    
    m_DeviceContext->VSSetConstantBuffers(4, 1, m_LightBuffer.GetAddressOf());
    m_DeviceContext->PSSetConstantBuffers(4, 1, m_LightBuffer.GetAddressOf());

    //--------------------------------------------------------------
    // 平行光源から見た深度を書き込むシャドウマップと、影の参照に使うリソースを作成する
    //--------------------------------------------------------------
    // 深度を書き込み、かつシェーダーから読み出すため、テクスチャは TYPELESS で作り、
    // 深度ステンシルビュー (D32_FLOAT) とシェーダーリソースビュー (R32_FLOAT) をそれぞれ別の形式で作成する
    D3D11_TEXTURE2D_DESC shadowTexDesc{};
    shadowTexDesc.Width = SHADOW_MAP_SIZE;                                              // 正方形のシャドウマップの幅 (テクセル)
    shadowTexDesc.Height = SHADOW_MAP_SIZE;                                             // 正方形のシャドウマップの高さ (テクセル)
    shadowTexDesc.MipLevels = 1;                                                        // 深度の比較にミップマップは使わない
    shadowTexDesc.ArraySize = 1;                                                        // 配列にしない
    shadowTexDesc.Format = DXGI_FORMAT_R32_TYPELESS;                                    // 深度とシェーダーリソースの両方の形式で見るため
    shadowTexDesc.SampleDesc.Count = 1;                                                 // マルチサンプリングを使わない
    shadowTexDesc.Usage = D3D11_USAGE_DEFAULT;                                          // GPU でだけ読み書きする
    shadowTexDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;    // 深度の書き込みとシェーダーからの読み出しの両方に使う
    m_Device->CreateTexture2D(&shadowTexDesc, nullptr, m_ShadowTexture.GetAddressOf());

    D3D11_DEPTH_STENCIL_VIEW_DESC shadowDsvDesc{};
    shadowDsvDesc.Format = DXGI_FORMAT_D32_FLOAT;                       // 深度として書き込むときの形式
    shadowDsvDesc.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;        // マルチサンプリングなしの2次元テクスチャ
    m_Device->CreateDepthStencilView(
        m_ShadowTexture.Get(), &shadowDsvDesc, m_ShadowDSV.GetAddressOf());

    D3D11_SHADER_RESOURCE_VIEW_DESC shadowSrvDesc{};
    shadowSrvDesc.Format = DXGI_FORMAT_R32_FLOAT;                       // シェーダーから深度を読み出すときの形式
    shadowSrvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;        // 2次元テクスチャ
    shadowSrvDesc.Texture2D.MipLevels = 1;                              // ミップマップのレベルは1つだけ
    m_Device->CreateShaderResourceView(
        m_ShadowTexture.Get(), &shadowSrvDesc, m_ShadowSRV.GetAddressOf());

    // 比較サンプラーで、深度の比較をテクスチャの読み出しの中で行い、
    // 4テクセルの比較結果を補間して、影の輪郭のジャギーを和らげる
    D3D11_SAMPLER_DESC shadowSamplerDesc{};
    shadowSamplerDesc.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;    // 比較結果を線形補間する
    // シャドウマップの外側は遮蔽なしとして扱うため、境界色 1.0 (最も奥の深度) にする
    shadowSamplerDesc.AddressU = D3D11_TEXTURE_ADDRESS_BORDER;          // 外側は境界色
    shadowSamplerDesc.AddressV = D3D11_TEXTURE_ADDRESS_BORDER;          // 外側は境界色
    shadowSamplerDesc.AddressW = D3D11_TEXTURE_ADDRESS_BORDER;          // 外側は境界色
    shadowSamplerDesc.BorderColor[0] = 1.0f;                            // 最も奥の深度
    shadowSamplerDesc.BorderColor[1] = 1.0f;                            // 最も奥の深度
    shadowSamplerDesc.BorderColor[2] = 1.0f;                            // 最も奥の深度
    shadowSamplerDesc.BorderColor[3] = 1.0f;                            // 最も奥の深度
    shadowSamplerDesc.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;     // シャドウマップの深度以下なら光が当たる
    shadowSamplerDesc.MaxLOD = D3D11_FLOAT32_MAX;                       // ミップマップのレベルを制限しない
    m_Device->CreateSamplerState(&shadowSamplerDesc, m_ShadowSampler.GetAddressOf());
    m_DeviceContext->PSSetSamplers(1, 1, m_ShadowSampler.GetAddressOf());

    // 影の生成のときだけ深度に傾斜バイアスを掛け、自分自身を影と誤って判定して縞模様が出るシャドウアクネを防ぐ
    // 裏面も描く。ワイバーンの翼の膜のような厚みのない片面だけの形は、表がライトの反対を向いた瞬間に裏面カリングで消え、地面に骨だけの影が落ちる
    // 裏面はライトから見て表面より奥にあるため、光が当たる面の判定は変わらない
    D3D11_RASTERIZER_DESC shadowRasterDesc{};
    shadowRasterDesc.FillMode = D3D11_FILL_SOLID;       // 面を塗りつぶす
    shadowRasterDesc.CullMode = D3D11_CULL_NONE;        // 表と裏の両方を描く
    shadowRasterDesc.DepthClipEnable = TRUE;            // ライトの視錐台の外側を描かない
    // 大きすぎると、背中のとげが胴体へ落とす影のような、近い場所への影が消える
    // DepthBias 2000、SlopeScaledDepthBias 2.0 では、とげの付け根の影がほとんど出なかった
    // 光に対して斜めの面の縞は、シェーダーで境目の近くの影を弱めて抑える
    shadowRasterDesc.DepthBias = 600;                   // 深度に一律に足すバイアス
    shadowRasterDesc.SlopeScaledDepthBias = 1.5f;       // 面の傾きに比例して足すバイアスの係数
    shadowRasterDesc.DepthBiasClamp = 0.0f;             // バイアスの上限を設けない
    m_Device->CreateRasterizerState(&shadowRasterDesc, m_ShadowRasterizer.GetAddressOf());

    bufferDesc.ByteWidth = sizeof(SHADOWPARAM);
    m_Device->CreateBuffer(&bufferDesc, nullptr, m_ShadowBuffer.GetAddressOf());
    m_DeviceContext->VSSetConstantBuffers(7, 1, m_ShadowBuffer.GetAddressOf());
    m_DeviceContext->PSSetConstantBuffers(7, 1, m_ShadowBuffer.GetAddressOf());

    // 影を使わない場面でも初期化されていない値を読み出さないように、影を無効にした値を書き込んでおく
    SetLightViewProjection(Matrix4x4::Identity, false);

    // キャラクターの色の変化は、既定では加える量を 0 にして無効にしておく
    bufferDesc.ByteWidth = sizeof(Vector4);
    m_Device->CreateBuffer(&bufferDesc, nullptr, m_TintBuffer.GetAddressOf());
    m_DeviceContext->VSSetConstantBuffers(8, 1, m_TintBuffer.GetAddressOf());
    m_DeviceContext->PSSetConstantBuffers(8, 1, m_TintBuffer.GetAddressOf());
    SetCharacterTint(Vector4(0.0f, 0.0f, 0.0f, 0.0f));
}

//----------------------------------------------------------------------------
//! キャラクターへ加える色を設定する
//----------------------------------------------------------------------------
void Renderer::SetCharacterTint(const Vector4& color)
{
    if (!m_TintBuffer)
        return;
    m_DeviceContext->UpdateSubresource(m_TintBuffer.Get(), 0, nullptr, &color, 0, 0);
}

//----------------------------------------------------------------------------
//! 作成したリソースを解放する
//----------------------------------------------------------------------------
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

//----------------------------------------------------------------------------
//! 1フレームの描画を始める。描画先と深度バッファーを消去し、本描画の描画先を設定する
//----------------------------------------------------------------------------
void Renderer::Begin()
{
    float clearColor[4] = { 0.10f, 0.18f, 0.55f, 1.0f };    // 描かれなかった部分に見える濃い青

    m_DeviceContext->ClearRenderTargetView(m_RenderTargetView.Get(), clearColor);
    m_DeviceContext->ClearDepthStencilView(m_DepthStencilView.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);
    // フリップ方式では Present のたびに描画先 (画面) の割り当てが外れるため、毎フレーム設定し直す
    // 設定し直さないと、途中で描画先を設定する処理を通らない場面 (タイトルなど) では何も描かれず、消去した色だけが表示される
    RestoreMainRenderTarget();
}

//----------------------------------------------------------------------------
//! 1フレームの描画を終え、画面に表示する
//----------------------------------------------------------------------------
void Renderer::End()
{
    if (!m_PendingFrameEndPng.empty())
    {
        SaveBackBufferPng(m_PendingFrameEndPng.c_str());
        m_PendingFrameEndPng.clear();
    }
    // DXGI_PRESENT_ALLOW_TEARING は垂直同期を待たない場合にだけ指定できる
    m_SwapChain->Present(m_SyncInterval, (m_SyncInterval == 0 && m_AllowTearing) ? DXGI_PRESENT_ALLOW_TEARING : 0);
}

//----------------------------------------------------------------------------
//! 表示待ちのフレームが溜まりすぎないように、次のフレームを描いてよくなるまで待つ。フレームの最初に呼ぶ
//----------------------------------------------------------------------------
void Renderer::WaitForNextFrame()
{
    // フリップ方式のときだけ、表示待ちのフレームが上限より少なくなるまで待つ。この後に入力を読むと、表示されるまでが短くなる
    // 合図が来ない場合に止まり続けないように、待つ時間は最大 100 ミリ秒
    if (m_FrameLatencyWaitable)
        WaitForSingleObjectEx(m_FrameLatencyWaitable, 100, TRUE);
}

//----------------------------------------------------------------------------
//! 現在のバックバッファーを PNG で保存する。Present の前に呼ぶ
//----------------------------------------------------------------------------
bool Renderer::SaveBackBufferPng(const wchar_t* path)
{
    // 同梱の DirectXTK のライブラリには画面の保存 (ScreenGrab) が含まれていないため、WIC で直接書き出す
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

    // CPU で読み出せる複製を作る。マルチサンプリングの場合は、先に1サンプルへまとめる
    ComPtr<ID3D11Texture2D> source = backBuffer;
    if (desc.SampleDesc.Count > 1)
    {
        D3D11_TEXTURE2D_DESC resolvedDesc = desc;
        resolvedDesc.SampleDesc = { 1, 0 };               // まとめた後は1サンプル
        resolvedDesc.Usage = D3D11_USAGE_DEFAULT;         // ResolveSubresource の書き込み先は GPU 側のテクスチャ
        resolvedDesc.BindFlags = 0;                       // 描画先やシェーダーリソースとしては使わない
        resolvedDesc.CPUAccessFlags = 0;                  // CPU からは読み出さない
        resolvedDesc.MiscFlags = 0;                       // 特別な用途はない
        ComPtr<ID3D11Texture2D> resolved;
        if (FAILED(m_Device->CreateTexture2D(&resolvedDesc, nullptr, resolved.GetAddressOf())))
            return false;
        m_DeviceContext->ResolveSubresource(resolved.Get(), 0, backBuffer.Get(), 0, desc.Format);
        source = resolved;
    }
    D3D11_TEXTURE2D_DESC stagingDesc = desc;
    stagingDesc.SampleDesc = { 1, 0 };                    // ステージングのテクスチャはマルチサンプリングにできない
    stagingDesc.Usage = D3D11_USAGE_STAGING;              // CPU へ複製するためのテクスチャ
    stagingDesc.BindFlags = 0;                            // ステージングのテクスチャはパイプラインに設定できない
    stagingDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;   // Map で読み出す
    stagingDesc.MiscFlags = 0;                            // 特別な用途はない
    ComPtr<ID3D11Texture2D> staging;
    if (FAILED(m_Device->CreateTexture2D(&stagingDesc, nullptr, staging.GetAddressOf())))
        return false;
    m_DeviceContext->CopyResource(staging.Get(), source.Get());

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(m_DeviceContext->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
        return false;
    // バックバッファーのアルファは 0 のまま残っている部分があり、そのまま保存すると画像が透ける
    // アルファを捨てて24ビット (BGR) へ詰め直す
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

    // PNG の書き出しには WIC (COM) を使う。このスレッドで初期化済みの場合、CoInitializeEx は何もせずに S_FALSE か RPC_E_CHANGED_MODE を返す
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

//----------------------------------------------------------------------------
//! 影の描画先 (シャドウマップ) へ切り替える
//----------------------------------------------------------------------------
void Renderer::BeginShadowPass()
{
    if (!m_ShadowDSV)
        return;

    // シャドウマップがピクセルステージのスロット t1 に設定されたままだと、同じリソースの読み出しと書き込みが重なるため、
    // 書き込み先として設定できない。先にスロットから外す
    ID3D11ShaderResourceView* nullSrv[1] = { nullptr };
    m_DeviceContext->PSSetShaderResources(1, 1, nullSrv);

    // 深度だけを書き込むため、レンダーターゲットは設定しない
    ID3D11RenderTargetView* nullRtv[1] = { nullptr };
    m_DeviceContext->OMSetRenderTargets(1, nullRtv, m_ShadowDSV.Get());
    m_DeviceContext->ClearDepthStencilView(
        m_ShadowDSV.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);

    D3D11_VIEWPORT viewport{};
    viewport.Width = static_cast<float>(SHADOW_MAP_SIZE);       // シャドウマップ全体に描く
    viewport.Height = static_cast<float>(SHADOW_MAP_SIZE);      // シャドウマップ全体に描く
    viewport.MinDepth = 0.0f;                                   // 深度の範囲の最小
    viewport.MaxDepth = 1.0f;                                   // 深度の範囲の最大
    viewport.TopLeftX = 0.0f;                                   // 左上の角から描く
    viewport.TopLeftY = 0.0f;                                   // 左上の角から描く
    m_DeviceContext->RSSetViewports(1, &viewport);

    if (m_ShadowRasterizer)
        m_DeviceContext->RSSetState(m_ShadowRasterizer.Get());
}

//----------------------------------------------------------------------------
//! 本描画の描画先へ戻し、書き込んだシャドウマップを参照できるように設定する
//----------------------------------------------------------------------------
void Renderer::EndShadowPass()
{
    RestoreMainRenderTarget();

    // 影の生成のために深度バイアス付きのラスタライザの状態へ切り替えていたため、通常の裏面カリングへ戻す
    // 戻さないと、本描画の全体にバイアスが掛かる
    DisableCulling(true);

    // 書き込んだ深度を本描画から読み出せるように、ピクセルステージのスロット t1 に設定する
    if (m_ShadowSRV)
        m_DeviceContext->PSSetShaderResources(1, 1, m_ShadowSRV.GetAddressOf());
}

//----------------------------------------------------------------------------
//! ライトから見たビュー射影行列と、影の参照の設定を書き込む
//----------------------------------------------------------------------------
void Renderer::SetLightViewProjection(const Matrix4x4& lightViewProjection, bool enabled, float normalOffset)
{
    if (!m_ShadowBuffer)
        return;

    SHADOWPARAM param{};
    // 定数バッファーの行列は列優先で読み出されるため、他の行列と同じく転置して書き込む
    param.LightViewProjection = lightViewProjection.Transpose();
    param.Params = Vector4(
        1.0f / static_cast<float>(SHADOW_MAP_SIZE),
        enabled ? 1.0f : 0.0f,
        normalOffset,
        0.0f);
    m_DeviceContext->UpdateSubresource(m_ShadowBuffer.Get(), 0, nullptr, &param, 0, 0);
}

//----------------------------------------------------------------------------
//! 本描画の描画先と、画面全体のビューポートを設定する
//----------------------------------------------------------------------------
void Renderer::RestoreMainRenderTarget()
{
    ID3D11RenderTargetView* renderTarget = m_RenderTargetView.Get();
    m_DeviceContext->OMSetRenderTargets(1, &renderTarget, m_DepthStencilView.Get());

    D3D11_VIEWPORT viewport{};
    viewport.Width = static_cast<float>(Application::GetWidth());       // クライアント領域全体に描く
    viewport.Height = static_cast<float>(Application::GetHeight());     // クライアント領域全体に描く
    viewport.MinDepth = 0.0f;                                           // 深度の範囲の最小
    viewport.MaxDepth = 1.0f;                                           // 深度の範囲の最大
    m_DeviceContext->RSSetViewports(1, &viewport);
}

//----------------------------------------------------------------------------
//! 深度テストと深度の書き込みを、有効か無効に切り替える
//----------------------------------------------------------------------------
void Renderer::SetDepthEnable(bool Enable)
{
    m_DeviceContext->OMSetDepthStencilState(
        Enable ? m_DepthStateEnable.Get() : m_DepthStateDisable.Get(), 0);
}

//----------------------------------------------------------------------------
//! 半透明合成のブレンドステートと、合成なしのブレンドステートを切り替える
//----------------------------------------------------------------------------
void Renderer::SetATCEnable(bool Enable)
{
    float blendFactor[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    m_DeviceContext->OMSetBlendState(
        Enable ? m_BlendStateATC.Get() : m_BlendState[0].Get(),
        blendFactor, 0xffffffff);
}

//----------------------------------------------------------------------------
//! 画面の左上を原点とし、1単位を1ピクセルとする2D描画用の行列を設定する
//----------------------------------------------------------------------------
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

//----------------------------------------------------------------------------
//! ワールド行列を定数バッファーへ書き込み、GetWorldMatrix で返す値として保持する
//----------------------------------------------------------------------------
void Renderer::SetWorldMatrix(Matrix4x4* WorldMatrix)
{
    m_currentWorldMatrix = *WorldMatrix;
    Matrix4x4 mat = WorldMatrix->Transpose();
    m_DeviceContext->UpdateSubresource(m_WorldBuffer.Get(), 0, nullptr, &mat, 0, 0);
}

//----------------------------------------------------------------------------
//! ビュー行列を定数バッファーへ書き込む
//----------------------------------------------------------------------------
void Renderer::SetViewMatrix(Matrix4x4* ViewMatrix)
{
    Matrix4x4 mat = ViewMatrix->Transpose();
    m_DeviceContext->UpdateSubresource(m_ViewBuffer.Get(), 0, nullptr, &mat, 0, 0);
}

//----------------------------------------------------------------------------
//! 射影行列を定数バッファーへ書き込む
//----------------------------------------------------------------------------
void Renderer::SetProjectionMatrix(Matrix4x4* ProjectionMatrix)
{
    Matrix4x4 mat = ProjectionMatrix->Transpose();
    m_DeviceContext->UpdateSubresource(m_ProjectionBuffer.Get(), 0, nullptr, &mat, 0, 0);
}

//----------------------------------------------------------------------------
//! マテリアルを定数バッファーへ書き込む
//----------------------------------------------------------------------------
void Renderer::SetMaterial(MATERIAL Material)
{
    m_DeviceContext->UpdateSubresource(m_MaterialBuffer.Get(), 0, nullptr, &Material, 0, 0);
}

//----------------------------------------------------------------------------
//! ライトを定数バッファーへ書き込み、GetLight で返す値として保持する
//----------------------------------------------------------------------------
void Renderer::SetLight(LIGHT Light)
{
    m_DeviceContext->UpdateSubresource(m_LightBuffer.Get(), 0, nullptr, &Light, 0, 0);
    m_DeviceContext->VSSetConstantBuffers(4, 1, m_LightBuffer.GetAddressOf());
    m_DeviceContext->PSSetConstantBuffers(4, 1, m_LightBuffer.GetAddressOf());
    m_Light = Light;
}

//----------------------------------------------------------------------------
//! 最後に SetLight で設定したライトを返す
//----------------------------------------------------------------------------
LIGHT Renderer::GetLight()
{
    return m_Light;
}

//----------------------------------------------------------------------------
//! ブレンドステートを切り替える。範囲外の値は無視する
//----------------------------------------------------------------------------
void Renderer::SetBlendState(int nBlendState)
{
    if (nBlendState >= 0 && nBlendState < MAX_BLENDSTATE) {
        float blendFactor[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        m_DeviceContext->OMSetBlendState(m_BlendState[nBlendState].Get(), blendFactor, 0xffffffff);
    }
}

//----------------------------------------------------------------------------
//! 裏面カリングを有効か無効に切り替える。深度バイアスはなくなる
//----------------------------------------------------------------------------
void Renderer::DisableCulling(bool cullflag)
{
    D3D11_RASTERIZER_DESC rasterizerDesc{};
    rasterizerDesc.FillMode = D3D11_FILL_SOLID;                                 // 面を塗りつぶす
    rasterizerDesc.CullMode = cullflag ? D3D11_CULL_BACK : D3D11_CULL_NONE;     // true で裏向きの面を描かない、false で両面を描く
    rasterizerDesc.FrontCounterClockwise = FALSE;                               // 時計回りの面を表とする
    rasterizerDesc.DepthBias = 0;                                               // 影の描画で設定したバイアスを外す
    rasterizerDesc.SlopeScaledDepthBias = 0.0f;                                 // 影の描画で設定したバイアスを外す
    rasterizerDesc.DepthClipEnable = TRUE;                                      // 視錐台の前後の面の外側を描かない
    rasterizerDesc.ScissorEnable = FALSE;                                       // シザー矩形で切り取らない
    rasterizerDesc.MultisampleEnable = FALSE;                                   // マルチサンプリングを使わない
    rasterizerDesc.AntialiasedLineEnable = FALSE;                               // 線のアンチエイリアスを使わない

    ComPtr<ID3D11RasterizerState> pRasterizerState;
    HRESULT hr = m_Device->CreateRasterizerState(&rasterizerDesc, pRasterizerState.GetAddressOf());
    if (FAILED(hr))
        return;

    m_DeviceContext->RSSetState(pRasterizerState.Get());
}


//----------------------------------------------------------------------------
//! 塗りつぶしとワイヤーフレームを切り替える。裏面カリングは有効になる
//----------------------------------------------------------------------------
void Renderer::SetFillMode(D3D11_FILL_MODE FillMode)
{
    D3D11_RASTERIZER_DESC rasterizerDesc{};
    rasterizerDesc.FillMode = FillMode;                 // D3D11_FILL_SOLID か D3D11_FILL_WIREFRAME
    rasterizerDesc.CullMode = D3D11_CULL_BACK;          // 裏向きの面を描かない
    rasterizerDesc.DepthClipEnable = TRUE;              // 視錐台の前後の面の外側を描かない
    rasterizerDesc.MultisampleEnable = FALSE;           // マルチサンプリングを使わない

    ComPtr<ID3D11RasterizerState> rs;
    m_Device->CreateRasterizerState(&rasterizerDesc, rs.GetAddressOf());
    m_DeviceContext->RSSetState(rs.Get());
}

//----------------------------------------------------------------------------
//! 手前の面があっても描き、深度も書き込む状態にする
//----------------------------------------------------------------------------
void Renderer::SetDepthAllwaysWrite()
{
    D3D11_DEPTH_STENCIL_DESC depthStencilDesc{};
    depthStencilDesc.DepthEnable = TRUE;                                // 深度を書き込むために深度テストを有効にする
    depthStencilDesc.DepthFunc = D3D11_COMPARISON_ALWAYS;               // 深度テストは常に通る
    depthStencilDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;       // 描いた面の深度で上書きする
    depthStencilDesc.StencilEnable = FALSE;                             // ステンシルは使わない

    ComPtr<ID3D11DepthStencilState> pDepthStencilState;
    HRESULT hr = m_Device->CreateDepthStencilState(&depthStencilDesc, pDepthStencilState.GetAddressOf());
    if (SUCCEEDED(hr))
    {
        m_DeviceContext->OMSetDepthStencilState(pDepthStencilState.Get(), 0);
    }
}
