//----------------------------------------------------------------------------
//! @file   GuildOutdoor.h
//! @brief  ギルドの扉の外に広がる、町の通りと草原と山の景色
//----------------------------------------------------------------------------
#pragma once

#include "CIndexBuffer.h"
#include "CMaterial.h"
#include "CShader.h"
#include "CVertexBuffer.h"
#include "renderer.h"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>
#include <wrl/client.h>

//============================================================================
//! ギルドの扉の外の景色
//! @detail 扉からまっすぐ外へ土の道を延ばし、道の両側に家を並べます。町を抜けた先は草原で、木と柵を置き、
//!         遠くに丘と山の稜線、上に昼の空と雲を置きます。
//!         昼の光の向きと遠くほど白く霞む色は、頂点の色へ焼き込みます。描画は面の向きによる明暗を付けないシェーダーで行います。
//!         形は Init で1回だけ作り、ワールド座標のまま頂点バッファーへ入れます。
//============================================================================
class GuildOutdoor
{
public:
    //--------------------------------------------------------------
    //! @name 初期化と解放
    //--------------------------------------------------------------
    //!@{

    //  景色の形を作り、画像を読み込む
    //! @param [in] doorway 扉の敷居の中心（ワールド座標）。外は -X の向き
    void Init(const Vector3& doorway);

    //  頂点バッファーと画像を解放する
    void Dispose();

    //!@}
    //--------------------------------------------------------------
    //! @name 描画
    //--------------------------------------------------------------
    //!@{

    //  景色を描く
    //! @detail 部屋の壁を描いた後に呼びます。壁に隠れない扉の所だけが見えます。
    //!         描いた後は、裏面のカリングと半透明合成と深度の比較を元へ戻します。
    void Draw();

    //!@}

private:
    //--------------------------------------------------------------
    //! 貼る画像ごとにまとめた形
    //--------------------------------------------------------------
    enum class Surface
    {
        Plain,      //!< 画像を貼らず頂点の色だけで描く。空、雲、山、丘、木、窓、柵
        Grass,      //!< 草の地面
        Road,       //!< 土の道。縁を透かして草へなじませる
        Plaster,    //!< 漆喰の家の壁
        Logs,       //!< 丸太の家の壁
        Roof,       //!< 屋根の板
        Wood,       //!< 家の扉と鎧戸
        Count       //!< 種類の数
    };

    //--------------------------------------------------------------
    //! 1種類の画像を貼る形の頂点とバッファー
    //--------------------------------------------------------------
    struct Batch
    {
        std::vector<VERTEX_3D> vertices;                                //!< 作っている途中の頂点。バッファーへ入れた後は空にする
        std::vector<unsigned int> indices;                              //!< 作っている途中のインデックス
        CVertexBuffer<VERTEX_3D> vertexBuffer;
        CIndexBuffer indexBuffer;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> texture;       //!< 貼る画像。Plain では空
        unsigned int indexCount = 0;                                    //!< 描くインデックスの数
    };

    //--------------------------------------------------------------
    //! @name 形を作る
    //--------------------------------------------------------------
    //!@{

    //  扉から外へ向かう距離と横の位置と高さから、ワールド座標を返す
    //! @param  [in] out  扉から外へ向かう距離
    //! @param  [in] y    高さ
    //! @param  [in] side 扉から見て横の位置。+Z の向き
    //! @return ワールド座標
    Vector3 Place(float out, float y, float side) const;

    //  日の光の向きと遠くの霞みを焼き込んだ頂点の色を返す
    //! @param  [in] base     日なたでの色
    //! @param  [in] normal   面の向き
    //! @param  [in] position 頂点の位置（ワールド座標）
    //! @param  [in] alpha    不透明度
    //! @return 頂点の色
    Color Shade(const Color& base, const Vector3& normal, const Vector3& position, float alpha = 1.0f) const;

    //  頂点を1つ加える
    //! @param  [in] surface  加える形の種類
    //! @param  [in] position 位置（ワールド座標）
    //! @param  [in] color    頂点の色
    //! @param  [in] uv       テクスチャ座標
    //! @return 加えた頂点の番号
    unsigned int AddVertex(Surface surface, const Vector3& position, const Color& color, const Vector2& uv);

    //  三角形を1枚加える
    //! @param [in] surface 加える形の種類
    //! @param [in] a, b, c 頂点の番号
    void AddTriangle(Surface surface, unsigned int a, unsigned int b, unsigned int c);

    //  4つの角で囲んだ面を加える。角は面を一周する順に並べる
    //! @param [in] surface    加える形の種類
    //! @param [in] corners    4つの角（ワールド座標）
    //! @param [in] normal     面の外向き。日の光の当たり方に使う
    //! @param [in] base       日なたでの色
    //! @param [in] uvs        4つの角のテクスチャ座標
    void AddFace(Surface surface, const std::array<Vector3, 4>& corners, const Vector3& normal, const Color& base,
        const std::array<Vector2, 4>& uvs);

    //  軸に沿った箱を加える。底の面は作らない
    //! @param [in] surface 加える形の種類
    //! @param [in] minimum 小さい側の角（ワールド座標）
    //! @param [in] maximum 大きい側の角（ワールド座標）
    //! @param [in] base    日なたでの色
    //! @param [in] tile    画像1枚を貼る大きさ（ワールドの単位）
    void AddBox(Surface surface, const Vector3& minimum, const Vector3& maximum, const Color& base, float tile);

    //  丸い塊を加える。木の葉の茂みに使う
    //! @param [in] center 中心（ワールド座標）
    //! @param [in] radius 半径。縦は少しつぶす
    //! @param [in] base   日なたでの色
    void AddBlob(const Vector3& center, float radius, const Color& base);

    //  空を加える。地平線は白っぽく、上ほど青くする
    void BuildSky();

    //  空に浮かぶ雲を加える
    void BuildClouds();

    //  遠くの山と、その手前の丘の稜線を加える
    void BuildRidges();

    //  草の地面と土の道を加える
    void BuildGround();

    //  道の両側に並ぶ家を加える
    void BuildTown();

    //  家を1軒加える
    //! @param [in] out       通りに沿った位置の、扉に近い側の端
    //! @param [in] width     通りに沿った幅
    //! @param [in] sideSign  通りのどちらの側か。+1 で +Z の側
    //! @param [in] front     通りに面した壁の、通りの中心からの距離
    //! @param [in] depth     通りから奥への長さ
    //! @param [in] height    壁の高さ
    //! @param [in] logs      true で丸太の壁、false で漆喰の壁に柱と梁
    //! @param [in] ridgeAlongStreet true で屋根の棟を通りに沿わせる
    void BuildHouse(float out, float width, float sideSign, float front, float depth, float height,
        bool logs, bool ridgeAlongStreet);

    //  町の外の草原に、木と道沿いの柵を加える
    void BuildCountryside();

    //  道の中心の横の位置を返す。町を抜けると緩く曲がる
    //! @param  [in] out 扉から外へ向かう距離
    //! @return 道の中心の横の位置
    static float RoadCenter(float out);

    //  0 以上 1 未満の乱数を返す。起動のたびに同じ並びになる
    float Random01();

    //  low 以上 high 未満の乱数を返す
    float RandomRange(float low, float high) { return low + (high - low) * Random01(); }

    //!@}

    //--------------------------------------------------------------
    //! @name 形と描画の資源
    //--------------------------------------------------------------
    //!@{

    std::array<std::unique_ptr<Batch>, static_cast<size_t>(Surface::Count)> m_batches;    //!< 画像ごとの形
    CShader m_shader;                       //!< 面の向きによる明暗を付けないシェーダー
    CMaterial m_material;                   //!< 頂点の色をそのまま出すマテリアル
    Vector3 m_doorway{};                    //!< 扉の敷居の中心（ワールド座標）
    uint32_t m_random = 0x9E3779B9u;        //!< 乱数の状態
    bool m_initialized = false;             //!< Init を終えたか

    //!@}
};
