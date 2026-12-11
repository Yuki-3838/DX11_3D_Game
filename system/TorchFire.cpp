//----------------------------------------------------------------------------
//! @file   TorchFire.cpp
//! @brief  松明の炎の動く画像と、炎から舞い上がる火の粉の計算
//----------------------------------------------------------------------------
#include "TorchFire.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace
{
    constexpr float STEP_SECONDS = 1.0f / 60.0f;    //!< 熱を1段運ぶ間隔（秒）
    constexpr int MAX_STEPS_PER_FRAME = 4;          //!< 1フレームで運ぶ段の数の上限。止まった後に一気に進めないため
    constexpr int WARM_UP_STEPS = 150;              //!< Init で先に運んでおく段の数。最初のフレームから燃え上がった炎にするため

    constexpr float BASE_HALF_WIDTH = 11.0f;        //!< 根元で熱を入れる幅の半分（格子の数）
    constexpr float NARROWING = 0.02f;              //!< 上へ運ぶたびに中心へ寄せる割合。炎の先を細くする
    constexpr float BASE_COOLING = 0.005f;          //!< 1段運ぶたびに必ず下げる熱
    constexpr float EXTRA_COOLING = 0.045f;          //!< 冷やし方のむらで加える熱の下げ幅の最大

    //--------------------------------------------------------------
    //! 熱と色の対応の1点
    //--------------------------------------------------------------
    struct FireKey
    {
        float heat;     //!< 熱（0〜1）
        Vector3 rgb;    //!< 色
    };

    //! 熱の低い順に並べた、熱と色の対応。冷えた炎の先は暗い赤、根元の芯は白に近い黄色
    const FireKey FIRE_KEYS[] = {
        { 0.00f, Vector3(0.00f, 0.00f, 0.00f) },
        { 0.18f, Vector3(0.45f, 0.05f, 0.01f) },
        { 0.38f, Vector3(0.95f, 0.30f, 0.04f) },
        { 0.58f, Vector3(1.00f, 0.58f, 0.14f) },
        { 0.78f, Vector3(1.00f, 0.82f, 0.40f) },
        { 1.00f, Vector3(1.00f, 0.96f, 0.80f) },
    };

    //----------------------------------------------------------------------------
    //! 熱から炎の色を求める
    //! @param  [in] heat 熱（0〜1）
    //! @return 炎の色
    //----------------------------------------------------------------------------
    Vector3 FireColor(float heat)
    {
        for (size_t i = 1; i < std::size(FIRE_KEYS); ++i)
        {
            if (heat <= FIRE_KEYS[i].heat)
            {
                const FireKey& low = FIRE_KEYS[i - 1];
                const FireKey& high = FIRE_KEYS[i];
                const float t = (heat - low.heat) / (high.heat - low.heat);
                return low.rgb + (high.rgb - low.rgb) * t;
            }
        }
        return FIRE_KEYS[std::size(FIRE_KEYS) - 1].rgb;
    }

    //----------------------------------------------------------------------------
    //! 0〜1 の値を 0〜255 の値へ変える
    //----------------------------------------------------------------------------
    uint8_t ToByte(float value)
    {
        return static_cast<uint8_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f);
    }
}    // namespace

//----------------------------------------------------------------------------
//! 炎の画像を作り、炎が燃え上がった状態まで計算を進めておく
//----------------------------------------------------------------------------
bool TorchFire::Init(uint32_t seed)
{
    m_random.seed(seed);
    m_heat.assign(static_cast<size_t>(WIDTH * HEIGHT), 0.0f);
    m_next.assign(m_heat.size(), 0.0f);
    m_pixels.assign(m_heat.size() * 4, 0);
    m_embers.clear();
    m_timeSeconds = static_cast<float>(seed % 97u) * 0.37f;
    m_stepSeconds = 0.0f;
    m_emberSeconds = 0.0f;
    m_coolingScroll = 0;

    // 冷やし方のむらは、乱数を何度かぼかして滑らかにし、0〜1 へ広げ直す。上下と左右はつながるようにぼかす
    m_cooling.resize(static_cast<size_t>(WIDTH * COOLING_HEIGHT));
    for (float& value : m_cooling)
        value = Random();
    std::vector<float> blurred(m_cooling.size());
    for (int pass = 0; pass < 2; ++pass)
    {
        for (int y = 0; y < COOLING_HEIGHT; ++y)
        {
            for (int x = 0; x < WIDTH; ++x)
            {
                float sum = 0.0f;
                for (int dy = -1; dy <= 1; ++dy)
                {
                    for (int dx = -1; dx <= 1; ++dx)
                    {
                        const int sy = (y + dy + COOLING_HEIGHT) % COOLING_HEIGHT;
                        const int sx = (x + dx + WIDTH) % WIDTH;
                        sum += m_cooling[static_cast<size_t>(sy * WIDTH + sx)];
                    }
                }
                blurred[static_cast<size_t>(y * WIDTH + x)] = sum / 9.0f;
            }
        }
        m_cooling.swap(blurred);
    }
    const auto [lowest, highest] = std::minmax_element(m_cooling.begin(), m_cooling.end());
    const float low = *lowest;
    const float range = std::max(*highest - low, 0.0001f);
    for (float& value : m_cooling)
        value = (value - low) / range;

    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = static_cast<UINT>(WIDTH);
    desc.Height = static_cast<UINT>(HEIGHT);
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    ID3D11Device* device = Renderer::GetDevice();
    if (FAILED(device->CreateTexture2D(&desc, nullptr, m_textureResource.ReleaseAndGetAddressOf())))
        return false;
    if (FAILED(device->CreateShaderResourceView(m_textureResource.Get(), nullptr, m_texture.ReleaseAndGetAddressOf())))
        return false;

    for (int i = 0; i < WARM_UP_STEPS; ++i)
    {
        m_timeSeconds += STEP_SECONDS;
        Step();
    }
    Upload();
    return true;
}

//----------------------------------------------------------------------------
//! 画像を解放する
//----------------------------------------------------------------------------
void TorchFire::Dispose()
{
    m_texture.Reset();
    m_textureResource.Reset();
    m_embers.clear();
}

//----------------------------------------------------------------------------
//! 炎と火の粉を進め、炎の画像を書き換える
//----------------------------------------------------------------------------
void TorchFire::Update(float deltaSeconds)
{
    if (!m_texture)
        return;
    m_timeSeconds += deltaSeconds;
    m_stepSeconds += deltaSeconds;
    int steps = 0;
    while (m_stepSeconds >= STEP_SECONDS && steps < MAX_STEPS_PER_FRAME)
    {
        Step();
        m_stepSeconds -= STEP_SECONDS;
        ++steps;
    }
    m_stepSeconds = std::min(m_stepSeconds, STEP_SECONDS);
    if (steps > 0)
        Upload();
    UpdateEmbers(deltaSeconds);
}

//----------------------------------------------------------------------------
//! 熱を1段だけ上へ運ぶ
//----------------------------------------------------------------------------
void TorchFire::Step()
{
    const float center = static_cast<float>(WIDTH - 1) * 0.5f;

    // 根元の2段に熱を入れる。中央ほど熱く、毎回少しずつ変える
    for (int y = HEIGHT - 2; y < HEIGHT; ++y)
    {
        for (int x = 0; x < WIDTH; ++x)
        {
            const float d = (static_cast<float>(x) - center) / BASE_HALF_WIDTH;
            const float profile = std::max(0.0f, 1.0f - d * d);
            m_heat[static_cast<size_t>(y * WIDTH + x)] = profile * (0.62f + 0.38f * Random());
        }
    }

    // 部屋の空気の流れで炎が左右へなびく量。周期の違う揺れと乱数を重ね、1段ごとに少しずつずらす
    const float sway = 0.20f * std::sin(m_timeSeconds * 2.3f) + 0.12f * std::sin(m_timeSeconds * 5.7f + 1.3f) +
        0.25f * (Random() - 0.5f);

    // 横の位置の熱を、間の格子から線形に補間して読む。格子の外は熱が無いとみなす
    const auto sample = [this](int y, float x) {
        const int left = static_cast<int>(std::floor(x));
        const float t = x - static_cast<float>(left);
        const auto at = [this, y](int column) {
            return (column < 0 || column >= WIDTH) ? 0.0f : m_heat[static_cast<size_t>(y * WIDTH + column)];
        };
        return at(left) * (1.0f - t) + at(left + 1) * t;
    };

    for (int y = 0; y < HEIGHT - 2; ++y)
    {
        const int coolingRow = (y + m_coolingScroll) % COOLING_HEIGHT;
        for (int x = 0; x < WIDTH; ++x)
        {
            // 中心から少し外側の熱を運ぶことで、上へ行くほど炎が中心へ寄って細くなる
            const float sx = static_cast<float>(x) + (static_cast<float>(x) - center) * NARROWING + sway;
            const float spread = (sample(y + 1, sx - 1.0f) + sample(y + 1, sx) + sample(y + 1, sx + 1.0f) + sample(y + 2, sx)) * 0.25f;
            const float noise = m_cooling[static_cast<size_t>(coolingRow * WIDTH + x)];
            const float cooling = BASE_COOLING + EXTRA_COOLING * noise * noise;
            m_next[static_cast<size_t>(y * WIDTH + x)] = std::max(0.0f, spread - cooling);
        }
    }
    std::copy(m_heat.begin() + (HEIGHT - 2) * WIDTH, m_heat.end(), m_next.begin() + (HEIGHT - 2) * WIDTH);
    m_heat.swap(m_next);

    // 冷やし方のむらを、炎と一緒に1段上へ流す
    m_coolingScroll = (m_coolingScroll + 1) % COOLING_HEIGHT;
}

//----------------------------------------------------------------------------
//! 熱を色へ変えて画像へ書き込む
//----------------------------------------------------------------------------
void TorchFire::Upload()
{
    for (int y = 0; y < HEIGHT; ++y)
    {
        for (int x = 0; x < WIDTH; ++x)
        {
            // 画像の縁の1列は空にし、四角形の縁で炎が切れて見えないようにする
            const bool edge = (x == 0 || x == WIDTH - 1 || y == 0 || y == HEIGHT - 1);
            const float heat = edge ? 0.0f : m_heat[static_cast<size_t>(y * WIDTH + x)];
            const Vector3 rgb = FireColor(heat);
            const float t = std::clamp((heat - 0.04f) / 0.31f, 0.0f, 1.0f);
            const float alpha = t * t * (3.0f - 2.0f * t);
            uint8_t* pixel = &m_pixels[static_cast<size_t>(y * WIDTH + x) * 4];
            pixel[0] = ToByte(rgb.z);
            pixel[1] = ToByte(rgb.y);
            pixel[2] = ToByte(rgb.x);
            pixel[3] = ToByte(alpha);
        }
    }
    Renderer::GetDeviceContext()->UpdateSubresource(m_textureResource.Get(), 0, nullptr, m_pixels.data(),
        static_cast<UINT>(WIDTH * 4), 0);
}

//----------------------------------------------------------------------------
//! 火の粉を生み、進め、寿命の過ぎたものを消す
//----------------------------------------------------------------------------
void TorchFire::UpdateEmbers(float deltaSeconds)
{
    m_emberSeconds -= deltaSeconds;
    while (m_emberSeconds <= 0.0f)
    {
        // 火の粉は炎の中ほどから生まれ、上へ舞い上がりながら左右へふらつく
        Ember ember;
        ember.offset = Vector3((Random() - 0.5f) * 0.7f, 0.8f + Random() * 1.2f, (Random() - 0.5f) * 0.4f);
        ember.velocity = Vector3((Random() - 0.5f) * 1.2f, 2.5f + Random() * 3.0f, (Random() - 0.5f) * 0.6f);
        ember.life = 0.5f + Random() * 1.0f;
        ember.size = 0.07f + Random() * 0.07f;
        m_embers.push_back(ember);
        m_emberSeconds += 0.06f + Random() * 0.28f;
    }
    for (Ember& ember : m_embers)
    {
        ember.velocity.x += (Random() - 0.5f) * 9.0f * deltaSeconds;
        ember.velocity.z += (Random() - 0.5f) * 4.0f * deltaSeconds;
        ember.velocity.y *= std::max(0.0f, 1.0f - 0.7f * deltaSeconds);
        ember.offset += ember.velocity * deltaSeconds;
        ember.age += deltaSeconds;
    }
    m_embers.erase(std::remove_if(m_embers.begin(), m_embers.end(),
        [](const Ember& ember) { return ember.age >= ember.life; }), m_embers.end());
}
