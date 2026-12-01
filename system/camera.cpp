//----------------------------------------------------------------------------
//! @file  camera.cpp
//! @brief カメラのビュー行列と透視投影行列の作成
//! @detail DirectXTK の SimpleMath にある CreateLookAt と CreatePerspectiveFieldOfView は右手系です。
//!         右手系の行列では三角形の頂点の並びが反時計回りになり、背面として除かれて描画されないため、左手系の DirectXMath の関数を使います。
//----------------------------------------------------------------------------
#include "renderer.h"
#include "camera.h"
#include "../application.h"

//----------------------------------------------------------------------------
//! 初期化の処理はなく、空の実装
//----------------------------------------------------------------------------
void Camera::Init()
{
}

//----------------------------------------------------------------------------
//! 解放するリソースを持たないため、空の実装
//----------------------------------------------------------------------------
void Camera::Dispose()
{

}

//----------------------------------------------------------------------------
//! 毎フレーム更新する状態を持たないため、空の実装
//----------------------------------------------------------------------------
void Camera::Update()
{

}

//----------------------------------------------------------------------------
//! ビュー行列と透視投影行列を作り直して Renderer へ設定する
//----------------------------------------------------------------------------
void Camera::Draw()
{
    m_viewmtx =
        DirectX::XMMatrixLookAtLH(
            m_position,
            m_lookat,
            m_up);

    Renderer::SetViewMatrix(&m_viewmtx);

    // 垂直方向の視野角
    constexpr float fieldOfView = DirectX::XMConvertToRadians(45.0f);

    // ウィンドウの縦横比が変わっても描画結果が伸び縮みしないように、Draw のたびに縦横比を求め直す
    float aspectRatio = static_cast<float>(Application::GetWidth()) / static_cast<float>(Application::GetHeight());
    float nearPlane = 1.0f;         // ニアクリップ面までの距離（ワールドの単位）
    float farPlane = 10000.0f;      // ファークリップ面までの距離（ワールドの単位）

    m_projmtx =
        DirectX::XMMatrixPerspectiveFovLH(
            fieldOfView,
            aspectRatio,
            nearPlane,
            farPlane);

    Renderer::SetProjectionMatrix(&m_projmtx);
}