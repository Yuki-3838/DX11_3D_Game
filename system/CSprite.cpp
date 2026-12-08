//----------------------------------------------------------------------------
//! @file  CSprite.cpp
//! @brief テクスチャを貼った四角形1枚を描くスプライトのクラスの実装
//----------------------------------------------------------------------------
#include "transform.h"
#include "CSprite.h"
#include "renderer.h"

CShader CSprite::m_Shader{};

//----------------------------------------------------------------------------
//! 光源の計算をせず、テクスチャを有効にした白のマテリアルを作る
//----------------------------------------------------------------------------
void CSprite::CreateMtrl() {
    MATERIAL mtrl;
    mtrl.Ambient = Color(0, 0, 0, 0);     // 環境光の項を足さない
    mtrl.Diffuse = Color(1, 1, 1, 1);     // 白にして、テクスチャの色をそのまま出す
    mtrl.Emission = Color(0, 0, 0, 0);    // 自己発光なし
    mtrl.Specular = Color(0, 0, 0, 0);    // 鏡面反射なし
    mtrl.Shiness = 0;                     // 鏡面反射を使わないため 0
    mtrl.TextureEnable = TRUE;            // m_Texture を貼る

    m_Material.Create(mtrl);
}

//----------------------------------------------------------------------------
//! マテリアルの値を置き換える
//----------------------------------------------------------------------------
void CSprite::ModifyMtrl(MATERIAL mtrl) {
    m_Material.SetMaterial(mtrl);
}

//----------------------------------------------------------------------------
//! 光源の計算をしない、テクスチャ用のシェーダーを作る
//----------------------------------------------------------------------------
void CSprite::CreateShader() {
    m_Shader.Create("shader/unlitTextureVS.hlsl", "shader/unlitTexturePS.hlsl");
}

//----------------------------------------------------------------------------
//! テクスチャを読み込む。失敗すると assert で止まる
//----------------------------------------------------------------------------
void CSprite::CreateTexture(const std::string& texfilename) {
    bool sts = m_Texture.Load(texfilename);
    assert(sts == true);
}

//----------------------------------------------------------------------------
//! マテリアル・シェーダー・テクスチャと、原点を中心にした四角形の4頂点を作る
//----------------------------------------------------------------------------
CSprite::CSprite(int width, int height, std::string texfilename, std::array<Vector2, 4> uv)
{
    m_Width = width;
    m_Height = height;

    CreateMtrl();
    CreateShader();
    CreateTexture(texfilename);

    m_Vertices.clear();
    m_Vertices.resize(4);

    m_Vertices[0].Position = Vector3(-width / 2.0f, -height / 2.0f, 0);
    m_Vertices[1].Position = Vector3(width / 2.0f, -height / 2.0f, 0);
    m_Vertices[2].Position = Vector3(-width / 2.0f, height / 2.0f, 0);
    m_Vertices[3].Position = Vector3(width / 2.0f, height / 2.0f, 0);

    for (int i = 0; i < 4; ++i) {
        m_Vertices[i].Diffuse = Color(1, 1, 1, 1);
        m_Vertices[i].TexCoord = uv[i];
    }

    m_VertexBuffer.Create(m_Vertices);

    // 4頂点を三角形ストリップで描くため、インデックスは頂点の並びのまま
    std::vector<unsigned int> indices = { 0, 1, 2, 3 };
    m_IndexBuffer.Create(indices);
}

//----------------------------------------------------------------------------
//! 4頂点の UV 座標を書き換え、頂点バッファへ書き込む
//----------------------------------------------------------------------------
void CSprite::ModifyUV(const Vector2* uv)
{
    m_Vertices[0].TexCoord = uv[0];
    m_Vertices[1].TexCoord = uv[1];
    m_Vertices[2].TexCoord = uv[2];
    m_Vertices[3].TexCoord = uv[3];

    m_VertexBuffer.Modify(m_Vertices);
}

//----------------------------------------------------------------------------
//! 拡大・回転・位置からワールド行列を作って描く。ビューとプロジェクションの行列は、その時点で設定されているものを使う
//----------------------------------------------------------------------------
void CSprite::Draw(Vector3 scale, Vector3 rotation, Vector3 pos)
{
    SRT srt;
    srt.scale = scale;
    srt.rot = rotation;
    srt.pos = pos;

    Matrix4x4 worldmtx = srt.GetMatrix();

    Renderer::SetWorldMatrix(&worldmtx);

    ID3D11DeviceContext* devicecontext = Renderer::GetDeviceContext();
    devicecontext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);

    m_Shader.SetGPU();
    m_VertexBuffer.SetGPU();
    m_IndexBuffer.SetGPU();
    m_Material.SetGPU();
    m_Texture.SetGPU();

    devicecontext->DrawIndexed(
        4, // インデックス数
        0, // 開始インデックス
        0  // 頂点バッファのオフセット
    );
}

//----------------------------------------------------------------------------
//! 画面のピクセル座標の 2D 表示に切り替えてから、渡した行列をワールド行列にして描く
//----------------------------------------------------------------------------
void CSprite::Draw(Matrix4x4 mtx)
{
    Renderer::SetWorldViewProjection2D();
    Renderer::SetWorldMatrix(&mtx);

    ID3D11DeviceContext* devicecontext = Renderer::GetDeviceContext();
    devicecontext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);

    m_Shader.SetGPU();
    m_VertexBuffer.SetGPU();
    m_IndexBuffer.SetGPU();
    m_Material.SetGPU();
    m_Texture.SetGPU();

    devicecontext->DrawIndexed(
        4, // インデックス数
        0, // 開始インデックス
        0  // 頂点バッファのオフセット
    );
}

//----------------------------------------------------------------------------
//! 処理を持たない。リソースはメンバーのデストラクターで解放される
//----------------------------------------------------------------------------
void CSprite::Dispose()
{
}
