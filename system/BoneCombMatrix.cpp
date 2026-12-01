//----------------------------------------------------------------------------
//! @file  BoneCombMatrix.cpp
//! @brief ボーンコンビネーション行列の定数バッファーの作成、書き込み、頂点シェーダーへの設定
//----------------------------------------------------------------------------
#pragma once

#include    "BoneCombMatrix.h"
#include    "dx11helper.h"

//----------------------------------------------------------------------------
//! 定数バッファーを作成し、ConstantBufferMemory の現在の値を書き込む
//----------------------------------------------------------------------------
bool BoneCombMatrix::Create() {

    ID3D11Device* dev;
    dev = Renderer::GetDevice();

    bool sts = CreateConstantBufferWrite(
        dev,
        sizeof(CBBoneCombMatrix),
        ConstantBuffer.GetAddressOf());
    if (!sts) {
        MessageBox(NULL, L"CreateBuffer(constant buffer BoneMatrices) error", L"Error", MB_OK);
        return false;
    }

    Update();

    return true;
}

//----------------------------------------------------------------------------
//! ConstantBufferMemory の値を定数バッファーへ書き込む。行列を書き換えたあと、描画の前に呼ぶ
//----------------------------------------------------------------------------
void BoneCombMatrix::Update()
{
    ID3D11DeviceContext* devcontext;
    devcontext = Renderer::GetDeviceContext();

    // 前の内容を破棄する指定 (D3D11_MAP_WRITE_DISCARD) で Map し、前のフレームの描画で使用中の内容の完了を待たずに全体を書き直す
    D3D11_MAPPED_SUBRESOURCE msr;

    HRESULT hr = devcontext->Map(
        ConstantBuffer.Get(),
        0,
        D3D11_MAP_WRITE_DISCARD, 0, &msr);

    if (SUCCEEDED(hr)) 
    {
        memcpy(msr.pData, &ConstantBufferMemory, sizeof(CBBoneCombMatrix));
        Renderer::GetDeviceContext()->Unmap(ConstantBuffer.Get(), 0);
    }
}

//----------------------------------------------------------------------------
//! 定数バッファーを頂点シェーダーのスロット b5 へ設定する
//----------------------------------------------------------------------------
void BoneCombMatrix::SetGPU() {

    ID3D11DeviceContext* devcontext;
    devcontext = Renderer::GetDeviceContext();

    // スロット番号 5 は、HLSL 側の cbuffer BoneMatrixBuffer の register(b5) と一致させる
    devcontext->VSSetConstantBuffers(5, 1, ConstantBuffer.GetAddressOf());
}
