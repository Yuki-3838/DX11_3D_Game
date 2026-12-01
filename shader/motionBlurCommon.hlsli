//----------------------------------------------------------------------------
//! @file   motionBlurCommon.hlsli
//! @brief  キャラクターのモーションブラーの各シェーダーで共有する定数バッファーと、速度バッファーへ書き込む頂点データの構造体
//----------------------------------------------------------------------------

//============================================================================
//! @name 定数バッファー
//============================================================================
//!@{

//! [b9 ]: system/MotionBlur.cpp で、system/renderer.h の CBBoneCombMatrix の値が書き込まれる定数バッファー
//! 配列の大きさの MAX_BONE は common.hlsl で定義されるため、common.hlsl を先に include したファイルでだけ宣言される
#ifdef MAX_BONE
cbuffer MotionBlurPreviousBones : register(b9)
{
    //! 前のフレームのボーンごとの変換行列。転置済み
    matrix PreviousBoneMatrix[MAX_BONE];
};
#endif

//! [b10]: system/MotionBlur.cpp の MotionBlurParams の値が書き込まれる定数バッファー
cbuffer MotionBlurParams : register(b10)
{
    //! 前のフレームのワールド行列。カメラの追従による移動は打ち消し済み。転置済み
    matrix PreviousWorld;

    float2 ViewportSize;    //!< 画面の大きさ (ピクセル)

    //! フレーム間の移動量のうち、ブラーの片側の長さにする割合
    float BlurStrength;

    float MaxBlurRadius;    //!< ブラーの片側の長さの上限 (ピクセル)
    int TileSize;           //!< 速度のタイルの1辺 (ピクセル)
    int DebugView;          //!< 0 以外で速度を色で表示する
    int2 ParamsPadding;     //!< (未使用) Padding に対応
};

//!@}

//--------------------------------------------------------------
//! 速度バッファーへ書き込む描画の、頂点ステージからピクセルステージへ渡す頂点データ
//--------------------------------------------------------------
struct VELOCITY_PS_IN
{
    float4 Position : SV_POSITION;        //!< 今のフレームのクリップ空間の位置
    float4 CurrentClip : TEXCOORD0;       //!< 除算前で読み出す Position の複製
    float4 PreviousClip : TEXCOORD1;      //!< 前のフレームのクリップ空間の位置
};
