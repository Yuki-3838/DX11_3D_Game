//----------------------------------------------------------------------------
//! @file  CylinderDrawer.cpp
//! @brief 半径1・高さ1の円柱メッシュを1つ共有し、行列で拡大と配置をして単色の円柱を描く関数群
//----------------------------------------------------------------------------
#include    <iostream>

#include    "CommonTypes.h"
#include    "CMeshRenderer.h"
#include    "CMaterial.h"
#include    "CSphereMesh.h"
#include    "CCylinderMesh.h"
#include    "CShader.h"
#include    "transform.h"

//============================================================================
//! @name 共有の描画リソース
//============================================================================
//!@{

static CCylinderMesh g_mesh;
static CMeshRenderer g_renderer;
static CMaterial g_material;    //!< 拡散色だけを描画のたびに差し替えて使う
static CShader g_shader;

//!@}

void CylinderDrawerDraw(float radius, float hieght, Color col, float posx, float posy, float posz);

//----------------------------------------------------------------------------
//! 共有する円柱メッシュとマテリアルとシェーダーを作る。描画の関数より前に呼ぶ必要がある
//----------------------------------------------------------------------------
void CylinderDrawerInit()
{
    // 半径と高さは描画のたびにワールド行列で拡大するため、メッシュは半径1・高さ1で作る
    g_mesh.Init(50,         // 円周方向の分割数
        1,                  // 半径
        1,                  // 高さ
        Color(1,1,1,1));    // 頂点色。頂点ステージでマテリアルの拡散色と掛け合わせるため、白にして拡散色をそのまま出す

    g_renderer.Init(g_mesh);

    MATERIAL mtrl;
    mtrl.Ambient = Color(0, 0, 0, 0);     // 環境光の項を足さない
    mtrl.Diffuse = Color(1, 1, 0, 1);     // 描画のたびに SetDiffuse で上書きされる初期値
    mtrl.Emission = Color(0, 0, 0, 0);    // 自己発光なし
    mtrl.Specular = Color(0, 0, 0, 0);    // 鏡面反射なし
    mtrl.Shiness = 0;                     // 鏡面反射を使わないため 0
    mtrl.TextureEnable = FALSE;           // テクスチャを貼らず、拡散色だけで塗る

    g_material.Create(mtrl);

    g_shader.Create(
        "shader/vertexLightingVS.hlsl",
        "shader/vertexLightingPS.hlsl");

}

//----------------------------------------------------------------------------
//! 軸をワールドの Y 軸に合わせた円柱を、拡大と平行移動だけで描く
//----------------------------------------------------------------------------
void CylinderDrawerDraw(float radius, float height,Color col, float posx, float posy, float posz)
{
    Matrix4x4 mtx = Matrix4x4::CreateScale(radius,height,radius);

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
//! 拡大・回転・平行移動から作ったワールド行列で円柱を描く
//----------------------------------------------------------------------------
void CylinderDrawerDraw(SRT rts,Color col)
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
//! 呼び出し側で組んだワールド行列で円柱を描く
//----------------------------------------------------------------------------
void CylinderDrawerDraw(Matrix4x4 mtx, Color col)
{
    Renderer::SetWorldMatrix(&mtx);
    g_material.SetDiffuse(col);
    g_material.Update();

    g_shader.SetGPU();

    g_material.SetGPU();
    g_renderer.Draw();
}
