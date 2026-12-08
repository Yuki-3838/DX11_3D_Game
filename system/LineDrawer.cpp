//----------------------------------------------------------------------------
//! @file  LineDrawer.cpp
//! @brief デバッグ表示用の太さを持つ線分の描画
//----------------------------------------------------------------------------
#include    <iostream>

#include    "CommonTypes.h"
#include    "CMeshRenderer.h"
#include    "CMaterial.h"
#include    "CLineMesh.h"
#include    "CShader.h"

//============================================================================
//! @name 線分の描画リソース
//============================================================================
//!@{

static CLineMesh g_mesh;            //!< 描画のたびに作り直す線分のメッシュ
static CMeshRenderer g_renderer;    //!< g_mesh の頂点バッファーとインデックスバッファー
static CMaterial g_material;        //!< 線の色を拡散色として持つマテリアル

static CShader g_shader;                            //!< 線分を四角形へ広げるジオメトリステージを含むシェーダー
static ComPtr<ID3D11Buffer> g_linewidthbuffer;      //!< 線の太さの定数バッファー

//!@}

//--------------------------------------------------------------
//! 線の太さの定数バッファーの内容
//! @detail GeometryShader.hlsl の cbuffer LINEWIDTH (b6) に対応します。
//--------------------------------------------------------------
struct LINEWIDTHCBUFFER {
    float width[4];    //!< 4要素とも同じ太さ。定数バッファーの大きさを16バイトの倍数にするため配列にする
};

//----------------------------------------------------------------------------
//! 線分の描画に使うメッシュ・マテリアル・シェーダー・線の太さの定数バッファーを作る
//----------------------------------------------------------------------------
void LineDrawerInit()
{
    g_mesh.Init(Vector3(0, 0, 0), Vector3(0, 0, 1), 1);
    g_renderer.Init(g_mesh);

    MATERIAL mtrl;
    mtrl.Ambient = Color(0, 0, 0, 0);       // 環境光の反射なし
    mtrl.Diffuse = Color(1, 1, 1, 1);       // 白。描画のたびに SetDiffuse で線の色へ置き換える
    mtrl.Emission = Color(0, 0, 0, 0);      // 自己発光なし
    mtrl.Specular = Color(0, 0, 0, 0);      // 鏡面反射なし
    mtrl.Shiness = 0;                       // 鏡面反射を使わないため 0
    mtrl.TextureEnable = FALSE;             // テクスチャを貼らず、色だけで描く

    g_material.Create(mtrl);

    g_shader.Create(
        "shader/unlitTextureVS.hlsl",
        "shader/unlitTexturePS.hlsl",
        "shader/GeometryShader.hlsl"
    );

    // 線の太さをジオメトリステージへ渡す定数バッファー
    bool sts = CreateConstantBuffer(
        Renderer::GetDevice(),
        sizeof(LINEWIDTHCBUFFER),
        g_linewidthbuffer.GetAddressOf()
    );

    assert(sts);

}

//----------------------------------------------------------------------------
//! 以降に描画する線分の太さを設定する
//----------------------------------------------------------------------------
void SetLineWidth(float linewidth) 
{

    float writedata[4] = { linewidth ,linewidth ,linewidth ,linewidth };    // LINEWIDTHCBUFFER と同じ並び

    Renderer::GetDeviceContext()->UpdateSubresource(g_linewidthbuffer.Get(), 0, nullptr, writedata, 0, 0);

    // GeometryShader.hlsl の cbuffer LINEWIDTH (b6) に対応するスロット
    Renderer::GetDeviceContext()->GSSetConstantBuffers(6, 1, g_linewidthbuffer.GetAddressOf());

}

//----------------------------------------------------------------------------
//! 始点から指定の向きへ指定の長さだけ伸びた線分を描画する
//----------------------------------------------------------------------------
void LineDrawerDraw(
    float length,
    Vector3 start,
    Vector3 direction, 
    Color col)
{
    // 線分ごとに頂点の位置が変わるため、毎回メッシュを作り直して頂点バッファーを書き換える
    g_mesh.Clear();
    g_mesh.Init(start, direction, length);
    Matrix4x4 mtx = Matrix4x4::Identity;    // 頂点をワールド座標で作るため、ワールド行列は単位行列

    g_renderer.Modify(g_mesh.GetVertices());

    Renderer::SetWorldMatrix(&mtx);
    g_material.SetDiffuse(col);
    g_material.Update();

    g_shader.SetGPU();
    g_material.SetGPU();
    g_renderer.Draw(D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP);
}
