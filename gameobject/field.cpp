//----------------------------------------------------------------------------
//! @file  field.cpp
//! @brief 草のテクスチャを貼った四角形の地面の作成と描画
//----------------------------------------------------------------------------
#include    <cstdint>
#include    <vector>
#include    <cassert>

#include    "field.h"
#include    "../system/commontypes.h"

//----------------------------------------------------------------------------
//! 頂点とインデックスのバッファ、シェーダー、マテリアル、テクスチャを作る
//----------------------------------------------------------------------------
void field::init() {

    m_srt.pos = Vector3(0, 0, 0);
    m_srt.scale = Vector3(1.0f, 1.0f, 1.0f);
    m_srt.rot = Vector3(0, 0, 0);

    std::vector<VERTEX_3D>  vertices;

    vertices.resize(4);

    // 三角形ストリップで2枚の三角形になるように、奥の左、奥の右、手前の左、手前の右の順に並べる
    vertices[0].Position = Vector3(-1000, -0.3f, 1000);
    vertices[1].Position = Vector3(1000, -0.3f, 1000);
    vertices[2].Position = Vector3(-1000, -0.3f, -1000);
    vertices[3].Position = Vector3(1000, -0.3f, -1000);

    vertices[0].Diffuse = Color(1, 1, 1, 1);
    vertices[1].Diffuse = Color(1, 1, 1, 1);
    vertices[2].Diffuse = Color(1, 1, 1, 1);
    vertices[3].Diffuse = Color(1, 1, 1, 1);

    // 草のテクスチャを四角形の1辺あたり10回繰り返して貼るため、テクスチャ座標を 0〜10 にする
    vertices[0].TexCoord = Vector2(0, 0);
    vertices[1].TexCoord = Vector2(10, 0);
    vertices[2].TexCoord = Vector2(0, 10);
    vertices[3].TexCoord = Vector2(10, 10);

    m_VertexBuffer.Create(vertices);

    std::vector<unsigned int> indices;
    indices.resize(4);

    indices[0] = 0;
    indices[1] = 1;
    indices[2] = 2;
    indices[3] = 3;

    m_IndexBuffer.Create(indices);

    m_Shader.Create("shader/unlitTextureVS.hlsl", "shader/unlitTexturePS.hlsl");

    // テクスチャの色をそのまま出すため、拡散色を白にし、環境光・放射・鏡面反射は0にする
    MATERIAL    mtrl;
    mtrl.Ambient = Color(0, 0, 0, 0);
    mtrl.Diffuse = Color(1, 1, 1, 1);
    mtrl.Emission = Color(0, 0, 0, 0);
    mtrl.Specular = Color(0, 0, 0, 0);
    mtrl.Shiness = 0;
    mtrl.TextureEnable = TRUE;

    m_Material.Create(mtrl);

    bool sts = m_Texture.Load("assets/texture/Grass01.jpg");
    assert(sts == true);
}

//----------------------------------------------------------------------------
//! 地面は動かないため、何もしない
//----------------------------------------------------------------------------
void field::update(uint64_t dt) {

}

//----------------------------------------------------------------------------
//! 地面の四角形を描画する
//----------------------------------------------------------------------------
void field::draw(uint64_t dt) {

    Matrix4x4 mtx = m_srt.GetMatrix();
    Renderer::SetWorldMatrix(&mtx);

    // 頂点を三角形ストリップの順に並べているため、トポロジーもそれに合わせる
    Renderer::GetDeviceContext()->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);

    m_Shader.SetGPU();
    m_VertexBuffer.SetGPU();
    m_IndexBuffer.SetGPU();

    m_Material.SetGPU();
    m_Texture.SetGPU();

    Renderer::GetDeviceContext()->DrawIndexed(
        4,                          // 四角形1枚ぶんのインデックス数
        0,                          // インデックスバッファの先頭から読む
        0);
}

//----------------------------------------------------------------------------
//! 解放の処理はなく、リソースは各メンバーのデストラクターで解放される
//----------------------------------------------------------------------------
void field::dispose() {

}
