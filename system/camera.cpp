#include "renderer.h"
#include "camera.h"
#include "../application.h"

void Camera::Init()
{
}

void Camera::Dispose()
{

}


void Camera::Update()
{

}

void Camera::Draw()
{
    // ビュー変換後列作成
    m_viewmtx = 
        DirectX::XMMatrixLookAtLH(
            m_position, 
            m_lookat, 
            m_up);              // 左手系にした　20230511 by suzuki.tomoki

    // DIRECTXTKのメソッドは右手系　20230511 by suzuki.tomoki
    // 右手系にすると３角形頂点が反時計回りになるので描画されなくなるので注意
    // このコードは確認テストのために残す
    //  m_ViewMatrix = m_ViewMatrix.CreateLookAt(m_Position, m_Target, up);                 

    Renderer::SetViewMatrix(&m_viewmtx);

    //プロジェクション行列の生成
    constexpr float fieldOfView = DirectX::XMConvertToRadians(45.0f);    // 視野角
    
    float aspectRatio = static_cast<float>(Application::GetWidth()) / static_cast<float>(Application::GetHeight()); // アスペクト比   
    float nearPlane = 1.0f;       // ニアクリップ
    float farPlane = 10000.0f;      // ファークリップ

    //プロジェクション行列の生成
    m_projmtx =
        DirectX::XMMatrixPerspectiveFovLH(
            fieldOfView, 
            aspectRatio, 
            nearPlane, 
            farPlane);  // 左手系にした　20230511 by suzuki.tomoki

    // DIRECTXTKのメソッドは右手系　20230511 by suzuki.tomoki
    // 右手系にすると３角形頂点が反時計回りになるので描画されなくなるので注意
    // このコードは確認テストのために残す
//  projectionMatrix = DirectX::SimpleMath::Matrix::CreatePerspectiveFieldOfView(fieldOfView, aspectRatio, nearPlane, farPlane);

    Renderer::SetProjectionMatrix(&m_projmtx);
}