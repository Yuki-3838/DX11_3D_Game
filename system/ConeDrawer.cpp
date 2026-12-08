//----------------------------------------------------------------------------
//! @file   ConeDrawer.cpp
//! @brief  半径 1、高さ 1 の円錐のメッシュを1つ共有し、拡大と配置を変えて単色で描く関数群
//----------------------------------------------------------------------------
#include    <iostream>
#include    "CommonTypes.h"

#include    "CMeshRenderer.h"
#include    "CMaterial.h"
#include    "CConeMesh.h"
#include    "CShader.h"
#include    "transform.h"

//============================================================================
//! @name 円錐の描画リソース
//============================================================================
//!@{

static CConeMesh g_mesh;            //!< 半径 1、高さ 1 の円錐。描画のたびにワールド行列で拡大する
static CMeshRenderer g_renderer;    //!< g_mesh の頂点バッファとインデックスバッファ
static CMaterial g_material;        //!< 全ての円錐で共有するマテリアル。拡散色は描画のたびに指定の色へ置き換える
static CShader g_shader;            //!< 頂点ごとに陰影を計算するシェーダー

//!@}

//----------------------------------------------------------------------------
//! 円錐のメッシュ、マテリアル、シェーダーを作る。描画の関数より前に1回呼ぶ
//! @param [in] topdownflag true は底面の中心を原点に置いた上向きの円錐、false は先端を原点に置いて +Y 側に底面がある円錐
//----------------------------------------------------------------------------
void ConeDrawerInit(bool topdownflag)
{
    g_mesh.Init(
        50,                     // 底面の円周の分割数。円に見える細かさ
        1,                      // 半径。描画時のワールド行列で拡大するため 1 にする
        1,                      // 高さ。描画時のワールド行列で拡大するため 1 にする
        Color(1, 1, 1, 1),      // 頂点カラーは白にし、色はマテリアルの拡散色だけで決める
        topdownflag);           // true は CConeMesh::CreateVertex、false は CConeMesh::CreateVertexTopDown で生成する

    g_renderer.Init(g_mesh);

    MATERIAL mtrl;
    mtrl.Ambient = Color(0, 0, 0, 0);     // 環境光の項を加えない
    mtrl.Diffuse = Color(1, 1, 0, 1);     // 既定の黄色。描画のたびに SetDiffuse で指定の色へ置き換える
    mtrl.Emission = Color(0, 0, 0, 0);    // 自己発光を加えない
    mtrl.Specular = Color(0, 0, 0, 0);    // 鏡面反射を付けない
    mtrl.Shiness = 0;                     // Specular が 0 のため使われない
    mtrl.TextureEnable = FALSE;           // テクスチャを貼らず、色だけで塗る

    g_material.Create(mtrl);

    g_shader.Create(
        "shader/vertexLightingVS.hlsl",
        "shader/vertexLightingPS.hlsl");

}

//----------------------------------------------------------------------------
//! 半径と高さで拡大し、回転させずに指定の位置へ置いた円錐を描く
//! @param [in] radius 底面の半径
//! @param [in] height 円錐の高さ
//! @param [in] col    円錐の色
//! @param [in] posx   円錐の原点を置くワールド座標の X
//! @param [in] posy   円錐の原点を置くワールド座標の Y
//! @param [in] posz   円錐の原点を置くワールド座標の Z
//----------------------------------------------------------------------------
void ConeDrawerDraw(float radius,
    float height,
    Color col,
    float posx, float posy, float posz)
{
    Matrix4x4 mtx = Matrix4x4::CreateScale(radius, height, radius);

    mtx._41 = posx;
    mtx._42 = posy;
    mtx._43 = posz;

    Renderer::SetWorldMatrix(&mtx);
    g_material.SetDiffuse(col);
    g_material.Update();

    g_material.SetGPU();
    g_shader.SetGPU();
    g_renderer.Draw();
}

//----------------------------------------------------------------------------
//! 半径と高さで拡大し、rmtx で回転させてから指定の位置へ置いた円錐を描く
//! @param [in] radius 底面の半径
//! @param [in] height 円錐の高さ
//! @param [in] col    円錐の色
//! @param [in] posx   円錐の原点を置くワールド座標の X
//! @param [in] posy   円錐の原点を置くワールド座標の Y
//! @param [in] posz   円錐の原点を置くワールド座標の Z
//! @param [in] rmtx   回転の行列。平行移動の成分は posx、posy、posz で上書きされる
//----------------------------------------------------------------------------
void ConeDrawerDraw(
    float radius,
    float height,
    Color col,
    float posx, float posy, float posz,
    Matrix4x4 rmtx)
{
    // 行ベクトルの順で掛けるため、拡大してから回転する
    Matrix4x4 mtx = Matrix4x4::CreateScale(radius, height, radius) * rmtx;

    mtx._41 = posx;
    mtx._42 = posy;
    mtx._43 = posz;

    Renderer::SetWorldMatrix(&mtx);
    g_material.SetDiffuse(col);
    g_material.Update();

    g_shader.SetGPU();
    g_material.SetGPU();
    g_renderer.Draw();
}

//----------------------------------------------------------------------------
//! SRT から作ったワールド行列で円錐を描く
//! @param [in] rts 円錐のワールド変換。scale は半径 1、高さ 1 の円錐に対する倍率
//! @param [in] col 円錐の色
//----------------------------------------------------------------------------
void ConeDrawerDraw(
    SRT rts,
    Color col)
{
    Matrix4x4 mtx = rts.GetMatrix();

    Renderer::SetWorldMatrix(&mtx);
    g_material.SetDiffuse(col);
    g_material.Update();

    g_shader.SetGPU();
    g_material.SetGPU();
    g_renderer.Draw();
}

//----------------------------------------------------------------------------
//! ワールド行列をそのまま使って円錐を描く
//! @param [in] mtx 半径 1、高さ 1 の円錐に掛けるワールド行列
//! @param [in] col 円錐の色
//----------------------------------------------------------------------------
void ConeDrawerDraw(
    Matrix4x4 mtx,
    Color col)
{
    Renderer::SetWorldMatrix(&mtx);
    g_material.SetDiffuse(col);
    g_material.Update();

    g_shader.SetGPU();
    g_material.SetGPU();
    g_renderer.Draw();
}
