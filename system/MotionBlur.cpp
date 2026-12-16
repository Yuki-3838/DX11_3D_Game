//----------------------------------------------------------------------------
//! @file   MotionBlur.cpp
//! @brief  キャラクターだけに掛けるモーションブラーのクラス
//! @detail 速度バッファの最大値をタイルごとと周囲のタイルごとに求め、その方向に沿って画面の色を平均します。
//!         ブラーの長さの上限は、周囲のタイルまでで探せるタイル2枚分です。
//----------------------------------------------------------------------------
#include "MotionBlur.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include "../Application.h"
#include "dx11helper.h"

namespace
{
    //============================================================================
    //! @name シェーダーとの取り決め
    //============================================================================
    //!@{

    //! 全画面の頂点シェーダーと、タイル・ブラーのピクセルシェーダーを書いたファイル
    constexpr const char* POST_SHADER_FILE = "shader/motionBlurPost.hlsl";

    constexpr UINT VELOCITY_SRV_SLOT = 2;          //!< 速度バッファの t スロット。t0 はマテリアル、t1 は影で使う
    constexpr UINT TILE_SRV_SLOT = 3;              //!< タイルの最大の速度の t スロット
    constexpr UINT SCENE_SRV_SLOT = 4;             //!< ブラーを掛ける前の画面の t スロット
    constexpr UINT LINEAR_SAMPLER_SLOT = 2;        //!< 線形補間のサンプラーの s スロット。s0 はマテリアル、s1 は影で使う
    constexpr UINT PREVIOUS_BONE_CB_SLOT = 9;      //!< 前のフレームのボーン行列の b スロット
    constexpr UINT PARAMS_CB_SLOT = 10;            //!< MotionBlurParams の b スロット

    //!@}
    //============================================================================
    //! @name 速度の計算の定数
    //============================================================================
    //!@{

    //! 背景の深度。動いているものより必ず奥になる値として、カメラの描画距離と同じ値にする
    constexpr float BACKGROUND_DEPTH = 10000.0f;

    //! カメラの追従として打ち消す1フレームの移動の上限 (ワールド座標の単位)
    //! これを超える移動は、演出の後に追従点を取り直したときの飛びで、カメラが実際に動いた量ではない
    constexpr float MAX_FOLLOW_STEP = 12.0f;

    //! 1フレームでクリップ空間の距離 0.5 (画面の4分の1) 以上動いた場合は瞬間移動として扱い、ブラーを掛けない
    //! 実際に動いたわけではない移動で、画面の端まで伸びる筋を出さないため
    constexpr float TELEPORT_CLIP_DISTANCE = 0.5f;

    //!@}

    //--------------------------------------------------------------
    //! ブラーの定数バッファの値
    //! @detail shader/motionBlurCommon.hlsli の cbuffer MotionBlurParams (b10) と同じ並びにしてください。
    //--------------------------------------------------------------
    struct MotionBlurParams
    {
        Matrix4x4 PreviousWorld;    //!< 前のフレームのワールド行列。カメラの追従の移動分は打ち消し済みで、転置して渡す
        float ViewportWidth;        //!< 画面の幅 (ピクセル)
        float ViewportHeight;       //!< 画面の高さ (ピクセル)
        float BlurStrength;         //!< 1フレームの移動量のうち、ブラーの片側の長さにする割合
        float MaxBlurRadius;        //!< ブラーの片側の長さの上限 (ピクセル)
        int TileSize;               //!< タイル1辺の長さ (ピクセル)
        int DebugView;              //!< 0 以外で、ブラーの代わりに速度を色で表示する
        int Padding[2];             //!< 定数バッファの大きさを 16 バイトの倍数にする埋め合わせ。シェーダー側の ParamsPadding に対応
    };

    //----------------------------------------------------------------------------
    //! 描画先とシェーダーからの読み出しの両方に使うテクスチャを作る
    //! @param  [in]  width  幅 (テクセル)
    //! @param  [in]  height 高さ (テクセル)
    //! @param  [in]  format テクスチャの形式
    //! @param  [out] outRTV 作ったテクスチャのレンダーターゲットビュー
    //! @param  [out] outSRV 作ったテクスチャのシェーダーリソースビュー
    //! @retval true         作成できた
    //! @retval false        作成に失敗した
    //----------------------------------------------------------------------------
    bool CreateColorTarget(
        UINT width,
        UINT height,
        DXGI_FORMAT format,
        ComPtr<ID3D11RenderTargetView>& outRTV,
        ComPtr<ID3D11ShaderResourceView>& outSRV)
    {
        ID3D11Device* device = Renderer::GetDevice();
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = width;
        desc.Height = height;
        desc.MipLevels = 1;                  // 全画面の処理で等倍に読み出すだけのため、縮小版は作らない
        desc.ArraySize = 1;
        desc.Format = format;
        desc.SampleDesc.Count = 1;           // マルチサンプリングを使わない
        desc.Usage = D3D11_USAGE_DEFAULT;    // GPU だけで読み書きする
        desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        ComPtr<ID3D11Texture2D> texture;
        return SUCCEEDED(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf())) &&
            SUCCEEDED(device->CreateRenderTargetView(texture.Get(), nullptr, outRTV.GetAddressOf())) &&
            SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, outSRV.GetAddressOf()));
    }

    //----------------------------------------------------------------------------
    //! 左上を原点とし、深度の範囲を 0〜1 とするビューポートを設定する
    //! @param [in] width  幅 (ピクセル)
    //! @param [in] height 高さ (ピクセル)
    //----------------------------------------------------------------------------
    void SetViewport(UINT width, UINT height)
    {
        D3D11_VIEWPORT viewport{};
        viewport.Width = static_cast<float>(width);
        viewport.Height = static_cast<float>(height);
        viewport.MaxDepth = 1.0f;
        Renderer::GetDeviceContext()->RSSetViewports(1, &viewport);
    }

    //----------------------------------------------------------------------------
    //! CPU から書き込める定数バッファの内容を、前の内容を破棄して書き直す
    //! @param [in] buffer D3D11_USAGE_DYNAMIC で作った定数バッファ
    //! @param [in] data   書き込む値
    //! @param [in] size   書き込む大きさ (バイト)。buffer の大きさ以下にする
    //----------------------------------------------------------------------------
    void UploadBuffer(ID3D11Buffer* buffer, const void* data, size_t size)
    {
        ID3D11DeviceContext* context = Renderer::GetDeviceContext();
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (SUCCEEDED(context->Map(buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)))
        {
            std::memcpy(mapped.pData, data, size);
            context->Unmap(buffer, 0);
        }
    }
}    // namespace

//----------------------------------------------------------------------------
//! シェーダーと描画先のテクスチャを作る
//----------------------------------------------------------------------------
bool MotionBlur::Init()
{
    m_ready = false;
    ID3D11Device* device = Renderer::GetDevice();
    m_width = Application::GetWidth();
    m_height = Application::GetHeight();
    // ブラーの上限はタイル2枚分のため、タイルの大きさを画面の高さに比例させ、解像度が変わっても画面に対するぼけの長さを揃える
    m_tileSize = std::max(8u, m_height / 45u);
    m_tileColumns = (m_width + m_tileSize - 1) / m_tileSize;
    m_tileRows = (m_height + m_tileSize - 1) / m_tileSize;

    m_velocitySkinShader.Create(
        "shader/motionBlurVelocitySkinVS.hlsl",
        "shader/motionBlurVelocityPS.hlsl");
    m_velocityRigidShader.Create(
        "shader/motionBlurVelocityVS.hlsl",
        "shader/motionBlurVelocityPS.hlsl");

    // 全画面の頂点シェーダーは頂点の入力を持たないため、入力レイアウトも一緒に作る CreateVertexShader は使えない
    ComPtr<ID3DBlob> fullscreenCode;
    if (FAILED(CompileShaderFromFile(POST_SHADER_FILE, "VSFullscreen", "vs_5_0", fullscreenCode.GetAddressOf())) ||
        FAILED(device->CreateVertexShader(
            fullscreenCode->GetBufferPointer(),
            fullscreenCode->GetBufferSize(),
            nullptr,
            m_fullscreenVS.GetAddressOf())))
    {
        return false;
    }
    if (!CreatePixelShader(device, POST_SHADER_FILE, "PSTileMax", "ps_5_0", m_tileMaxPS.GetAddressOf()) ||
        !CreatePixelShader(device, POST_SHADER_FILE, "PSNeighborMax", "ps_5_0", m_neighborMaxPS.GetAddressOf()) ||
        !CreatePixelShader(device, POST_SHADER_FILE, "PSReconstruct", "ps_5_0", m_reconstructPS.GetAddressOf()))
    {
        return false;
    }

    if (!CreateColorTarget(m_width, m_height, DXGI_FORMAT_R16G16B16A16_FLOAT, m_velocityRTV, m_velocitySRV) ||
        !CreateColorTarget(m_tileColumns, m_tileRows, DXGI_FORMAT_R16G16_FLOAT, m_tileMaxRTV, m_tileMaxSRV) ||
        !CreateColorTarget(m_tileColumns, m_tileRows, DXGI_FORMAT_R16G16_FLOAT, m_neighborMaxRTV, m_neighborMaxSRV))
    {
        return false;
    }

    // 画面の複製は CopyResource で作るため、形式と大きさをバックバッファと同じにする
    D3D11_TEXTURE2D_DESC sceneDesc{};
    {
        ComPtr<ID3D11Texture2D> backBuffer;
        if (FAILED(Renderer::GetSwapChain()->GetBuffer(
                0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(backBuffer.GetAddressOf()))))
        {
            return false;
        }
        backBuffer->GetDesc(&sceneDesc);
    }
    sceneDesc.Usage = D3D11_USAGE_DEFAULT;               // GPU だけで読み書きする
    sceneDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;    // 描画先にはせず、シェーダーから読み出すだけ
    sceneDesc.CPUAccessFlags = 0;                        // CPU からは読み書きしない
    sceneDesc.MiscFlags = 0;                             // バックバッファの設定を引き継がない
    if (FAILED(device->CreateTexture2D(&sceneDesc, nullptr, m_sceneTexture.GetAddressOf())) ||
        FAILED(device->CreateShaderResourceView(m_sceneTexture.Get(), nullptr, m_sceneSRV.GetAddressOf())))
    {
        return false;
    }

    if (!CreateConstantBufferWrite(device, sizeof(MotionBlurParams), m_paramsBuffer.GetAddressOf()))
        return false;

    D3D11_SAMPLER_DESC samplerDesc{};
    samplerDesc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;     // ブラーの途中の位置の色を、隣の画素と線形補間して読み出す
    samplerDesc.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;       // 画面の外は端の画素の色を使い、反対側の色を混ぜない
    samplerDesc.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;       // 画面の外は端の画素の色を使い、反対側の色を混ぜない
    samplerDesc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;       // 2D テクスチャでは使われないが、U と V に揃える
    samplerDesc.MaxLOD = D3D11_FLOAT32_MAX;                   // ミップレベルの上限を設けない
    if (FAILED(device->CreateSamplerState(&samplerDesc, m_linearSampler.GetAddressOf())))
        return false;

    // 本描画の深度で隠れた部分を除き、見えている面にだけ速度を書き込む。本描画の深度は書き換えない
    D3D11_DEPTH_STENCIL_DESC depthDesc{};
    depthDesc.DepthEnable = TRUE;
    depthDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    depthDesc.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;        // 本描画と同じ深度の面も通す
    if (FAILED(device->CreateDepthStencilState(&depthDesc, m_velocityDepthState.GetAddressOf())))
        return false;

    // 本描画と同じ面を描画するため、深度はほぼ同じ値になる。丸め誤差で深度テストに落ちて穴があかないように、少しだけ手前へずらす
    D3D11_RASTERIZER_DESC rasterizerDesc{};
    rasterizerDesc.FillMode = D3D11_FILL_SOLID;
    rasterizerDesc.CullMode = D3D11_CULL_BACK;                // 既定の本描画と同じく裏面を描画しない
    rasterizerDesc.DepthClipEnable = TRUE;
    rasterizerDesc.DepthBias = -200;                          // 負の値で手前へずらす。単位は深度バッファの形式に応じた最小の刻み
    if (FAILED(device->CreateRasterizerState(&rasterizerDesc, m_velocityRasterizer.GetAddressOf())))
        return false;

    // 両面を描画するメッシュ用。裏面の速度が書き込まれないと、裏から見える膜だけブラーが掛からない
    rasterizerDesc.CullMode = D3D11_CULL_NONE;
    if (FAILED(device->CreateRasterizerState(&rasterizerDesc, m_velocityDoubleSidedRasterizer.GetAddressOf())))
        return false;

    // 全画面の三角形も面の向きによらず描画し、深度はずらさない
    rasterizerDesc.DepthBias = 0;
    if (FAILED(device->CreateRasterizerState(&rasterizerDesc, m_fullscreenRasterizer.GetAddressOf())))
        return false;

    m_ready = true;
    return true;
}

//----------------------------------------------------------------------------
//! 前のフレームの記録を破棄する。場面が切り替わった直後のように、前のフレームと比べられない場合に呼び出す
//----------------------------------------------------------------------------
void MotionBlur::ResetHistory()
{
    for (auto& track : m_tracks)
        track->valid = false;
    m_anchorValid = false;
}

//----------------------------------------------------------------------------
//! 番号に対応する記録を返す。初めての番号の場合は記録を作る
//----------------------------------------------------------------------------
MotionBlur::Track& MotionBlur::GetTrack(int trackId)
{
    const size_t index = static_cast<size_t>(trackId);
    if (index >= m_tracks.size())
        m_tracks.resize(index + 1);
    if (!m_tracks[index])
        m_tracks[index] = std::make_unique<Track>();
    return *m_tracks[index];
}

//----------------------------------------------------------------------------
//! ブラーの定数バッファの値を書き込む
//----------------------------------------------------------------------------
void MotionBlur::UploadParams(const Matrix4x4& previousWorld, float maxRadiusPixels)
{
    MotionBlurParams params{};
    // このプロジェクトの他の行列と同じく、シェーダーへは転置して渡す
    params.PreviousWorld = previousWorld.Transpose();
    params.ViewportWidth = static_cast<float>(m_width);
    params.ViewportHeight = static_cast<float>(m_height);
    params.BlurStrength = m_strength;
    params.MaxBlurRadius = std::min(maxRadiusPixels, GetMaxRadiusPixels());    // 周囲のタイルまでで探せる範囲を超えないようにする
    params.TileSize = static_cast<int>(m_tileSize);
    params.DebugView = m_debugView ? 1 : 0;
    UploadBuffer(m_paramsBuffer.Get(), &params, sizeof(params));
}

//----------------------------------------------------------------------------
//! 速度バッファを描画先にし、今の描画の状態を Apply で戻すために保存する
//----------------------------------------------------------------------------
void MotionBlur::BeginVelocityPass(
    const Matrix4x4& view,
    const Matrix4x4& projection,
    const Vector3& followAnchor)
{
    if (!m_ready)
        return;
    ID3D11DeviceContext* context = Renderer::GetDeviceContext();

    m_viewProjection = view * projection;
    m_followStep = m_anchorValid ? followAnchor - m_previousAnchor : Vector3(0.0f, 0.0f, 0.0f);
    if (m_followStep.Length() > MAX_FOLLOW_STEP)
        m_followStep = Vector3(0.0f, 0.0f, 0.0f);
    m_previousAnchor = followAnchor;
    m_anchorValid = true;

    context->VSGetShader(m_savedVS.ReleaseAndGetAddressOf(), nullptr, nullptr);
    context->PSGetShader(m_savedPS.ReleaseAndGetAddressOf(), nullptr, nullptr);
    context->GSGetShader(m_savedGS.ReleaseAndGetAddressOf(), nullptr, nullptr);
    context->IAGetInputLayout(m_savedLayout.ReleaseAndGetAddressOf());
    context->RSGetState(m_savedRasterizer.ReleaseAndGetAddressOf());
    context->OMGetBlendState(m_savedBlendState.ReleaseAndGetAddressOf(), m_savedBlendFactor, &m_savedBlendMask);

    // キャラクターを描画しない画素は、速度 0 で背景の深度にあるものとして扱う
    const float clearValue[4] = { 0.0f, 0.0f, BACKGROUND_DEPTH, 0.0f };
    context->ClearRenderTargetView(m_velocityRTV.Get(), clearValue);
    context->OMSetRenderTargets(1, m_velocityRTV.GetAddressOf(), Renderer::GetMainDepthStencilView());
    SetViewport(m_width, m_height);
    context->OMSetDepthStencilState(m_velocityDepthState.Get(), 0);
    context->RSSetState(m_velocityRasterizer.Get());
    Renderer::SetBlendState(BS_NONE);

    context->VSSetConstantBuffers(PARAMS_CB_SLOT, 1, m_paramsBuffer.GetAddressOf());
    context->PSSetConstantBuffers(PARAMS_CB_SLOT, 1, m_paramsBuffer.GetAddressOf());
    // キャラクターを1つも描画しなかった場合でも、Apply で読み出す値が入っているようにする
    UploadParams(Matrix4x4::Identity, GetMaxRadiusPixels());
    m_passActive = true;
}

//----------------------------------------------------------------------------
//! 今のフレームの速度の計算に使う前のフレームのワールド行列を求める。カメラの追従の移動分は打ち消す
//----------------------------------------------------------------------------
bool MotionBlur::ResolvePreviousWorld(
    const Track& track,
    const Matrix4x4& world,
    Matrix4x4& outPrevious) const
{
    if (!track.valid)
        return false;
    outPrevious = track.previousWorld * Matrix4x4::CreateTranslation(m_followStep);

    // 原点の画面上の移動量で瞬間移動を判定する。カメラの近くや後ろ (w が 0.01 以下) では判定できないため、比べられるものとして扱う
    const Vector4 current = Vector4::Transform(
        Vector4(world._41, world._42, world._43, 1.0f), m_viewProjection);
    const Vector4 previous = Vector4::Transform(
        Vector4(outPrevious._41, outPrevious._42, outPrevious._43, 1.0f), m_viewProjection);
    if (current.w <= 0.01f || previous.w <= 0.01f)
        return true;
    const Vector2 moved(
        current.x / current.w - previous.x / previous.w,
        current.y / current.w - previous.y / previous.w);
    return moved.Length() < TELEPORT_CLIP_DISTANCE;
}

//----------------------------------------------------------------------------
//! ボーンで変形するメッシュを速度バッファへ描画する
//----------------------------------------------------------------------------
void MotionBlur::DrawSkinned(
    int trackId,
    const Matrix4x4& world,
    BoneCombMatrix& bones,
    bool doubleSided,
    const std::function<void()>& drawGeometry)
{
    if (!m_passActive)
        return;
    ID3D11DeviceContext* context = Renderer::GetDeviceContext();
    Track& track = GetTrack(trackId);
    if (!track.previousBones)
    {
        track.previousBones = std::make_unique<CBBoneCombMatrix>();
        if (!CreateConstantBufferWrite(
                Renderer::GetDevice(), sizeof(CBBoneCombMatrix), track.previousBoneBuffer.GetAddressOf()))
        {
            return;
        }
    }

    // 前のフレームと比べられない場合は、前のフレームを今と同じ値にする。移動量が 0 になり、そのフレームにはブラーが掛からない
    Matrix4x4 previousWorld = world;
    const bool hasHistory = ResolvePreviousWorld(track, world, previousWorld);
    if (!hasHistory)
        previousWorld = world;
    UploadParams(previousWorld, GetMaxRadiusPixels());
    UploadBuffer(
        track.previousBoneBuffer.Get(),
        hasHistory ? track.previousBones.get() : &bones.ConstantBufferMemory,
        sizeof(CBBoneCombMatrix));

    Matrix4x4 currentWorld = world;
    Renderer::SetWorldMatrix(&currentWorld);
    m_velocitySkinShader.SetGPU();
    bones.SetGPU();
    context->VSSetConstantBuffers(PREVIOUS_BONE_CB_SLOT, 1, track.previousBoneBuffer.GetAddressOf());
    if (doubleSided)
        context->RSSetState(m_velocityDoubleSidedRasterizer.Get());
    drawGeometry();
    // 続けて描画するメッシュのために、裏面を描画しない設定へ戻す
    if (doubleSided)
        context->RSSetState(m_velocityRasterizer.Get());

    // 次のフレームで前のフレームの値として使う
    *track.previousBones = bones.ConstantBufferMemory;
    track.previousWorld = world;
    track.valid = true;
}

//----------------------------------------------------------------------------
//! ボーンを持たないもの (手に持つ剣など) を速度バッファへ描画する
//----------------------------------------------------------------------------
void MotionBlur::DrawRigid(
    int trackId,
    const Matrix4x4& world,
    float maxRadiusPixels,
    const std::function<void()>& drawGeometry)
{
    if (!m_passActive)
        return;
    Track& track = GetTrack(trackId);
    // 前のフレームと比べられない場合は、前のフレームを今と同じ値にしてブラーを掛けない
    Matrix4x4 previousWorld = world;
    if (!ResolvePreviousWorld(track, world, previousWorld))
        previousWorld = world;
    UploadParams(previousWorld, maxRadiusPixels);

    Matrix4x4 currentWorld = world;
    Renderer::SetWorldMatrix(&currentWorld);
    m_velocityRigidShader.SetGPU();
    drawGeometry();

    track.previousWorld = world;
    track.valid = true;
}

//----------------------------------------------------------------------------
//! 速度バッファをもとに今の画面へブラーを掛け、BeginVelocityPass で保存した描画の状態へ戻す
//----------------------------------------------------------------------------
void MotionBlur::Apply()
{
    if (!m_passActive)
        return;
    m_passActive = false;
    ID3D11DeviceContext* context = Renderer::GetDeviceContext();
    ID3D11RenderTargetView* nullTarget = nullptr;
    ID3D11ShaderResourceView* nullViews[3] = { nullptr, nullptr, nullptr };    // t2〜t4 の3つを外すための空のビュー

    // 速度バッファを読み出す前に描画先から外す。全画面の三角形の頂点は頂点番号から作るため、頂点バッファと入力レイアウトは使わない
    context->OMSetRenderTargets(1, &nullTarget, nullptr);
    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(m_fullscreenVS.Get(), nullptr, 0);
    context->GSSetShader(nullptr, nullptr, 0);
    context->RSSetState(m_fullscreenRasterizer.Get());
    Renderer::SetDepthEnable(false);

    // 画素ごとにブラーの方向を探す範囲を限るため、タイルごとの最大の速度を求める
    SetViewport(m_tileColumns, m_tileRows);
    context->OMSetRenderTargets(1, m_tileMaxRTV.GetAddressOf(), nullptr);
    context->PSSetShader(m_tileMaxPS.Get(), nullptr, 0);
    context->PSSetShaderResources(VELOCITY_SRV_SLOT, 1, m_velocitySRV.GetAddressOf());
    context->Draw(3, 0);

    // 隣のタイルから伸びてくるブラーも拾うため、周囲のタイルも含めた最大の速度を求める
    context->OMSetRenderTargets(1, m_neighborMaxRTV.GetAddressOf(), nullptr);
    context->PSSetShader(m_neighborMaxPS.Get(), nullptr, 0);
    context->PSSetShaderResources(TILE_SRV_SLOT, 1, m_tileMaxSRV.GetAddressOf());
    context->Draw(3, 0);
    context->OMSetRenderTargets(1, &nullTarget, nullptr);

    // バックバッファは読み出しと書き込みを同時にできないため、今の画面を複製してから、ブラーを掛けた色で上書きする
    ComPtr<ID3D11Texture2D> backBuffer;
    if (SUCCEEDED(Renderer::GetSwapChain()->GetBuffer(
            0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(backBuffer.GetAddressOf()))))
    {
        context->CopyResource(m_sceneTexture.Get(), backBuffer.Get());

        ID3D11RenderTargetView* mainTarget = Renderer::GetMainRenderTargetView();
        SetViewport(m_width, m_height);
        context->OMSetRenderTargets(1, &mainTarget, nullptr);
        context->PSSetShader(m_reconstructPS.Get(), nullptr, 0);
        context->PSSetShaderResources(TILE_SRV_SLOT, 1, m_neighborMaxSRV.GetAddressOf());
        context->PSSetShaderResources(SCENE_SRV_SLOT, 1, m_sceneSRV.GetAddressOf());
        context->PSSetSamplers(LINEAR_SAMPLER_SLOT, 1, m_linearSampler.GetAddressOf());
        context->Draw(3, 0);
    }

    // テクスチャをシェーダーから外しておかないと、次のフレームで描画先として使えない
    context->PSSetShaderResources(VELOCITY_SRV_SLOT, 3, nullViews);
    Renderer::RestoreMainRenderTarget();
    Renderer::SetDepthEnable(true);
    context->RSSetState(m_savedRasterizer.Get());
    context->OMSetBlendState(m_savedBlendState.Get(), m_savedBlendFactor, m_savedBlendMask);
    context->VSSetShader(m_savedVS.Get(), nullptr, 0);
    context->PSSetShader(m_savedPS.Get(), nullptr, 0);
    context->GSSetShader(m_savedGS.Get(), nullptr, 0);
    context->IASetInputLayout(m_savedLayout.Get());
}
