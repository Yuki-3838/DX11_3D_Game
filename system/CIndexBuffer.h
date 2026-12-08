//----------------------------------------------------------------------------
//! @file  CIndexBuffer.h
//! @brief 32ビットのインデックスバッファーを作成し、入力アセンブラーへ設定するクラス
//----------------------------------------------------------------------------
#pragma once

#include    <vector>
#include    <wrl/client.h>
#include    "dx11helper.h"
#include    "NonCopyable.h"

#include    "renderer.h"

using Microsoft::WRL::ComPtr;

//============================================================================
//! 32ビットのインデックスバッファー
//! @detail インデックスの形式は DXGI_FORMAT_R32_UINT です。Create に渡す配列の要素型 unsigned int と一致させています。
//============================================================================
class CIndexBuffer : NonCopyable {

    ComPtr<ID3D11Buffer> m_IndexBuffer;    //!< Create を呼ぶ前は空

public:
    //  インデックスの配列からバッファーを作成する。作成の失敗は Debug ビルドの assert で検出する
    //! @param [in] indices 頂点バッファー内の頂点の番号の配列
    void Create(const std::vector<unsigned int>& indices) {

        ID3D11Device* device = nullptr;

        device = Renderer::GetDevice();

        assert(device);

        bool sts = CreateIndexBuffer(
            device,
            (unsigned int)(indices.size()),
            (void*)indices.data(),
            &m_IndexBuffer);

        assert(sts == true);
    }

    //  描画の前に、このバッファーを入力アセンブラーへ設定する
    void SetGPU() {
        ID3D11DeviceContext* devicecontext = nullptr;
        devicecontext = Renderer::GetDeviceContext();

        devicecontext->IASetIndexBuffer(m_IndexBuffer.Get(), DXGI_FORMAT_R32_UINT, 0);

    }
};
