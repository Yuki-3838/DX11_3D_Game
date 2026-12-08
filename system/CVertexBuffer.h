//----------------------------------------------------------------------------
//! @file  CVertexBuffer.h
//! @brief 頂点の型 T の列を、CPU から書き換えられる頂点バッファとして保持するクラス
//----------------------------------------------------------------------------
#pragma once
#include    <vector>
#include    <wrl/client.h>
#include    "dx11helper.h"
#include    "renderer.h"
#include    "NonCopyable.h"


using Microsoft::WRL::ComPtr;

//============================================================================
//! 頂点の型 T の列を、CPU から書き換えられる頂点バッファとして保持するクラス
//! @detail バッファは D3D11_USAGE_DYNAMIC で作り、Modify で毎回全体を書き直します。
//!         容量は Create に渡した頂点の数で固定され、後から広げることはできません。
//============================================================================
template <typename T>
class CVertexBuffer : NonCopyable{

    //! Create で作る頂点バッファ。Create を呼ぶまでは空
    ComPtr<ID3D11Buffer> m_VertexBuffer;

public:
    //--------------------------------------------------------------
    //! @name 初期化
    //--------------------------------------------------------------
    //!@{

    //  頂点の列を初期値として頂点バッファを作る
    //! @param [in] vertices 初期値の頂点の列。要素数がバッファの容量になる
    void Create(const std::vector<T>& vertices) {

        ID3D11Device* device = nullptr;
        device = Renderer::GetDevice();
        assert(device);

        // Modify で Map して書き換えるため、CPU から書き込める動的な頂点バッファとして作る
        bool sts = CreateVertexBufferWrite(
            device,
            sizeof(T),
            (unsigned int)vertices.size(),
            (void*)vertices.data(),
            &m_VertexBuffer);

        assert(sts == true);
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 描画での利用
    //--------------------------------------------------------------
    //!@{

    //  入力アセンブラの頂点バッファのスロット 0 へ、この頂点バッファを設定する
    void SetGPU() {

        ID3D11DeviceContext* devicecontext = nullptr;
        devicecontext = Renderer::GetDeviceContext();

        unsigned int stride = sizeof(T);
        unsigned  offset = 0;
        devicecontext->IASetVertexBuffers(0, 1, m_VertexBuffer.GetAddressOf(), &stride, &offset);

    }

    //  頂点バッファの内容を、渡した頂点の列で先頭から書き直す
    //! @param [in] vertices 書き込む頂点の列。要素数は Create に渡した数以下にする
    void Modify(const std::vector<T>& vertices)
    {
        // D3D11_MAP_WRITE_DISCARD で前の内容を捨てるため、書き込まなかった範囲の頂点は不定になる
        // 要素数の検査はしないため、Create のときより多い頂点を渡すとバッファの外へ書き込む
        D3D11_MAPPED_SUBRESOURCE msr;
        HRESULT hr = Renderer::GetDeviceContext()->Map(
            m_VertexBuffer.Get(),
            0,
            D3D11_MAP_WRITE_DISCARD, 0, &msr);

        if (SUCCEEDED(hr)) {
            memcpy(msr.pData, vertices.data(), vertices.size() * sizeof(T));
            Renderer::GetDeviceContext()->Unmap(m_VertexBuffer.Get(), 0);
        }
    }

    //!@}
};
