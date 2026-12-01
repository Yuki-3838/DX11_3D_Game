//----------------------------------------------------------------------------
//! @file  SphereDrawer.cpp
//! @brief 半径1の球メッシュを1つ共有し、行列で拡大と配置をして単色の球と丸影を描く関数群
//----------------------------------------------------------------------------
#include <iostream>
#include   "CommonTypes.h"

#include    "CMeshRenderer.h"
#include    "CMaterial.h"
#include    "CSphereMesh.h"
#include    "CShader.h"
#include    "transform.h"

//============================================================================
//! @name 共有の描画リソース
//============================================================================
//!@{

static CSphereMesh g_mesh;
static CMeshRenderer g_renderer;
static CMaterial g_material;    //!< 拡散色だけを描画のたびに差し替えて使う
static CShader g_shader;

//!@}

//----------------------------------------------------------------------------
//! 共有する球メッシュとマテリアルとシェーダーを作る。描画の関数より前に呼ぶ必要がある
//----------------------------------------------------------------------------
void SphereDrawerInit()
{
    // 半径は描画のたびにワールド行列で拡大するため、メッシュは半径1で作る。頂点色は頂点ステージでマテリアルの拡散色と掛け合わせるため、白にして拡散色をそのまま出す
    g_mesh.Init(1, Color(1, 1, 1, 1), 50, 50);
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
//! 半径と中心の位置を指定して球を描く
//----------------------------------------------------------------------------
void SphereDrawerDraw(float radius,Color col,float ex, float ey, float ez)
{
    Matrix4x4 mtx = Matrix4x4::CreateScale(radius);

    mtx._41 = ex;
    mtx._42 = ey;
    mtx._43 = ez;

    Renderer::SetWorldMatrix(&mtx);
    g_material.SetDiffuse(col);
    g_material.Update();

    g_shader.SetGPU();

    g_material.SetGPU();
    g_renderer.Draw();
}

//----------------------------------------------------------------------------
//! 拡大・回転・平行移動から作ったワールド行列で球を描く
//----------------------------------------------------------------------------
void SphereDrawerDraw(SRT srt ,Color col)
{
    Matrix4x4 mtx = srt.GetMatrix();

    Renderer::SetWorldMatrix(&mtx);
    g_material.SetDiffuse(col);
    g_material.Update();

    g_shader.SetGPU();

    g_material.SetGPU();
    g_renderer.Draw();
}

//----------------------------------------------------------------------------
//! 呼び出し側で組んだワールド行列で球を描く
//----------------------------------------------------------------------------
void SphereDrawerDraw(Matrix4x4 mtx, Color col)
{
    Renderer::SetWorldMatrix(&mtx);
    g_material.SetDiffuse(col);
    g_material.Update();

    g_shader.SetGPU();

    g_material.SetGPU();
    g_renderer.Draw();
}

//----------------------------------------------------------------------------
//! Y 方向を薄くつぶした球を地面の上に置き、真上から見て円形の影 (ブロブシャドウ) を描く
//----------------------------------------------------------------------------
void SphereDrawerDrawShadow(
    float radius,
    float groundY,
    float ex, float ez,
    Color shadowColor
)
{
    // 高さ方向を 0.01 倍にした球は、真上から見ると地面の上の半径 radius の円に見える
    Matrix4x4 mtx = Matrix4x4::CreateScale(radius, 0.01f, radius);

    // 地面と同じ高さに置くと深度が競合してちらつくため、0.01 だけ上に置く
    mtx._41 = ex;
    mtx._42 = groundY + 0.01f;
    mtx._43 = ez;

    Renderer::SetWorldMatrix(&mtx);

    g_material.SetDiffuse(shadowColor);
    g_material.Update();

    g_shader.SetGPU();
    g_material.SetGPU();
    g_renderer.Draw();
}