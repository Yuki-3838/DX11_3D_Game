//----------------------------------------------------------------------------
//! @file   CMaterial.h
//! @brief  マテリアルの値を定数バッファーへ書き込み、b3 のスロットへ設定するクラス
//----------------------------------------------------------------------------
#pragma once

#include    <Windows.h>
#include    <d3d11.h>
#include    <wrl/client.h>

#include    "dx11helper.h"
#include    "renderer.h"
#include    "NonCopyable.h"

//============================================================================
//! マテリアルの値を定数バッファーへ書き込み、b3 のスロットへ設定するクラス
//! @detail 定数バッファーは頂点ステージとピクセルステージの両方の b3 へ設定します。
//!         シェーダー側の受け取り先は common.hlsl の MaterialBuffer です。
//!         Set で始まる関数は手元の値だけを書き換えるため、描画へ反映するには Update を呼びます。
//============================================================================
class CMaterial : NonCopyable {

    //--------------------------------------------------------------
    //! @name 定数バッファー
    //--------------------------------------------------------------
    //!@{

    //--------------------------------------------------------------
    //! 定数バッファーへ書き込む内容。common.hlsl の MaterialBuffer と同じ並び
    //--------------------------------------------------------------
    struct ConstantBufferMaterial {
        MATERIAL    Material;
    };

    MATERIAL    m_Material{};    //!< Update で定数バッファーへ書き込む値

    //! b3 へ設定する定数バッファー。Create を呼ぶ前は空
    Microsoft::WRL::ComPtr<ID3D11Buffer> m_pConstantBufferMaterial;

    //!@}
    //--------------------------------------------------------------
    //! @name 初期化
    //--------------------------------------------------------------
    //!@{

public:
    //  定数バッファーを作らずに生成する。使う前に Create を呼ぶ
    CMaterial() {}

    //  定数バッファーを作り、指定のマテリアルの値を書き込む
    //! @param [in] mtrl 書き込むマテリアルの値
    CMaterial(MATERIAL mtrl) {
        Create(mtrl);
    }

    //  定数バッファーは ComPtr のデストラクターで解放される
    ~CMaterial() {
        Uninit();
    }

    //  定数バッファーを作り、指定のマテリアルの値を書き込んで b3 へ設定する
    //! @param  [in] mtrl 書き込むマテリアルの値
    //! @retval true  作成に成功
    //! @retval false 定数バッファーの作成に失敗。メッセージボックスで通知済み
    bool Create(MATERIAL mtrl) {

        ID3D11Device* dev;
        dev = Renderer::GetDevice();

        bool sts = CreateConstantBuffer(
            dev,
            sizeof(ConstantBufferMaterial),
            m_pConstantBufferMaterial.GetAddressOf());
        if (!sts) {
            MessageBox(NULL, L"CreateBuffer(constant buffer Material) error", L"Error", MB_OK);
            return false;
        }

        // Dummy は定数バッファーの16バイト境界に合わせるための領域で、値を持たないため写さない
        m_Material.Ambient = mtrl.Ambient;
        m_Material.Diffuse = mtrl.Diffuse;
        m_Material.Specular = mtrl.Specular;
        m_Material.Emission = mtrl.Emission;
        m_Material.Shiness = mtrl.Shiness;
        m_Material.TextureEnable = mtrl.TextureEnable;

        Update();

        return true;
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 定数バッファーへの反映
    //--------------------------------------------------------------
    //!@{

    //  手元のマテリアルの値を定数バッファーへ書き込み、b3 へ設定する
    void Update() {
        ConstantBufferMaterial      cb{};

        cb.Material = m_Material;

        ID3D11DeviceContext* devcontext;
        devcontext = Renderer::GetDeviceContext();

        devcontext->UpdateSubresource(
            m_pConstantBufferMaterial.Get(),
            0,
            nullptr,
            &cb,
            0, 0);

        // 頂点ステージとピクセルステージの両方でマテリアルを読むため、両方の b3 へ設定する
        devcontext->VSSetConstantBuffers(3, 1, m_pConstantBufferMaterial.GetAddressOf());

        devcontext->PSSetConstantBuffers(3, 1, m_pConstantBufferMaterial.GetAddressOf());

    }

    //  書き込み済みの定数バッファーを b3 へ設定する。他のマテリアルが設定された後、描画の前に呼ぶ
    void SetGPU() {

        ID3D11DeviceContext* devcontext;
        devcontext = Renderer::GetDeviceContext();

        // 頂点ステージとピクセルステージの両方でマテリアルを読むため、両方の b3 へ設定する
        devcontext->VSSetConstantBuffers(3, 1, m_pConstantBufferMaterial.GetAddressOf());

        devcontext->PSSetConstantBuffers(3, 1, m_pConstantBufferMaterial.GetAddressOf());
    }

    //  指定のマテリアルの値を定数バッファーへ書き込み、b3 へ設定する
    //! @param  [in] mtrl 書き込むマテリアルの値
    //! @detail 手元の値は書き換えないため、後で Update を呼ぶと手元の値へ戻ります。
    void SetMaterial(const MATERIAL& mtrl) {
        ConstantBufferMaterial      cb{};

        cb.Material = mtrl;

        ID3D11DeviceContext* devcontext;
        devcontext = Renderer::GetDeviceContext();

        devcontext->UpdateSubresource(
            m_pConstantBufferMaterial.Get(),
            0,
            nullptr,
            &cb,
            0, 0);

        // 頂点ステージとピクセルステージの両方でマテリアルを読むため、両方の b3 へ設定する
        devcontext->VSSetConstantBuffers(3, 1, m_pConstantBufferMaterial.GetAddressOf());

        devcontext->PSSetConstantBuffers(3, 1, m_pConstantBufferMaterial.GetAddressOf());

    }

    //!@}
    //--------------------------------------------------------------
    //! @name 解放
    //--------------------------------------------------------------
    //!@{

    //  定数バッファーは ComPtr で解放されるため、解放の処理はない
    void Uninit() {
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 設定
    //--------------------------------------------------------------
    //!@{

    //  拡散反射色を設定する。描画への反映は Update の呼び出し
    //! @param [in] diffuse 拡散反射色。a は不透明度
    void SetDiffuse(DirectX::XMFLOAT4 diffuse) {
        m_Material.Diffuse = diffuse;
    }

    //  環境光の色を設定する。描画への反映は Update の呼び出し
    //! @param [in] ambient 環境光に掛ける色
    void SetAmbient(DirectX::XMFLOAT4 ambient) {
        m_Material.Ambient = ambient;
    }

    //  鏡面反射色を設定する。描画への反映は Update の呼び出し
    //! @param [in] specular 鏡面反射色
    void SetSpecular(DirectX::XMFLOAT4 specular) {
        m_Material.Specular = specular;
    }

    //  自己発光色を設定する。描画への反映は Update の呼び出し
    //! @param [in] emission 光源に関係なく足す自己発光色
    void SetEmission(DirectX::XMFLOAT4 emission) {
        m_Material.Emission = emission;
    }

    //  鏡面反射の光沢度を設定する。描画への反映は Update の呼び出し
    //! @param [in] shiness 光沢度
    void SetShiness(float shiness) {
        m_Material.Shiness = shiness;
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 取得
    //--------------------------------------------------------------
    //!@{

    //  拡散反射色のテクスチャを使う設定か
    //! @retval true  テクスチャを使う
    //! @retval false テクスチャを使わない
    bool isDiffuseTextureEnable() {
        return m_Material.TextureEnable == TRUE;
    }

    //!@}
};