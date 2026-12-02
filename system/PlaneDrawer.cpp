//----------------------------------------------------------------------------
//! @file  PlaneDrawer.cpp
//! @brief 大きさ、向き、位置を指定した平面を単色で描画する関数群
//! @detail メッシュとマテリアルはファイルスコープで1組だけ持ち、描画のたびに変換行列と色を設定します。
//----------------------------------------------------------------------------
#include    "../system/commontypes.h"
#include    "PlaneDrawer.h"

#include    "CMeshRenderer.h"
#include    "CMaterial.h"
#include    "CPlaneMesh.h"
#include    "CShader.h"

//============================================================================
//! @name 描画に使うリソース
//============================================================================
//!@{

static CPlaneMesh g_mesh;
static CMeshRenderer g_renderer;
static CMaterial g_material;
static CShader g_shader;

//!@}

//----------------------------------------------------------------------------
//! 描画に使う平面のメッシュ、マテリアル、シェーダーを作る
//----------------------------------------------------------------------------
void PlaneDrawerInit()
{
    // 幅と高さは 1 で作り、描画のときに拡大して大きさを付ける
    g_mesh.Init(1, 1,       // 分割数
        1,                  // 幅
        1,                  // 高さ
        Color(1, 1, 1, 1),  // 頂点の色。色はマテリアルの拡散色で付けるため白にする
        Vector3(0, 0, -1)); // 法線

    g_renderer.Init(g_mesh);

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
        "shader/unlitTextureVS.hlsl",               // 頂点シェーダー
        "shader/unlitTexturePS.hlsl");          // ピクセルシェーダー

}

//----------------------------------------------------------------------------
//! 平面を描画する
//----------------------------------------------------------------------------
void PlaneDrawerDraw(Vector3 rot,
    float width,float height,
    Color col,
    float posx, float posy, float posz)
{

    // 拡大してから回転し、平行移動の成分に位置を書き込む
    Matrix4x4 rmtx = Matrix4x4::CreateFromYawPitchRoll(rot.y, rot.x, rot.z);
    Matrix4x4 smtx = Matrix4x4::CreateScale(width, height, 1);
    Matrix4x4 mtx = smtx * rmtx;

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
