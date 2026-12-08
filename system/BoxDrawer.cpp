//----------------------------------------------------------------------------
//! @file  BoxDrawer.cpp
//! @brief 原点を中心とした1辺 1 の箱のメッシュを拡大して、指定した色と姿勢の箱を描く関数群の実装
//----------------------------------------------------------------------------
#include    "CommonTypes.h"
#include    <iostream>

#include    "transform.h"
#include    "CMeshRenderer.h"
#include    "CMaterial.h"
#include    "CBoxMesh.h"
#include    "CShader.h"

//============================================================================
//! @name 箱の描画リソース
//============================================================================
//!@{

static CBoxMesh g_mesh;            //!< 1辺 1 の箱。拡大して使う
static CMeshRenderer g_renderer;   //!< g_mesh の頂点とインデックスのバッファー
static CMaterial g_material;       //!< 描画のたびに拡散色だけを書き換えるマテリアル
static CShader g_shader;           //!< 頂点ごとに照明を計算するシェーダー
static CShader g_unlitShader;      //!< 照明を計算しないシェーダー

//!@}

//----------------------------------------------------------------------------
//! 箱のメッシュ、シェーダー、マテリアルを作成する。他の BoxDrawer 関数より先に呼ぶ
//----------------------------------------------------------------------------
void BoxDrawerInit()
{
    // 大きさは描画時のワールド行列の拡大率で与えるため、メッシュは1辺 1 で作る
    g_mesh.Init(
        1,
        1,
        1,
        Color(1,1,1,1));

    g_renderer.Init(g_mesh);

    g_shader.Create(
        "shader/vertexLightingVS.hlsl",
        "shader/vertexLightingPS.hlsl");

    // 壁のように、面の向きで色が変わってはいけない形状に使う
    g_unlitShader.Create(
        "shader/unlitTextureVS.hlsl",
        "shader/unlitTexturePS.hlsl");

    MATERIAL mtrl;
    mtrl.Ambient = Color(0, 0, 0, 0);       // 環境光の色を加えない
    mtrl.Diffuse = Color(1, 1, 0, 1);       // 描画のたびに SetDiffuse で上書きされる仮の色
    mtrl.Emission = Color(0, 0, 0, 0);      // 発光させない
    mtrl.Specular = Color(0, 0, 0, 0);      // 鏡面反射を付けない
    mtrl.Shiness = 0;                       // 鏡面反射を付けないため、値の大きさは描画結果に影響しない
    mtrl.TextureEnable = FALSE;             // テクスチャを使わず、拡散色だけで塗る
    g_material.Create(mtrl);
}

//----------------------------------------------------------------------------
//! 照明付きのシェーダーで、回転のない箱を描く
//----------------------------------------------------------------------------
void BoxDrawerDraw(float width, float height, float depth,
    Color col, float posx, float posy, float posz)
{
    Matrix4x4 mtx = Matrix4x4::CreateScale(width,height,depth);

    mtx._41 = posx;
    mtx._42 = posy;
    mtx._43 = posz;

    g_shader.SetGPU();

    Renderer::SetWorldMatrix(&mtx);
    g_material.SetDiffuse(col);
    g_material.Update();

    g_material.SetGPU();
    g_renderer.Draw();
}

//----------------------------------------------------------------------------
//! 照明付きのシェーダーで、SRT の拡大率を箱の大きさとして描く
//----------------------------------------------------------------------------
void BoxDrawerDraw(SRT rts,Color col)
{
    Matrix4x4 mtx = rts.GetMatrix();

    Renderer::SetWorldMatrix(&mtx);
    g_material.SetDiffuse(col);
    g_material.Update();
    g_material.SetGPU();

    g_shader.SetGPU();

    g_renderer.Draw();
}

//----------------------------------------------------------------------------
//! 照明付きのシェーダーで、ワールド行列で変換した箱を描く
//----------------------------------------------------------------------------
void BoxDrawerDraw(Matrix4x4 mtx, Color col)
{
    Renderer::SetWorldMatrix(&mtx);
    g_material.SetDiffuse(col);
    g_material.Update();
    g_material.SetGPU();

    g_shader.SetGPU();

    g_renderer.Draw();
}

//----------------------------------------------------------------------------
//! 照明による面ごとの明暗を付けず、指定色のまま箱を描く
//----------------------------------------------------------------------------
void BoxDrawerDrawUnlit(SRT rts, Color col)
{
    Matrix4x4 mtx = rts.GetMatrix();

    Renderer::SetWorldMatrix(&mtx);
    g_material.SetDiffuse(col);
    g_material.Update();
    g_material.SetGPU();

    // 壁全体を同じ色で見せるため、法線による明暗計算を使わない
    g_unlitShader.SetGPU();
    g_renderer.Draw();
}
