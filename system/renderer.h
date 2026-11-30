#pragma once

/**
 * @file Renderer.h
 * @brief DirectXレンダリングで使用する各種構造体とRendererクラスの宣言
 */

#include "CommonTypes.h"
#include "NonCopyable.h"
#include <d3d11.h>
#include <io.h>
#include <string>
#include <vector>
#include <wrl/client.h>

 // リンクすべき外部ライブラリ

#pragma comment(lib,"d3d11.lib")

/**
 * @struct WEIGHT
 * @brief ボーンの影響情報を保持する構造体
 * @date 20231225 追加
 */
struct WEIGHT {
    std::string bonename;   ///< ボーン名
    std::string meshname;   ///< メッシュ名
    float weight;           ///< ウェイト値
    int vertexindex;        ///< 頂点インデックス
};

/**
 * @struct BONE
 * @brief ボーン構造体（DX対応版）
 * @date 20231231 修正（DX化）
 */
struct BONE
{
    std::string bonename;          ///< ボーン名
    std::string meshname;          ///< メッシュ名
    std::string armaturename;      ///< アーマチュア名
    Matrix4x4 Matrix{};            ///< 親子関係を考慮した行列
    Matrix4x4 AnimationMatrix{};   ///< 自分の変形のみを考慮した行列
    Matrix4x4 OffsetMatrix{};      ///< ボーンオフセット行列
    int idx=0;                     ///< 配列中のインデックス
    std::vector<WEIGHT> weights;   ///< このボーンが影響を与える頂点とウェイト値のリスト
};

/**
 * @struct VERTEX_3D
 * @brief ３次元頂点データを格納する構造体
 */
struct VERTEX_3D
{
    Vector3 Position;            ///< 頂点の座標
    Vector3 Normal;              ///< 法線ベクトル
    Color Diffuse;               ///< 拡散反射色
    Vector2 TexCoord;            ///< テクスチャ座標
    int BoneIndex[4];            ///< ボーンインデックス（最大4つ） 20231225
    float BoneWeight[4];         ///< 各ボーンのウェイト値 20231225
};

/**
 * @struct MATERIAL
 * @brief マテリアル情報を保持する構造体
 */
struct MATERIAL
{
    Color Ambient;         ///< アンビエント色
    Color Diffuse;         ///< 拡散反射色
    Color Specular;        ///< 鏡面反射色
    Color Emission;        ///< 自己発光色
    float Shiness=0.0f;    ///< 光沢度
    BOOL TextureEnable=FALSE;    ///< テクスチャ使用フラグ
    float Dummy[2]{};      ///< 予備領域
};

/**
 * @struct LIGHT
 * @brief 平行光源の情報を保持する構造体
 */
struct LIGHT
{
    BOOL Enable;           ///< ライトの有効/無効フラグ
    BOOL Dummy[3];         ///< パディング用（ダミー）
    Vector4 Direction;     ///< 光の方向
    Color Diffuse;         ///< 拡散光の色
    Color Ambient;         ///< 環境光の色
};

/**
 * @struct SUBSET
 * @brief メッシュのサブセット（マテリアル毎）情報を保持する構造体
 */
struct SUBSET {
    std::string MeshName;
    std::string MtrlName;      ///< マテリアル名
    unsigned int IndexNum = 0; ///< インデックス数
    unsigned int VertexNum = 0;///< 頂点数
    unsigned int IndexBase = 0;///< 開始インデックス
    unsigned int VertexBase = 0;///< 頂点ベース
    unsigned int MaterialIdx = 0;///< マテリアルインデックス
};

/**
 * @enum EBlendState
 * @brief ブレンドステートの種類
 */
enum EBlendState {
    BS_NONE = 0,      ///< 半透明合成無し
    BS_ALPHABLEND,    ///< 半透明合成
    BS_ADDITIVE,      ///< 加算合成
    BS_SUBTRACTION,   ///< 減算合成
    MAX_BLENDSTATE    ///< ブレンドステートの最大値
};

/**
 * @struct CBBoneCombMatrix
 * @brief ボーンコンビネーション行列を保持する構造体
 * @date 20240713
 */
// 物理・衣装ボーンを含むPMXモデル用。400本では脚ボーンが範囲外になる場合がある。
constexpr int MAX_BONE = 800;
struct CBBoneCombMatrix {
    DirectX::XMFLOAT4X4 BoneCombMtx[MAX_BONE];  ///< ボーンコンビネーション行列の配列
};

/**
 * @class Renderer
 * @brief DirectXレンダリング処理を管理するレンダラクラス
 *
 * このクラスは、Direct3Dデバイス、コンテキスト、スワップチェーンなどの管理と、
 * レンダリング処理の初期化、開始、終了などの機能を提供します。
 */
class Renderer : NonCopyable
{
private:
    static D3D_FEATURE_LEVEL m_FeatureLevel;

    static ComPtr<ID3D11Device> m_Device;
    static ComPtr<ID3D11DeviceContext> m_DeviceContext;
    static ComPtr<IDXGISwapChain> m_SwapChain;
    // フリップ方式のとき、次のフレームを描き始めてよくなったら合図が来る(SetMaximumFrameLatency)。
    static HANDLE m_FrameLatencyWaitable;
    static bool m_FlipModel;
    // Present の垂直同期(0で待たない)。
    static UINT m_SyncInterval;
    // ティアリング許可(垂直同期を外して窓のまま上限なしに回すため)。
    static bool m_AllowTearing;
    static ComPtr<ID3D11RenderTargetView> m_RenderTargetView;
    static ComPtr<ID3D11DepthStencilView> m_DepthStencilView;

    static ComPtr<ID3D11Buffer> m_WorldBuffer;
    static Matrix4x4 m_currentWorldMatrix;
    static ComPtr<ID3D11Buffer> m_ViewBuffer;
    static ComPtr<ID3D11Buffer> m_ProjectionBuffer;
    static ComPtr<ID3D11Buffer> m_MaterialBuffer;
    static ComPtr<ID3D11Buffer> m_LightBuffer;

    static ComPtr<ID3D11DepthStencilState> m_DepthStateEnable;
    static ComPtr<ID3D11DepthStencilState> m_DepthStateDisable;

    static ComPtr<ID3D11BlendState> m_BlendState[MAX_BLENDSTATE];
    static ComPtr<ID3D11BlendState> m_BlendStateATC;

    static LIGHT m_Light;

    // --- シャドウマッピング用 ---
    // 平行光源から見た深度を書き込むテクスチャ。本描画では各ピクセルを
    // ライト空間へ変換し、この深度と比較して遮蔽を判定する。
    static ComPtr<ID3D11Texture2D> m_ShadowTexture;
    static ComPtr<ID3D11DepthStencilView> m_ShadowDSV;
    static ComPtr<ID3D11ShaderResourceView> m_ShadowSRV;
    static ComPtr<ID3D11SamplerState> m_ShadowSampler;
    static ComPtr<ID3D11Buffer> m_ShadowBuffer;
    static ComPtr<ID3D11RasterizerState> m_ShadowRasterizer;
    // キャラクターの一時的な色変化(被弾フラッシュなど)用。
    static ComPtr<ID3D11Buffer> m_TintBuffer;
    // フレームの終わり(UIを描いた後)に保存するPNGの保存先。空なら保存しない。
    static std::wstring m_PendingFrameEndPng;
public:
    static void Init();
    static void Dispose();
    static void Begin();
    static void End();
    // フレームの頭で呼ぶ。表示待ちの絵が溜まりすぎないよう、次の絵を描いてよくなるまで待つ。
    static void WaitForNextFrame();
    static bool IsFlipModel() { return m_FlipModel; }
    // 撮影・調整用。いまのバックバッファをPNGで保存する(Presentの前に呼ぶ)。
    // 画面を撮るのではなくゲーム自身が描いた絵を書き出すので、ウィンドウが
    // 他のウィンドウの後ろにあっても撮れる(前面へ出してフォーカスを奪わずに済む)。
    static bool SaveBackBufferPng(const wchar_t* path);
    // SaveBackBufferPng と同じだが、保存をこのフレームの End(UIを描き終えた後)まで遅らせる。
    // 体力バーなどのUIも写った絵が欲しいときに使う。
    static void SaveBackBufferPngAtFrameEnd(const wchar_t* path) { m_PendingFrameEndPng = path; }
    static void RestoreMainRenderTarget();
    static void SetDepthEnable(bool Enable);
    static void SetDepthAllwaysWrite();
    static void SetATCEnable(bool Enable);
    static void SetWorldViewProjection2D();
    static void SetWorldMatrix(Matrix4x4* WorldMatrix);
    static Matrix4x4 GetWorldMatrix() { return m_currentWorldMatrix; }
    static void SetViewMatrix(Matrix4x4* ViewMatrix);
    static void SetProjectionMatrix(Matrix4x4* ProjectionMatrix);
    static void SetMaterial(MATERIAL Material);
    static void SetLight(LIGHT Light);
    static ID3D11Device* GetDevice(void) { return m_Device.Get(); }
    static ID3D11DeviceContext* GetDeviceContext(void) { return m_DeviceContext.Get(); }
    static void SetBlendState(int nBlendState);
    static IDXGISwapChain* GetSwapChain() { return m_SwapChain.Get(); }
    // 本描画の描画先。別の描画先へ切り替えて本描画の深度を読むポストエフェクトで使う。
    static ID3D11RenderTargetView* GetMainRenderTargetView() { return m_RenderTargetView.Get(); }
    static ID3D11DepthStencilView* GetMainDepthStencilView() { return m_DepthStencilView.Get(); }
    static void ClearDepthBuffer() {
        m_DeviceContext->ClearDepthStencilView(m_DepthStencilView.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);
    }
    static void DisableCulling(bool cullflag = false);
    static void SetFillMode(D3D11_FILL_MODE FillMode);

    static LIGHT GetLight();

    // --- シャドウマッピング ---
    /** シャドウマップの解像度。影の輪郭の細かさと描画負荷のバランスで決める。 */
    static constexpr UINT SHADOW_MAP_SIZE = 2048;

    /**
     * @brief 影の描画先(深度テクスチャ)へ切り替える。
     * @details 以降のDrawはライトから見た深度だけを書き込む。
     *          呼び出し側は深度専用シェーダーを設定してから描画すること。
     */
    static void BeginShadowPass();

    /**
     * @brief 通常の描画先へ戻し、書き込んだ影テクスチャを参照用に割り当てる。
     */
    static void EndShadowPass();

    /**
     * @brief ライトから見たビュー射影行列を設定する。
     * @param lightViewProjection 影の生成と参照の両方で使う行列。
     * @param enabled 影を有効にするか。falseなら本描画で影を落とさない。
     * @param normalOffset キャラクターが影を調べる位置を法線の向きへずらす量(ワールド単位)。
     *        斜めの面に出る縞(シャドウアクネ)を消すため。シャドウマップ1テクセルの大きさ程度にする。
     */
    static void SetLightViewProjection(const Matrix4x4& lightViewProjection, bool enabled, float normalOffset = 0.0f);

    /**
     * @brief キャラクターへ加算する色を設定する(被弾フラッシュなど)。
     * @param color 加算する色。wに強さを入れる(0で無効)。
     * @details メッシュのマテリアルはサブセットごとに設定されるため、
     *          描画前にマテリアルを差し替える方法では上書きされてしまう。
     *          描画するキャラクターごとに設定し、描画後は0へ戻すこと。
     */
    static void SetCharacterTint(const Vector4& color);
};
