//----------------------------------------------------------------------------
//! @file  TriangleDrawer.cpp
//! @brief 3つの頂点を結ぶ線を、ワールド座標で単色描画するデバッグ用の関数群
//! @detail 頂点バッファとマテリアルはファイルスコープで1組だけ持ち、描画のたびに頂点の位置と色を書き換えます。
//----------------------------------------------------------------------------
#include    <iostream>
#include    <array>

#include    "CommonTypes.h"
#include    "CIndexBuffer.h"
#include    "CVertexBuffer.h"
#include    "TriangleDrawer.h"
#include    "CMaterial.h"
#include    "CShader.h"

//============================================================================
//! @name 描画に使うリソース
//============================================================================
//!@{

static CIndexBuffer             g_IndexBuffer;
static CVertexBuffer<VERTEX_3D> g_VertexBuffer;

//! 3つの頂点。位置は描画のたびに書き換える
static std::vector<VERTEX_3D>       g_v;

static CMaterial g_material;
static CShader g_shader;

//!@}

//----------------------------------------------------------------------------
//! 描画に使う頂点バッファ、マテリアル、シェーダーを作る
//----------------------------------------------------------------------------
void TriangleDrawerInit()
{
    g_v.resize(3);

    // 位置は TriangleDrawerDraw() で上書きするため、ここでは仮の値を入れる
    g_v[0].Position = Vector3(-1, 0, 0);
    g_v[1].Position = Vector3(0, 1, 0);
    g_v[2].Position = Vector3(1, 0, 0);

    // 色はマテリアルの拡散色で付けるため、頂点の色は白にする
    g_v[0].Diffuse = Color(1, 1, 1, 1);
    g_v[1].Diffuse = Color(1, 1, 1, 1);
    g_v[2].Diffuse = Color(1, 1, 1, 1);

    g_v[0].Normal = Vector3(0, 0, 1);
    g_v[1].Normal = Vector3(0, 0, 1);
    g_v[2].Normal = Vector3(0, 0, 1);

    // テクスチャは使わないため、UV は 0 にする
    g_v[0].TexCoord = Vector2(0, 0);
    g_v[1].TexCoord = Vector2(0, 0);
    g_v[2].TexCoord = Vector2(0, 0);

    g_VertexBuffer.Create(g_v);

    std::vector<uint32_t> indices = {0,1,2};
    g_IndexBuffer.Create(indices);

    MATERIAL mtrl;
    // 拡散色だけで色を付け、環境光、発光、鏡面反射は使わない
    mtrl.Ambient = Color(0, 0, 0, 0);
    mtrl.Diffuse = Color(1, 1, 1, 1);
    mtrl.Emission = Color(0, 0, 0, 0);
    mtrl.Specular = Color(0, 0, 0, 0);
    mtrl.Shiness = 0;
    mtrl.TextureEnable = FALSE;

    g_material.Create(mtrl);

    g_shader.Create(
        "shader/unlitTextureVS.hlsl",           // 頂点シェーダー
        "shader/unlitTexturePS.hlsl",           // ピクセルシェーダー
        "shader/GeometryShader.hlsl"            // ジオメトリシェーダー
    );

}

//----------------------------------------------------------------------------
//! 3つの頂点を順に結ぶ線を描画する
//----------------------------------------------------------------------------
void TriangleDrawerDraw(
    std::array<Vector3, 3> verices,
    Color col) {

    g_v[0].Position = verices[0];
    g_v[1].Position = verices[1];
    g_v[2].Position = verices[2];

    g_VertexBuffer.Modify(g_v);

    g_material.SetDiffuse(col);
    g_material.Update();

    g_shader.SetGPU();
    g_material.SetGPU();

    g_VertexBuffer.SetGPU();
    g_IndexBuffer.SetGPU();

    // 頂点の位置はワールド座標で渡されるため、ワールド変換は単位行列にする
    Matrix4x4 mtx = Matrix4x4::Identity;
    Renderer::SetWorldMatrix(&mtx);

    ID3D11DeviceContext* devicecontext;
    devicecontext = Renderer::GetDeviceContext();

    // 線の帯として描くため、頂点 0→1→2 を結ぶ2本の線になり、2→0 の辺は描かれない
    devicecontext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP);

    devicecontext->Draw(
        3,                          // 描画する頂点数
        0);                         // 最初の頂点の位置

}
