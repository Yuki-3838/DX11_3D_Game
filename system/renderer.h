//----------------------------------------------------------------------------
//! @file  renderer.h
//! @brief 描画で共有する頂点・マテリアル・ライト・ボーンの構造体と、Direct3D 11 の描画を管理する Renderer の宣言
//----------------------------------------------------------------------------
#pragma once

#include "CommonTypes.h"
#include "NonCopyable.h"
#include <d3d11.h>
#include <io.h>
#include <string>
#include <vector>
#include <wrl/client.h>

#pragma comment(lib,"d3d11.lib")

//--------------------------------------------------------------
//! 1つのボーンが1つの頂点へ与える影響
//--------------------------------------------------------------
struct WEIGHT {
    std::string bonename;   //!< 影響を与えるボーンの名前
    std::string meshname;   //!< 頂点が属するメッシュの名前
    float weight;           //!< 影響の重み。0〜1
    int vertexindex;        //!< メッシュの中の頂点の番号
};

//--------------------------------------------------------------
//! アニメーションで動かすボーン1本の情報
//--------------------------------------------------------------
struct BONE
{
    std::string bonename;          //!< ボーンの名前
    std::string meshname;          //!< ボーンが属するメッシュの名前
    std::string armaturename;      //!< アーマチュアの名前
    Matrix4x4 Matrix{};            //!< 親の変形まで含めた行列
    Matrix4x4 AnimationMatrix{};   //!< 親からの相対の変形だけの行列
    Matrix4x4 OffsetMatrix{};      //!< メッシュ空間からボーン空間への行列

    //! 定数バッファーのボーンの行列の配列 (CBBoneCombMatrix::BoneCombMtx) の添字
    int idx=0;

    //! このボーンが影響を与える頂点と重みの一覧
    std::vector<WEIGHT> weights;
};

//--------------------------------------------------------------
//! 3D描画の頂点
//! @detail 入力レイアウトとシェーダーの頂点入力の構造体と、メンバーの型と並び順を一致させてください。
//--------------------------------------------------------------
struct VERTEX_3D
{
    Vector3 Position;            //!< ローカル座標の位置
    Vector3 Normal;              //!< 法線
    Color Diffuse;               //!< 頂点カラー
    Vector2 TexCoord;            //!< テクスチャ座標
    int BoneIndex[4];            //!< 影響するボーンの番号。最大4本
    float BoneWeight[4];         //!< BoneIndex と同じ順のボーンの重み
};

//--------------------------------------------------------------
//! 定数バッファー (b3) へ書き込むマテリアル
//! @detail シェーダーの cbuffer と型と並び順を一致させ、大きさを16バイトの倍数にしてください。
//--------------------------------------------------------------
struct MATERIAL
{
    Color Ambient;         //!< 環境光に掛ける色
    Color Diffuse;         //!< 拡散反射の色
    Color Specular;        //!< 鏡面反射の色
    Color Emission;        //!< 発光の色
    float Shiness=0.0f;    //!< 鏡面反射の鋭さ
    BOOL TextureEnable=FALSE;    //!< TRUE でテクスチャの色を掛ける
    float Dummy[2]{};      //!< 大きさを16バイトの倍数にするための領域
};

//--------------------------------------------------------------
//! 定数バッファー (b4) へ書き込む平行光源
//! @detail シェーダーの cbuffer と型と並び順を一致させてください。
//--------------------------------------------------------------
struct LIGHT
{
    BOOL Enable;           //!< TRUE でライトを使う
    BOOL Dummy[3];         //!< Direction を16バイト境界に置くための領域
    Vector4 Direction;     //!< 光の進む向き。w は 0
    Color Diffuse;         //!< 光が当たる面に加える色
    Color Ambient;         //!< 全ての面に加える環境光の色
};

//--------------------------------------------------------------
//! メッシュの中で同じマテリアルを使う部分の範囲
//--------------------------------------------------------------
struct SUBSET {
    std::string MeshName;            //!< メッシュの名前
    std::string MtrlName;            //!< マテリアルの名前
    unsigned int IndexNum = 0;       //!< インデックスの数
    unsigned int VertexNum = 0;      //!< 頂点の数
    unsigned int IndexBase = 0;      //!< 最初のインデックスの位置
    unsigned int VertexBase = 0;     //!< インデックスに足す頂点の位置
    unsigned int MaterialIdx = 0;    //!< マテリアルの配列の添字
};

//--------------------------------------------------------------
//! Renderer::SetBlendState で選ぶ合成の種類
//--------------------------------------------------------------
enum EBlendState {
    BS_NONE = 0,      //!< 合成しない
    BS_ALPHABLEND,    //!< 半透明合成
    BS_ADDITIVE,      //!< 加算合成
    BS_SUBTRACTION,   //!< 減算合成
    MAX_BLENDSTATE    //!< 種類の数
};

//============================================================================
//! @name スキンメッシュのボーンの行列
//============================================================================
//!@{

//! 1つのモデルで扱えるボーンの数の上限。物理演算や衣装のボーンを含む PMX モデルでは 400 本で脚のボーンが範囲外になる場合がある
//! シェーダーの MAX_BONE と同じ値にする
constexpr int MAX_BONE = 800;

//--------------------------------------------------------------
//! 定数バッファー (b5) へ書き込むボーンの行列の配列
//--------------------------------------------------------------
struct CBBoneCombMatrix {
    //! 親の変形とオフセットまで含めたボーンの行列。BONE::idx を添字とし、転置して書き込む
    DirectX::XMFLOAT4X4 BoneCombMtx[MAX_BONE];
};

//!@}

//============================================================================
//! Direct3D 11 のデバイス、スワップチェーン、描画の状態、定数バッファーを管理するクラス
//! @detail 全てのメンバーが静的で、インスタンスを作らずに使います。
//============================================================================
class Renderer : NonCopyable
{
private:
    //--------------------------------------------------------------
    //! @name デバイスと画面の表示
    //--------------------------------------------------------------
    //!@{

    //! 作成したデバイスの機能レベル
    static D3D_FEATURE_LEVEL m_FeatureLevel;

    static ComPtr<ID3D11Device> m_Device;
    static ComPtr<ID3D11DeviceContext> m_DeviceContext;
    static ComPtr<IDXGISwapChain> m_SwapChain;

    //! フリップ方式のときに、次のフレームを描き始めてよくなったら合図される待機用のハンドル。SetMaximumFrameLatency の枚数で合図される
    static HANDLE m_FrameLatencyWaitable;

    static bool m_FlipModel;    //!< true でフリップ方式

    //! Present の垂直同期の間隔。0 で垂直同期を待たない
    static UINT m_SyncInterval;

    //! true でティアリングを許可する。垂直同期を外し、ウィンドウ表示のまま上限なしにフレームを回すため
    static bool m_AllowTearing;

    //! 本描画の描画先 (バックバッファー)
    static ComPtr<ID3D11RenderTargetView> m_RenderTargetView;

    //! 本描画の深度バッファー
    static ComPtr<ID3D11DepthStencilView> m_DepthStencilView;

    //!@}
    //--------------------------------------------------------------
    //! @name 変換と照明の定数バッファー
    //--------------------------------------------------------------
    //!@{

    //! b0 のワールド行列
    static ComPtr<ID3D11Buffer> m_WorldBuffer;

    //! 最後に設定したワールド行列
    static Matrix4x4 m_currentWorldMatrix;

    //! b1 のビュー行列
    static ComPtr<ID3D11Buffer> m_ViewBuffer;

    //! b2 の射影行列
    static ComPtr<ID3D11Buffer> m_ProjectionBuffer;

    //! b3 のマテリアル
    static ComPtr<ID3D11Buffer> m_MaterialBuffer;

    //! b4 のライト
    static ComPtr<ID3D11Buffer> m_LightBuffer;

    //!@}
    //--------------------------------------------------------------
    //! @name 深度とブレンドの状態
    //--------------------------------------------------------------
    //!@{

    //! 深度テストと深度の書き込みを行う状態
    static ComPtr<ID3D11DepthStencilState> m_DepthStateEnable;

    //! 深度テストも深度の書き込みも行わない状態
    static ComPtr<ID3D11DepthStencilState> m_DepthStateDisable;

    //! EBlendState の値を添字とする合成の状態
    static ComPtr<ID3D11BlendState> m_BlendState[MAX_BLENDSTATE];

    //! SetATCEnable で使う半透明合成の状態
    static ComPtr<ID3D11BlendState> m_BlendStateATC;

    //!@}

    static LIGHT m_Light;    //!< 最後に SetLight で設定したライト

    //--------------------------------------------------------------
    //! @name シャドウマッピング
    //--------------------------------------------------------------
    //!@{

    //! 平行光源から見た深度を書き込むテクスチャ。本描画では各ピクセルをライトの空間へ変換し、この深度と比べて遮られているかを判定する
    static ComPtr<ID3D11Texture2D> m_ShadowTexture;

    //! 影の描画で深度を書き込むためのビュー
    static ComPtr<ID3D11DepthStencilView> m_ShadowDSV;

    //! 本描画でスロット t1 から深度を読み出すためのビュー
    static ComPtr<ID3D11ShaderResourceView> m_ShadowSRV;

    //! スロット s1 に置く、深度を比較する比較サンプラー
    static ComPtr<ID3D11SamplerState> m_ShadowSampler;

    static ComPtr<ID3D11Buffer> m_ShadowBuffer;    //!< b7 の影の設定

    //! 影の描画で使う、深度バイアス付きで両面を描くラスタライザの状態
    static ComPtr<ID3D11RasterizerState> m_ShadowRasterizer;

    //!@}

    //! b8 のキャラクターへ加える色。被弾のフラッシュなどの一時的な色の変化に使う
    static ComPtr<ID3D11Buffer> m_TintBuffer;

    //! フレームの終わり (UI を描いた後) に保存する PNG のパス。空の場合は保存しない
    static std::wstring m_PendingFrameEndPng;
public:
    //--------------------------------------------------------------
    //! @name 初期化
    //--------------------------------------------------------------
    //!@{

    //  デバイス、スワップチェーン、描画先、描画の状態、定数バッファーを作成する
    static void Init();

    //  作成したリソースを解放する
    static void Dispose();

    //!@}
    //--------------------------------------------------------------
    //! @name フレームの開始と終了
    //--------------------------------------------------------------
    //!@{

    //  1フレームの描画を始める。描画先と深度バッファーを消去し、本描画の描画先を設定する
    static void Begin();

    //  1フレームの描画を終え、画面に表示する
    static void End();

    //  表示待ちのフレームが溜まりすぎないように、次のフレームを描いてよくなるまで待つ。フレームの最初に呼ぶ
    static void WaitForNextFrame();

    static bool IsFlipModel() { return m_FlipModel; }

    //!@}
    //--------------------------------------------------------------
    //! @name 画面の保存
    //--------------------------------------------------------------
    //!@{

    //  現在のバックバッファーを PNG で保存する。Present の前に呼ぶ
    //! @param  [in] path 保存先のパス
    //! @retval true  保存に成功
    //! @retval false 保存に失敗
    //! @detail 撮影と調整に使います。画面を撮影するのではなく描画結果を書き出すため、ウィンドウが他のウィンドウの後ろにあっても保存でき、前面へ出してフォーカスを移さずに済みます。
    static bool SaveBackBufferPng(const wchar_t* path);

    //  SaveBackBufferPng と同じ保存を、このフレームの End (UI を描き終えた後) まで遅らせる。体力バーなどの UI も写った画像を保存するときに使う
    //! @param [in] path 保存先のパス
    static void SaveBackBufferPngAtFrameEnd(const wchar_t* path) { m_PendingFrameEndPng = path; }

    //!@}

    //  本描画の描画先と、画面全体のビューポートを設定する
    static void RestoreMainRenderTarget();

    //  深度テストと深度の書き込みを、有効か無効に切り替える
    static void SetDepthEnable(bool Enable);

    //  手前の面があっても描き、深度も書き込む状態にする
    static void SetDepthAllwaysWrite();

    //  半透明合成のブレンドステートと、合成なしのブレンドステートを切り替える
    static void SetATCEnable(bool Enable);

    //  画面の左上を原点とし、1単位を1ピクセルとする2D描画用の行列を設定する
    static void SetWorldViewProjection2D();

    //  ワールド行列を定数バッファーへ書き込み、GetWorldMatrix で返す値として保持する
    static void SetWorldMatrix(Matrix4x4* WorldMatrix);

    static Matrix4x4 GetWorldMatrix() { return m_currentWorldMatrix; }

    //  ビュー行列を定数バッファーへ書き込む
    static void SetViewMatrix(Matrix4x4* ViewMatrix);

    //  射影行列を定数バッファーへ書き込む
    static void SetProjectionMatrix(Matrix4x4* ProjectionMatrix);

    //  マテリアルを定数バッファーへ書き込む
    static void SetMaterial(MATERIAL Material);

    //  ライトを定数バッファーへ書き込み、GetLight で返す値として保持する
    static void SetLight(LIGHT Light);

    static ID3D11Device* GetDevice(void) { return m_Device.Get(); }
    static ID3D11DeviceContext* GetDeviceContext(void) { return m_DeviceContext.Get(); }

    //  ブレンドステートを切り替える。範囲外の値は無視する
    //! @param [in] nBlendState EBlendState の値
    static void SetBlendState(int nBlendState);

    static IDXGISwapChain* GetSwapChain() { return m_SwapChain.Get(); }

    //  本描画の描画先を返す。別の描画先へ切り替えて本描画の深度を読み出すポストエフェクトで使う
    static ID3D11RenderTargetView* GetMainRenderTargetView() { return m_RenderTargetView.Get(); }

    //  本描画の深度バッファーを返す
    static ID3D11DepthStencilView* GetMainDepthStencilView() { return m_DepthStencilView.Get(); }

    //  本描画の深度バッファーだけを最も奥の深度で消去する
    static void ClearDepthBuffer() {
        m_DeviceContext->ClearDepthStencilView(m_DepthStencilView.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);
    }

    //  裏面カリングを有効か無効に切り替える。深度バイアスはなくなる
    //! @param [in] cullflag true で裏向きの面を描かない、false で両面を描く
    static void DisableCulling(bool cullflag = false);

    //  塗りつぶしとワイヤーフレームを切り替える。裏面カリングは有効になる
    //! @param [in] FillMode D3D11_FILL_SOLID か D3D11_FILL_WIREFRAME
    static void SetFillMode(D3D11_FILL_MODE FillMode);

    //  最後に SetLight で設定したライトを返す
    static LIGHT GetLight();

    //--------------------------------------------------------------
    //! @name 影の描画
    //--------------------------------------------------------------
    //!@{

    //! シャドウマップの1辺の解像度 (テクセル)。影の輪郭の細かさと描画の負荷のつり合いで選んだ値
    static constexpr UINT SHADOW_MAP_SIZE = 2048;

    //  影の描画先 (シャドウマップ) へ切り替える
    //! @detail 以降の描画では、ライトから見た深度だけが書き込まれます。呼び出し側で深度だけを書き込むシェーダーを設定してから描画してください。
    static void BeginShadowPass();

    //  本描画の描画先へ戻し、書き込んだシャドウマップを参照できるように設定する
    static void EndShadowPass();

    //  ライトから見たビュー射影行列と、影の参照の設定を書き込む
    //! @param  [in] lightViewProjection 影の生成と参照の両方で使う行列
    //! @param  [in] enabled             false の場合、本描画で影を落とさない
    //! @param  [in] normalOffset        キャラクターで影を調べる位置を法線の向きへずらす量 (ワールド単位)。シャドウマップの1テクセルの大きさ程度にする
    //! @detail normalOffset は、斜めの面に出る縞 (シャドウアクネ) を消すために使います。
    static void SetLightViewProjection(const Matrix4x4& lightViewProjection, bool enabled, float normalOffset = 0.0f);

    //!@}

    //  キャラクターへ加える色を設定する
    //! @param  [in] color 加える色。w に強さを入れ、0 で無効
    //! @detail 被弾のフラッシュなどに使います。メッシュのマテリアルはサブセットごとに設定されるため、描画の前にマテリアルを差し替える方法では上書きされます。
    //!         描画するキャラクターごとに設定し、描画した後は 0 へ戻してください。
    static void SetCharacterTint(const Vector4& color);
};
