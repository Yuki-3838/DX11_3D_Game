//----------------------------------------------------------------------------
//! @file   MotionBlur.h
//! @brief  キャラクターだけに掛けるモーションブラーのクラス
//----------------------------------------------------------------------------
#pragma once

#include <functional>
#include <memory>
#include <vector>
#include "BoneCombMatrix.h"
#include "CShader.h"
#include "commontypes.h"
#include "renderer.h"

//============================================================================
//! キャラクターだけに掛けるモーションブラーのクラス
//! @detail 1フレームの中で次の順に呼び出します。
//!           1. BeginVelocityPass で速度バッファを描画先にする
//!           2. DrawSkinned と DrawRigid でキャラクターをもう一度描画し、画面上の移動量を速度バッファへ書き込む
//!           3. Apply で速度バッファをもとに、今の画面へブラーを掛ける
//!         剣の軌跡・火花・UI をぼかさないように、キャラクターを描画した直後、それらを描画する前に呼び出してください。
//!         背景はぼかさないため、カメラを回しただけでキャラクターだけがぶれると不自然に見えます。
//!         そのため、カメラの動きは速度に含めません。プレイヤーを追うカメラの平行移動も打ち消すため、
//!         画面上でほぼ止まって見える走っているプレイヤーは、全身ではなく手足と剣だけがぶれます。
//============================================================================
class MotionBlur
{
public:
    //--------------------------------------------------------------
    //! @name 初期化
    //--------------------------------------------------------------
    //!@{

    //  シェーダーと描画先のテクスチャを作る
    //! @retval true  作成できた
    //! @retval false 作成に失敗した。以降の処理では何も描画しない
    //! @detail デバイスだけを使い、デバイスコンテキストを使わないため、描画とは別のスレッドから呼び出せます。
    bool Init();

    //  前のフレームの記録を破棄する。場面が切り替わった直後のように、前のフレームと比べられない場合に呼び出す
    //! @detail 次に描画するフレームにはブラーが掛かりません。
    void ResetHistory();

    //!@}
    //--------------------------------------------------------------
    //! @name ブラーの描画
    //--------------------------------------------------------------
    //!@{

    //  速度バッファを描画先にし、今の描画の状態を Apply で戻すために保存する
    //! @param [in] view         今のフレームのビュー行列
    //! @param [in] projection   今のフレームのプロジェクション行列
    //! @param [in] followAnchor カメラが追っている点。前のフレームからのこの点の移動分を速度から打ち消す
    void BeginVelocityPass(
        const Matrix4x4& view,
        const Matrix4x4& projection,
        const Vector3& followAnchor);

    //  ボーンで変形するメッシュを速度バッファへ描画する
    //! @param [in] trackId      前のフレームの記録を区別する番号。描画するものごとに毎フレーム同じ番号を使う
    //! @param [in] world        今のフレームのワールド行列
    //! @param [in] bones        今のフレームのボーン行列。描画の後、次のフレームのために記録される
    //! @param [in] doubleSided  true で裏向きの面も描画する。本描画で裏面カリングを無効にしたメッシュに指定する
    //! @param [in] drawGeometry メッシュを描画する処理。シェーダーと定数バッファは呼び出しの前に設定される
    void DrawSkinned(
        int trackId,
        const Matrix4x4& world,
        BoneCombMatrix& bones,
        bool doubleSided,
        const std::function<void()>& drawGeometry);

    //  ボーンを持たないもの (手に持つ剣など) を速度バッファへ描画する
    //! @param [in] trackId         前のフレームの記録を区別する番号。描画するものごとに毎フレーム同じ番号を使う
    //! @param [in] world           今のフレームのワールド行列
    //! @param [in] maxRadiusPixels ブラーの片側の長さの上限 (ピクセル)。細いものは長く伸ばすほど薄くなって見えなくなるため、全体の上限より短くできる
    //! @param [in] drawGeometry    メッシュを描画する処理。シェーダーと定数バッファは呼び出しの前に設定される
    void DrawRigid(
        int trackId,
        const Matrix4x4& world,
        float maxRadiusPixels,
        const std::function<void()>& drawGeometry);

    //  速度バッファをもとに今の画面へブラーを掛け、BeginVelocityPass で保存した描画の状態へ戻す
    void Apply();

    //!@}
    //--------------------------------------------------------------
    //! @name 調整値の受け渡し
    //--------------------------------------------------------------
    //!@{

    float GetStrength() const { return m_strength; }
    void SetStrength(float strength) { m_strength = strength; }
    bool IsDebugViewEnabled() const { return m_debugView; }
    void SetDebugViewEnabled(bool enabled) { m_debugView = enabled; }

    //!@}

private:
    //--------------------------------------------------------------
    //! 描画するもの1つ分の、前のフレームの記録
    //--------------------------------------------------------------
    struct Track
    {
        Matrix4x4 previousWorld{};    //!< 前のフレームのワールド行列
        bool valid = false;           //!< previousWorld と previousBones が前のフレームの値を持っているか

        //! 前のフレームのボーン行列。ボーンを持つもの (DrawSkinned) だけで使う
        std::unique_ptr<CBBoneCombMatrix> previousBones;

        //! previousBones を頂点シェーダーへ渡す定数バッファ。ボーンを持つもの (DrawSkinned) だけで使う
        ComPtr<ID3D11Buffer> previousBoneBuffer;
    };

    //  番号に対応する記録を返す。初めての番号の場合は記録を作る
    //! @param  [in] trackId 0 以上の番号
    //! @return 番号に対応する記録
    Track& GetTrack(int trackId);

    //  今のフレームの速度の計算に使う前のフレームのワールド行列を求める。カメラの追従の移動分は打ち消す
    //! @param  [in]  track       描画するものの記録
    //! @param  [in]  world       今のフレームのワールド行列
    //! @param  [out] outPrevious 前のフレームのワールド行列
    //! @retval true  前のフレームと比べられる
    //! @retval false 初回の描画や瞬間移動のため、前のフレームと比べられない
    bool ResolvePreviousWorld(const Track& track, const Matrix4x4& world, Matrix4x4& outPrevious) const;

    //  ブラーの定数バッファの値を書き込む
    //! @param [in] previousWorld   前のフレームのワールド行列
    //! @param [in] maxRadiusPixels ブラーの片側の長さの上限 (ピクセル)。GetMaxRadiusPixels を超える分は切り詰める
    void UploadParams(const Matrix4x4& previousWorld, float maxRadiusPixels);

    //  ブラーの片側の長さの上限 (ピクセル) を返す
    //! @return タイル2枚分の長さ。周囲のタイルまでしか探さないため、これより長いブラーは途切れる
    float GetMaxRadiusPixels() const { return static_cast<float>(m_tileSize * 2); }

    //--------------------------------------------------------------
    //! @name シェーダー
    //--------------------------------------------------------------
    //!@{

    CShader m_velocitySkinShader;
    CShader m_velocityRigidShader;
    ComPtr<ID3D11VertexShader> m_fullscreenVS;
    ComPtr<ID3D11PixelShader> m_tileMaxPS;
    ComPtr<ID3D11PixelShader> m_neighborMaxPS;
    ComPtr<ID3D11PixelShader> m_reconstructPS;

    //!@}
    //--------------------------------------------------------------
    //! @name ブラーの計算に使うテクスチャ
    //--------------------------------------------------------------
    //!@{

    //! 速度バッファ。rg はブラーの片側の長さ、b は深度。画面と同じ大きさ
    ComPtr<ID3D11RenderTargetView> m_velocityRTV;
    ComPtr<ID3D11ShaderResourceView> m_velocitySRV;

    //! タイルごとの最大の速度。1テクセルが1タイル
    ComPtr<ID3D11RenderTargetView> m_tileMaxRTV;
    ComPtr<ID3D11ShaderResourceView> m_tileMaxSRV;

    //! 周囲のタイルも含めた最大の速度。1テクセルが1タイル
    ComPtr<ID3D11RenderTargetView> m_neighborMaxRTV;
    ComPtr<ID3D11ShaderResourceView> m_neighborMaxSRV;

    //! ブラーを掛ける前の画面の複製。バックバッファは読み出しながら同時に書き込めないため、複製から読み出す
    ComPtr<ID3D11Texture2D> m_sceneTexture;
    ComPtr<ID3D11ShaderResourceView> m_sceneSRV;

    //!@}
    //--------------------------------------------------------------
    //! @name 描画の設定のオブジェクト
    //--------------------------------------------------------------
    //!@{

    ComPtr<ID3D11Buffer> m_paramsBuffer;
    ComPtr<ID3D11SamplerState> m_linearSampler;
    ComPtr<ID3D11DepthStencilState> m_velocityDepthState;
    ComPtr<ID3D11RasterizerState> m_velocityRasterizer;
    ComPtr<ID3D11RasterizerState> m_velocityDoubleSidedRasterizer;
    ComPtr<ID3D11RasterizerState> m_fullscreenRasterizer;

    //!@}
    //--------------------------------------------------------------
    //! @name BeginVelocityPass の時点の描画の状態
    //--------------------------------------------------------------
    //!@{

    ComPtr<ID3D11VertexShader> m_savedVS;
    ComPtr<ID3D11PixelShader> m_savedPS;
    ComPtr<ID3D11GeometryShader> m_savedGS;
    ComPtr<ID3D11InputLayout> m_savedLayout;
    ComPtr<ID3D11RasterizerState> m_savedRasterizer;
    ComPtr<ID3D11BlendState> m_savedBlendState;
    float m_savedBlendFactor[4]{};
    UINT m_savedBlendMask = 0xffffffff;

    //!@}
    //--------------------------------------------------------------
    //! @name 前のフレームとの比較
    //--------------------------------------------------------------
    //!@{

    std::vector<std::unique_ptr<Track>> m_tracks;    //!< trackId を添字とする記録
    Matrix4x4 m_viewProjection{};                    //!< 今のフレームのビュー行列とプロジェクション行列の積
    Vector3 m_previousAnchor{};                      //!< 前のフレームのカメラの追従点
    Vector3 m_followStep{};                          //!< 前のフレームからの追従点の移動。速度から打ち消す
    bool m_anchorValid = false;                      //!< m_previousAnchor が前のフレームの値を持っているか

    //!@}
    //--------------------------------------------------------------
    //! @name 画面とタイルの大きさ
    //--------------------------------------------------------------
    //!@{

    UINT m_width = 0;          //!< 画面の幅 (ピクセル)
    UINT m_height = 0;         //!< 画面の高さ (ピクセル)
    UINT m_tileSize = 16;      //!< タイル1辺の長さ (ピクセル)。Init で画面の高さから計算し直す
    UINT m_tileColumns = 0;    //!< 横に並ぶタイルの数
    UINT m_tileRows = 0;       //!< 縦に並ぶタイルの数

    //!@}

    //! ブラーの片側の長さ = 1フレームの移動量 × この値。0.5 でぼけ全体の長さが1フレームの移動量と同じになる
    //! 0.5 では尾を振るドラゴンの体の形が読み取れなくなるため、それより小さくする
    float m_strength = 0.35f;
    bool m_debugView = false;     //!< true で、ブラーの代わりに速度を色で表示する
    bool m_ready = false;         //!< Init に成功したか
    bool m_passActive = false;    //!< BeginVelocityPass から Apply までの間か
};
