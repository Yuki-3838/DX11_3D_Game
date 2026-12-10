//----------------------------------------------------------------------------
//! @file   TorchFire.h
//! @brief  松明の炎の動く画像と、炎から舞い上がる火の粉の計算
//----------------------------------------------------------------------------
#pragma once

#include "renderer.h"

#include <cstdint>
#include <random>
#include <vector>

//============================================================================
//! 松明の1本の炎
//! @detail 小さな格子の上で熱を下から上へ運び、上へ行くほど冷やして炎の形を作ります。
//!         冷やし方の強さには、炎と一緒に上へ流れるむらを付け、炎の先が何本もの舌のように分かれて揺れるようにします。
//!         熱は色へ変えて毎フレーム画像へ書き込み、画像は加算合成でカメラの側へ向けた四角形に貼って描きます。
//!         炎から舞い上がる火の粉の位置と寿命もここで進めます。
//============================================================================
class TorchFire
{
public:
    //--------------------------------------------------------------
    //! 炎から舞い上がる火の粉の1粒
    //--------------------------------------------------------------
    struct Ember
    {
        Vector3 offset{};      //!< 炎の根元からの位置
        Vector3 velocity{};    //!< 1秒あたりに進む距離
        float age = 0.0f;      //!< 生まれてからの経過時間（秒）
        float life = 1.0f;     //!< 消えるまでの時間（秒）
        float size = 0.1f;     //!< 大きさ（ワールドの単位）
    };

    //  炎の画像を作り、炎が燃え上がった状態まで計算を進めておく
    //! @param  [in] seed 揺れ方を炎ごとに変えるための値
    //! @retval true  画像の作成に成功
    //! @retval false 画像の作成に失敗
    bool Init(uint32_t seed);

    //  画像を解放する
    void Dispose();

    //  炎と火の粉を進め、炎の画像を書き換える
    //! @param [in] deltaSeconds 前のフレームからの経過時間（秒）
    void Update(float deltaSeconds);

    //  炎の画像を返す。上が炎の先、下が根元。色は加算合成で足す色、アルファは足す強さ
    ID3D11ShaderResourceView* GetTexture() const { return m_texture.Get(); }

    //  火の粉を返す
    const std::vector<Ember>& GetEmbers() const { return m_embers; }

private:
    static constexpr int WIDTH = 32;              //!< 格子の横の数
    static constexpr int HEIGHT = 64;             //!< 格子の縦の数
    static constexpr int COOLING_HEIGHT = 128;    //!< 冷やし方のむらの縦の数。炎の高さより長くし、繰り返しを目立たせない

    //  熱を1段だけ上へ運ぶ
    void Step();

    //  熱を色へ変えて画像へ書き込む
    void Upload();

    //  火の粉を生み、進め、寿命の過ぎたものを消す
    //! @param [in] deltaSeconds 前のフレームからの経過時間（秒）
    void UpdateEmbers(float deltaSeconds);

    //  0〜1 の乱数を返す
    float Random() { return m_distribution(m_random); }

    std::vector<float> m_heat;            //!< 格子の熱（0〜1）。行は上から下の順
    std::vector<float> m_next;            //!< 1段運んだ後の熱を書き込む先
    std::vector<float> m_cooling;         //!< 冷やし方のむら（0〜1）
    std::vector<uint8_t> m_pixels;        //!< 画像へ書き込む BGRA の値
    std::vector<Ember> m_embers;
    ComPtr<ID3D11Texture2D> m_textureResource;
    ComPtr<ID3D11ShaderResourceView> m_texture;
    std::mt19937 m_random;
    std::uniform_real_distribution<float> m_distribution{ 0.0f, 1.0f };
    float m_timeSeconds = 0.0f;       //!< Init からの経過時間（秒）
    float m_stepSeconds = 0.0f;       //!< まだ熱を運んでいない時間（秒）
    float m_emberSeconds = 0.0f;      //!< 次の火の粉が生まれるまでの時間（秒）
    int m_coolingScroll = 0;          //!< 冷やし方のむらを上へ流した段の数
};
