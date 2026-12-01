//----------------------------------------------------------------------------
//! @file  CShader.cpp
//! @brief シェーダーと頂点レイアウトの組の作成と、描画パイプラインへの設定
//----------------------------------------------------------------------------
#include    "CShader.h"
#include    "dx11helper.h"
#include    "renderer.h"

//----------------------------------------------------------------------------
//! HLSL のソースファイルをコンパイルして、各シェーダーと頂点レイアウトを作成する
//----------------------------------------------------------------------------
void CShader::Create(std::string vs, std::string ps, std::string gs)
{

    // 頂点の構造体 VERTEX_3D のメンバーの並びと一致させる。スキンメッシュ用の BONEINDEX と BONEWEIGHT も含め、全シェーダーで同じレイアウトを使う
    D3D11_INPUT_ELEMENT_DESC layout[] =
    {
        { "POSITION",   0, DXGI_FORMAT_R32G32B32_FLOAT,     0, D3D11_APPEND_ALIGNED_ELEMENT, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "NORMAL",     0, DXGI_FORMAT_R32G32B32_FLOAT,     0, D3D11_APPEND_ALIGNED_ELEMENT, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "COLOR",      0, DXGI_FORMAT_R32G32B32A32_FLOAT,  0, D3D11_APPEND_ALIGNED_ELEMENT, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD",   0, DXGI_FORMAT_R32G32_FLOAT,        0, D3D11_APPEND_ALIGNED_ELEMENT, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "BONEINDEX",  0, DXGI_FORMAT_R32G32B32A32_SINT,   0, D3D11_APPEND_ALIGNED_ELEMENT, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "BONEWEIGHT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT,  0, D3D11_APPEND_ALIGNED_ELEMENT, D3D11_INPUT_PER_VERTEX_DATA, 0 }
    };

    unsigned int numElements = ARRAYSIZE(layout);

    ID3D11Device* device;
    device = Renderer::GetDevice();

    // 頂点レイアウトは頂点シェーダーの入力の宣言と照合して作成されるため、頂点シェーダーのコンパイル結果と同時に作成する
    bool sts = CreateVertexShader(device,
            vs.c_str(),
            "main",
            "vs_5_0",
            layout,
            numElements,
            &m_pVertexShader,
            &m_pVertexLayout);
    if (!sts) {
        MessageBox(nullptr, L"CreateVertexShader error", L"error", MB_OK);
        return;
    }

    sts = CreatePixelShader(
        device,
        ps.c_str(),
        "main",
        "ps_5_0",
        &m_pPixelShader);
    if (!sts) {
        MessageBox(nullptr, L"CreatePixelShader error", L"error", MB_OK);
        return;
    }

    if (gs != "") {
        sts = CreateGeometryShader(
            device,
            gs.c_str(),
            "main",
            "gs_5_0",
            &m_pGeometryShader);
        if (!sts) {
            MessageBox(nullptr, L"CreateGeometryShader error", L"error", MB_OK);
            return;
        }
    }

    return;
}

//----------------------------------------------------------------------------
//! 作成したシェーダーと頂点レイアウトを描画パイプラインへ設定する
//----------------------------------------------------------------------------
void CShader::SetGPU() {

    ID3D11DeviceContext* devicecontext;

    devicecontext = Renderer::GetDeviceContext();

    devicecontext->VSSetShader(m_pVertexShader.Get(), nullptr, 0);
    devicecontext->PSSetShader(m_pPixelShader.Get(), nullptr, 0);
    // ジオメトリシェーダーを作成していない場合も nullptr を設定し、前の描画で設定されたジオメトリシェーダーを外す
    devicecontext->GSSetShader(m_pGeometryShader.Get(), nullptr, 0);
    devicecontext->IASetInputLayout(m_pVertexLayout.Get());
}

