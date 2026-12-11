//----------------------------------------------------------------------------
//! @file  SoundManager.cpp
//! @brief waveOut による BGM と効果音の再生、音量の設定の保存の実装
//! @detail 効果音の waveOut の命令はドライバーの都合で数十ミリ秒止まることがあるため、
//!         ゲームのスレッドでは再生を依頼するだけにし、命令は専用の音のスレッドで出します。
//----------------------------------------------------------------------------
#include "SoundManager.h"

#include <Windows.h>
#include <mmsystem.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <functional>
#include <iomanip>
#include <string>
#include <utility>
#include <vector>
#include <thread>
#include <chrono>
#include <mutex>
#include <condition_variable>
#include <deque>

namespace
{
    //============================================================================
    //! @name 音声の形式と既定の音量
    //============================================================================
    //!@{

    constexpr int SAMPLE_RATE = 44100;    //!< 1秒あたりのサンプル数(Hz)
    constexpr int CHANNELS = 2;           //!< 左右の2チャンネル
    constexpr float PI_F = 3.14159265358979323846f;
    constexpr float BGM_MASTER_VOLUME = 0.42f;    //!< BGM の既定値
    constexpr float SFX_MASTER_VOLUME = 0.45f;    //!< 効果音の既定値

    //!@}

    //--------------------------------------------------------------
    //! BGM の出力先と、音量を掛けた後の音データ
    //--------------------------------------------------------------
    struct Voice
    {
        HWAVEOUT device = nullptr;
        WAVEHDR header{};
        std::vector<int16_t> samples;    //!< 左右交互の 16 ビットの PCM
        bool active = false;

        //! 鳴らしている音の見分け。途中で止めたい音だけを見分け、0 は区別しない
        int tag = 0;
    };

    //--------------------------------------------------------------
    //! 効果音の出力先
    //! @detail 出力先のデバイスは一度開いたら閉じずに使い回します。
    //!         鳴らすたびに waveOutOpen と waveOutClose を行うと、命中、回避、咆哮のたびに
    //!         ゲームの1フレームが数ミリ秒止まるためです。
    //--------------------------------------------------------------
    struct SfxVoice
    {
        HWAVEOUT device = nullptr;
        WAVEHDR header{};

        //! 鳴っているか。鳴り終わってまだ片付けていないものも含む
        bool active = false;

        int tag = 0;    //!< 鳴らしている音の見分け。0 は区別しない
    };

    //--------------------------------------------------------------
    //! 音量を掛けた後の効果音。音量が変わったときだけ作り直す
    //--------------------------------------------------------------
    struct ScaledSfx
    {
        //! 元の音データ。元の音データのアドレスで、作り直す対象を見分ける
        const std::vector<int16_t>* source = nullptr;

        float volume = -1.0f;    //!< 掛けた音量。-1 は未作成
        std::vector<int16_t> samples;
    };

    //! 途中で止めることがある効果音の見分け。咆哮の音に付ける
    constexpr int SFX_TAG_ENEMY_ROAR = 1;

    //--------------------------------------------------------------
    //! 流している BGM の曲
    //--------------------------------------------------------------
    enum class BgmTrack
    {
        None,     //!< 流していない
        Title,    //!< タイトル画面の曲
        Game,     //!< 戦闘の曲
    };

    //----------------------------------------------------------------------------
    //! 正弦波の値を求める
    //! @param  [in] frequency 周波数(Hz)
    //! @param  [in] time      曲の先頭からの時間(秒)
    //! @return -1〜1 の値
    //----------------------------------------------------------------------------
    float Tone(float frequency, float time)
    {
        return std::sinf(2.0f * PI_F * frequency * time);
    }

    //----------------------------------------------------------------------------
    //! 合成した信号の値を 16 ビットの PCM へ変換する
    //! @param  [in] value 合成した信号の値。1 を超えてもよい
    //! @return PCM のサンプル値
    //! @detail 音を重ねて 1 を超えた値をそのまま切り捨てると割れた音になるため、tanh で滑らかに丸めます。
    //!         最大値は 32767 より小さい 30000 に抑え、余裕を残します。
    //----------------------------------------------------------------------------
    int16_t ToPcm(float value)
    {
        const float limited = std::tanh(value * 1.25f);
        return static_cast<int16_t>(std::clamp(limited, -1.0f, 1.0f) * 30000.0f);
    }

    //----------------------------------------------------------------------------
    //! 時刻ごとの左右の値を返す関数から、指定した長さの PCM を作る
    //! @param  [in] durationSeconds 音の長さ(秒)
    //! @param  [in] generator       時刻(秒)を受け取り、左と右の信号の値の組を返す関数
    //! @return 左右交互に並べた 16 ビットの PCM
    //----------------------------------------------------------------------------
    std::vector<int16_t> GenerateAudio(
        float durationSeconds,
        const std::function<std::pair<float, float>(float)>& generator)
    {
        const size_t frameCount = static_cast<size_t>(durationSeconds * SAMPLE_RATE);
        std::vector<int16_t> samples(frameCount * CHANNELS);
        for (size_t frame = 0; frame < frameCount; ++frame)
        {
            const float time = static_cast<float>(frame) / SAMPLE_RATE;
            const auto [left, right] = generator(time);
            samples[frame * CHANNELS] = ToPcm(left);
            samples[frame * CHANNELS + 1] = ToPcm(right);
        }
        return samples;
    }

    //----------------------------------------------------------------------------
    //! タイトル画面の BGM を合成する
    //! @return 28 秒でループする PCM
    //! @detail 72 BPM で、4拍ごとに根音が変わる和音の持続音に、分散和音と低音を重ねます。
    //----------------------------------------------------------------------------
    std::vector<int16_t> MakeTitleBgm()
    {
        constexpr float duration = 28.0f;        // 曲の長さ(秒)
        constexpr float beat = 60.0f / 72.0f;    // 72 BPM の1拍の長さ(秒)
        // 4小節ぶんの根音の周波数(Hz)
        constexpr std::array<float, 4> roots = { 110.0f, 98.0f, 82.41f, 123.47f };

        return GenerateAudio(duration, [=](float time) {
            const int chordIndex = static_cast<int>(time / (beat * 4.0f)) % 4;
            const float root = roots[chordIndex];
            const float chordTime = std::fmod(time, beat * 4.0f);
            const int step = static_cast<int>(chordTime / beat);
            const float stepTime = std::fmod(chordTime, beat);
            const float arpeggioNote = root * (step % 2 == 0 ? 2.0f : 3.0f);
            const float noteEnvelope = std::exp(-stepTime * 5.0f);
            const float slowEnvelope = 0.72f + 0.28f * std::sinf(time * 0.48f);

            const float pad = Tone(root, time) * 0.050f +
                Tone(root * 1.5f, time) * 0.022f +
                Tone(root * 2.0f, time) * 0.016f;
            const float arpeggio = Tone(arpeggioNote, time) * 0.035f * noteEnvelope;
            const float bass = Tone(root * 0.5f, time) * 0.035f;
            const float signal = (pad + arpeggio + bass) * slowEnvelope;
            return std::make_pair(signal, signal * 0.96f);
        });
    }

    //----------------------------------------------------------------------------
    //! サンプルの番号から、-1〜1 の擬似乱数を求める
    //! @param  [in] index サンプルの番号
    //! @param  [in] seed  同じ番号から別の値の列を作るための値
    //! @return -1〜1 の値。同じ引数からは同じ値を返す
    //----------------------------------------------------------------------------
    float NoiseAt(uint32_t index, uint32_t seed)
    {
        uint32_t value = index * 747796405u + seed * 2891336453u;
        value = ((value >> ((value >> 28u) + 4u)) ^ value) * 277803737u;
        value = (value >> 22u) ^ value;
        return static_cast<float>(value & 0xFFFFu) / 32767.5f - 1.0f;
    }

    //----------------------------------------------------------------------------
    //! 依頼書へ判を押す音を合成する
    //! @return 0.4 秒の PCM
    //! @detail 木の台へ判を打ち付ける低い音に、紙を叩く短い雑音を重ねます。
    //!         低い音は打った瞬間に高く、すぐに低く下がる正弦波です。
    //----------------------------------------------------------------------------
    std::vector<int16_t> MakeStampSound()
    {
        return GenerateAudio(0.4f, [](float time) {
            const uint32_t index = static_cast<uint32_t>(time * SAMPLE_RATE);
            // 打った瞬間の 120Hz から 0.05 秒で 58Hz へ下がる低い音
            const float pitch = 58.0f + 62.0f * std::exp(-time * 60.0f);
            const float thump = std::sinf(2.0f * PI_F * pitch * time) * 0.95f * std::exp(-time * 26.0f);
            // 木の台が鳴る 340Hz の短い音
            const float knock = Tone(340.0f, time) * 0.22f * std::exp(-time * 70.0f);
            // 紙を叩く雑音。最初の 0.02 秒だけ鳴る
            const float slap = NoiseAt(index, 11u) * 0.38f * std::exp(-time * 160.0f);
            const float signal = thump + knock + slap;
            return std::make_pair(signal, signal * 0.97f);
        });
    }

    //----------------------------------------------------------------------------
    //! 掲示板から依頼書をはがす紙の音を合成する
    //! @return 0.55 秒の PCM
    //! @detail 雑音を1次のローパスフィルターで丸め、細かく揺らした音量で紙のこすれる音にします。
    //!         ローパスフィルターの前の値を残すため、関数オブジェクトの中に状態を持ちます。
    //----------------------------------------------------------------------------
    std::vector<int16_t> MakePaperSound()
    {
        float filteredLeft = 0.0f;     // ローパスフィルターの左の前の値
        float filteredRight = 0.0f;    // ローパスフィルターの右の前の値
        return GenerateAudio(0.55f, [filteredLeft, filteredRight](float time) mutable {
            const uint32_t index = static_cast<uint32_t>(time * SAMPLE_RATE);
            filteredLeft += (NoiseAt(index, 23u) - filteredLeft) * 0.35f;
            filteredRight += (NoiseAt(index, 37u) - filteredRight) * 0.35f;
            // 0.06 秒で立ち上がり、後半は小さくなる音量に、紙のこすれる細かい揺れを掛ける
            const float envelope = std::min(time / 0.06f, 1.0f) * std::exp(-time * 5.5f);
            const float flutter = 0.55f + 0.45f * std::fabs(std::sinf(time * 2.0f * PI_F * 23.0f));
            const float gain = 0.75f * envelope * flutter;
            return std::make_pair(filteredLeft * gain, filteredRight * gain);
        });
    }

    //----------------------------------------------------------------------------
    //! 戦闘の BGM を合成する。戦闘の BGM の WAV が読み込めない場合に使う
    //! @return 36 秒でループする PCM
    //! @detail 112 BPM の短調のループです。低音のパルス、裏拍、短い反復音を組み合わせ、
    //!         静かな持続音ではなく戦闘の曲として聞こえるようにします。
    //----------------------------------------------------------------------------
    std::vector<int16_t> MakeGameBgm()
    {
        constexpr float duration = 36.0f;         // 曲の長さ(秒)
        constexpr float beat = 60.0f / 112.0f;    // 112 BPM の1拍の長さ(秒)
        // 4小節ぶんの根音の周波数(Hz)
        constexpr std::array<float, 4> roots = { 73.42f, 65.41f, 55.0f, 61.74f };

        return GenerateAudio(duration, [=](float time) {
            const int chordIndex = static_cast<int>(time / (beat * 4.0f)) % 4;
            const float root = roots[chordIndex];
            const float barTime = std::fmod(time, beat * 4.0f);
            const int beatIndex = static_cast<int>(barTime / beat);
            const float beatTime = std::fmod(barTime, beat);
            const float halfBeat = beat * 0.5f;
            const float halfBeatTime = std::fmod(time, halfBeat);
            const int stepIndex = static_cast<int>(time / halfBeat) % 8;

            const float pad = Tone(root, time) * 0.045f +
                Tone(root * 1.1892f, time) * 0.026f +
                Tone(root * 1.4983f, time) * 0.030f;
            const float bass = Tone(root * 0.5f, time) * 0.105f;
            const float fifth = Tone(root * 1.4983f, time) * 0.045f;
            const float tension = Tone(root * 2.3784f, time) * 0.022f;

            const float kickEnvelope = std::exp(-beatTime * 22.0f);
            const float kick = Tone(52.0f - 17.0f * std::min(beatTime * 7.0f, 1.0f), time) *
                0.17f * kickEnvelope;
            const bool backbeat = beatIndex == 1 || beatIndex == 3;
            const float snareEnvelope = backbeat ? std::exp(-beatTime * 30.0f) : 0.0f;
            const float snareNoise = std::sinf(time * 913.0f) * std::sinf(time * 1777.0f);
            const float snare = snareNoise * 0.13f * snareEnvelope;
            const float hatNoise = std::sinf(time * 6211.0f) * std::sinf(time * 8713.0f);
            const float hat = hatNoise * 0.030f * std::exp(-halfBeatTime * 42.0f);

            const float noteEnvelope = std::exp(-halfBeatTime * 15.0f);
            constexpr std::array<int, 8> pattern = { 0, 2, 4, 2, 0, 3, 4, 2 };
            const float note = root * (pattern[stepIndex] == 0 ? 2.0f :
                pattern[stepIndex] == 2 ? 2.3784f :
                pattern[stepIndex] == 3 ? 2.9966f : 3.0f);
            const float ostinato = Tone(note, time) * 0.060f * noteEnvelope;
            const float leadGate = (beatIndex == 0 || beatIndex == 2) ? 1.0f : 0.0f;
            const float lead = Tone(root * 4.0f, time) * 0.028f *
                std::exp(-beatTime * 12.0f) * leadGate;

            const float signal = pad + bass + fifth + tension + kick + snare + hat +
                ostinato + lead;
            return std::make_pair(signal * 0.98f, signal * 0.90f + ostinato * 0.18f);
        });
    }

    //----------------------------------------------------------------------------
    //! WAV ファイルを読み込み、左右2チャンネルの PCM にする
    //! @param  [in] path 実行時の作業フォルダからの相対パス
    //! @return 左右交互に並べた 16 ビットの PCM。読み込めない形式の場合は空
    //! @detail 読み込めるのは 16 ビットの PCM で、サンプルレートが SAMPLE_RATE と同じものだけです。
    //!         1チャンネルの音は左右へ同じ値を入れます。
    //----------------------------------------------------------------------------
    std::vector<int16_t> LoadWaveFile(const char* path)
    {
        std::ifstream input(path, std::ios::binary);
        if (!input)
            return {};

        // RIFF のヘッダーで WAVE 形式のファイルであることを確かめる
        char riff[4]{};
        char wave[4]{};
        uint32_t riffSize = 0;
        input.read(riff, sizeof(riff));
        input.read(reinterpret_cast<char*>(&riffSize), sizeof(riffSize));
        input.read(wave, sizeof(wave));
        if (!input || riffSize < 4 || std::memcmp(riff, "RIFF", sizeof(riff)) != 0 ||
            std::memcmp(wave, "WAVE", sizeof(wave)) != 0)
            return {};

        uint16_t audioFormat = 0;
        uint16_t channels = 0;
        uint32_t sampleRate = 0;
        uint16_t bitsPerSample = 0;
        std::vector<char> data;

        // チャンクを順に読み、fmt と data 以外のチャンクは読み飛ばす
        while (input)
        {
            char chunkId[4]{};
            uint32_t chunkSize = 0;
            input.read(chunkId, sizeof(chunkId));
            input.read(reinterpret_cast<char*>(&chunkSize), sizeof(chunkSize));
            if (!input)
                break;

            if (std::memcmp(chunkId, "fmt ", sizeof(chunkId)) == 0)
            {
                uint32_t byteRate = 0;
                uint16_t blockAlign = 0;
                input.read(reinterpret_cast<char*>(&audioFormat), sizeof(audioFormat));
                input.read(reinterpret_cast<char*>(&channels), sizeof(channels));
                input.read(reinterpret_cast<char*>(&sampleRate), sizeof(sampleRate));
                input.read(reinterpret_cast<char*>(&byteRate), sizeof(byteRate));
                input.read(reinterpret_cast<char*>(&blockAlign), sizeof(blockAlign));
                input.read(reinterpret_cast<char*>(&bitsPerSample), sizeof(bitsPerSample));
                static_cast<void>(byteRate);
                static_cast<void>(blockAlign);
                // 基本の fmt の 16 バイトより後ろにある拡張部分は使わないため読み飛ばす
                if (chunkSize > 16)
                    input.seekg(static_cast<std::streamoff>(chunkSize - 16), std::ios::cur);
            }
            else if (std::memcmp(chunkId, "data", sizeof(chunkId)) == 0)
            {
                data.resize(chunkSize);
                input.read(data.data(), static_cast<std::streamsize>(chunkSize));
            }
            else
            {
                input.seekg(static_cast<std::streamoff>(chunkSize), std::ios::cur);
            }

            // RIFF のチャンクは偶数バイトの境界から始まるため、奇数の長さの後ろにある1バイトを読み飛ばす
            if ((chunkSize & 1u) != 0)
                input.seekg(1, std::ios::cur);
        }

        if (audioFormat != WAVE_FORMAT_PCM || channels == 0 || bitsPerSample != 16 ||
            sampleRate != SAMPLE_RATE || data.empty())
            return {};

        // 出力は常に左右2チャンネルにする。1チャンネルの音は左右へ同じ値を入れる
        const size_t bytesPerFrame = static_cast<size_t>(channels) * sizeof(int16_t);
        const size_t frameCount = data.size() / bytesPerFrame;
        const auto* source = reinterpret_cast<const int16_t*>(data.data());
        std::vector<int16_t> samples(frameCount * CHANNELS);
        for (size_t frame = 0; frame < frameCount; ++frame)
        {
            const int16_t left = source[frame * channels];
            const int16_t right = channels > 1 ? source[frame * channels + 1] : left;
            samples[frame * CHANNELS] = left;
            samples[frame * CHANNELS + 1] = right;
        }
        return samples;
    }

    //============================================================================
    //! BGM と効果音の再生と、音量の設定を管理するクラス
    //! @detail BGM は呼び出し側のスレッドで、効果音は専用の音のスレッドで waveOut の命令を出します。
    //!         効果音の出力先(m_sfxVoices)を操作するのは音のスレッドだけです。
    //============================================================================
    class RuntimeAudio
    {
    public:
        //--------------------------------------------------------------
        //! @name 初期化
        //--------------------------------------------------------------
        //!@{

        //  音量の設定と WAV を読み込み、効果音の出力先を開いて音のスレッドを始める
        void Init()
        {
            m_initialized = true;
            LoadVolumeSettings();
            m_gameBgmSamples = LoadWaveFile("assets/audio/game_bgm.wav");
            m_swordSwingSamples = LoadWaveFile("assets/audio/sword_swing.wav");
            m_enemyRoarSamples = LoadWaveFile("assets/audio/dragon_roar.wav");
            m_dodgeSamples = LoadWaveFile("assets/audio/dodge.wav");
            m_dragonAttackSamples = LoadWaveFile("assets/audio/dragon_attack.wav");
            m_stampSamples = MakeStampSound();
            m_paperSamples = MakePaperSound();

            // 戦闘中に初めて鳴らした瞬間にフレームが止まらないよう、出力先を開き、音量を掛けた音を先に作る
            const WAVEFORMATEX format = GetFormat();
            for (SfxVoice& voice : m_sfxVoices)
            {
                if (voice.device == nullptr &&
                    waveOutOpen(&voice.device, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR)
                {
                    voice.device = nullptr;
                }
            }
            ScaledSamples(m_swordSwingSamples, m_sfxVolume);
            ScaledSamples(m_enemyRoarSamples, m_sfxVolume);
            ScaledSamples(m_dodgeSamples, m_sfxVolume);
            ScaledSamples(m_dragonAttackSamples, m_sfxVolume);
            ScaledSamples(m_stampSamples, m_sfxVolume);
            ScaledSamples(m_paperSamples, m_sfxVolume);
            StartSfxThread();
        }

        //  音のスレッドを止める
        ~RuntimeAudio()
        {
            // Shutdown() を通らずに終わっても、動いているスレッドを残したまま破棄しない
            // join していない std::thread を破棄すると強制終了になる
            StopSfxThread();
        }

        //  鳴り終わった BGM を先頭から再生し直す
        void Update()
        {
            if (!m_initialized)
                return;

            // 効果音の片付けは音のスレッドの SfxThreadMain() で行うため、ここでは BGM だけを扱う
            LoopBgmIfFinished();
        }

        //  BGM と効果音の出力先を閉じ、音量の設定を保存する
        void Shutdown()
        {
            StopBgm();
            // 効果音の出力先は音のスレッドで使われているため、出力先を閉じる前に音のスレッドを止める
            StopSfxThread();
            for (SfxVoice& voice : m_sfxVoices)
                CloseSfx(voice);
            m_scaledSfx.clear();
            m_swordSwingSamples.clear();
            m_enemyRoarSamples.clear();
            m_dodgeSamples.clear();
            m_dragonAttackSamples.clear();
            m_stampSamples.clear();
            m_paperSamples.clear();
            m_gameBgmSamples.clear();
            SaveVolumeSettings();
            m_initialized = false;
        }

        //!@}
        //--------------------------------------------------------------
        //! @name BGM
        //--------------------------------------------------------------
        //!@{

        //  指定した曲を再生する。同じ曲が流れている場合は何もしない
        //! @param [in] track 再生する曲
        void PlayBgm(BgmTrack track)
        {
            if (!m_initialized && !InitializeOnDemand())
                return;
            if (m_bgm.active && m_bgmTrack == track)
                return;

            StopBgm();
            std::vector<int16_t> samples;
            if (track == BgmTrack::Game && !m_gameBgmSamples.empty())
                samples = m_gameBgmSamples;
            else if (track == BgmTrack::Title)
                samples = MakeTitleBgm();
            else
                samples = MakeGameBgm();
            if (OpenVoice(m_bgm, std::move(samples), m_bgmVolume))
                m_bgmTrack = track;
        }

        //  BGM を止め、SetBgmFade() で小さくした音量も元に戻す
        void StopBgm()
        {
            SetBgmFade(1.0f);
            CloseVoice(m_bgm);
            m_bgmTrack = BgmTrack::None;
        }

        //  今流れている BGM だけを一時的に小さくする
        //! @param [in] amount 1 で元の音量、0 で無音。0〜1 に制限する
        void SetBgmFade(float amount)
        {
            if (!m_bgm.active || m_bgm.device == nullptr)
                return;
            // waveOutSetVolume の音量は下位 16 ビットが左、上位 16 ビットが右で、どちらも 0〜0xFFFF
            const DWORD level = static_cast<DWORD>(std::clamp(amount, 0.0f, 1.0f) * 65535.0f);
            waveOutSetVolume(m_bgm.device, level | (level << 16));
        }

        //!@}
        //--------------------------------------------------------------
        //! @name 効果音
        //--------------------------------------------------------------
        //!@{

        //  剣を振る音を鳴らす
        void PlaySwordSwing()
        {
            PlaySfx(m_swordSwingSamples);
        }

        //  依頼書へ判を押す音を鳴らす
        void PlayStamp()
        {
            PlaySfx(m_stampSamples);
        }

        //  掲示板から依頼書をはがす紙の音を鳴らす
        void PlayPaper()
        {
            PlaySfx(m_paperSamples);
        }

        //  敵の咆哮を鳴らす。途中で止められるよう見分けを付ける
        void PlayEnemyRoar()
        {
            PlaySfx(m_enemyRoarSamples, SFX_TAG_ENEMY_ROAR);
        }

        //  鳴っている咆哮を止める。登場の演出を飛ばしたときに、声だけが戦闘へ残らないようにするために使う
        void StopEnemyRoar()
        {
            if (!m_initialized)
                return;
            PushSfxRequest(SfxRequest{ nullptr, SFX_TAG_ENEMY_ROAR, true, m_sfxVolume });
        }

        //  回避の音を鳴らす
        void PlayDodge()
        {
            PlaySfx(m_dodgeSamples);
        }

        //  敵の攻撃の音を鳴らす
        void PlayDragonAttack()
        {
            PlaySfx(m_dragonAttackSamples);
        }

        //!@}
        //--------------------------------------------------------------
        //! @name 音量の設定
        //--------------------------------------------------------------
        //!@{

        //  BGM の音量(0〜1)を返す
        float GetBgmVolume() const { return m_bgmVolume; }

        //  効果音の音量(0〜1)を返す
        float GetSfxVolume() const { return m_sfxVolume; }

        //  BGM の音量を設定して保存する
        //! @param  [in] volume 音量。0〜1 に制限する
        //! @detail BGM の音量は再生を始めるときに音データへ掛けるため、流れている BGM は最初から再生し直します。
        void SetBgmVolume(float volume)
        {
            m_bgmVolume = std::clamp(volume, 0.0f, 1.0f);
            SaveVolumeSettings();
            if (m_initialized && m_bgm.active && m_bgmTrack != BgmTrack::None)
            {
                const BgmTrack track = m_bgmTrack;
                StopBgm();
                PlayBgm(track);
            }
        }

        //  効果音の音量を設定して保存する
        //! @param  [in] volume 音量。0〜1 に制限する
        //! @detail 音量を掛けた効果音は、次に鳴らすときに ScaledSamples() で作り直されます。
        void SetSfxVolume(float volume)
        {
            m_sfxVolume = std::clamp(volume, 0.0f, 1.0f);
            SaveVolumeSettings();
        }

        //  BGM と効果音の音量を既定値へ戻して保存する。流れている BGM は最初から再生し直す
        void ResetVolumes()
        {
            m_bgmVolume = BGM_MASTER_VOLUME;
            m_sfxVolume = SFX_MASTER_VOLUME;
            SaveVolumeSettings();
            if (m_initialized && m_bgm.active && m_bgmTrack != BgmTrack::None)
            {
                const BgmTrack track = m_bgmTrack;
                StopBgm();
                PlayBgm(track);
            }
        }

        //!@}
        //--------------------------------------------------------------
        //! @name 効果音の再生の依頼
        //--------------------------------------------------------------
        //!@{

        //  効果音の再生を音のスレッドへ依頼する
        //! @param  [in] samples 鳴らす音データ。音のスレッドから参照されるため、再生中は破棄しない
        //! @param  [in] tag     途中で止めるための見分け。0 は区別しない
        //! @detail waveOut の命令はドライバーの都合で数十ミリ秒止まることがあり、ゲームのスレッドで出すと
        //!         回避や被弾のたびにフレームが落ちます。そのため、ここでは依頼を積むだけにします。
        void PlaySfx(const std::vector<int16_t>& samples, int tag = 0)
        {
            if (!m_initialized && !InitializeOnDemand())
                return;
            if (samples.empty())
                return;
            PushSfxRequest(SfxRequest{ &samples, tag, false, m_sfxVolume });
        }

        //!@}

    private:
        //--------------------------------------------------------------
        //! 音のスレッドへの依頼。stop が true の場合は tag の音を止める
        //--------------------------------------------------------------
        struct SfxRequest
        {
            //! 鳴らす音データ。stop が true の場合は nullptr
            const std::vector<int16_t>* samples = nullptr;

            int tag = 0;            //!< 音の見分け。0 は区別しない
            bool stop = false;      //!< true は tag の音を止める依頼
            float volume = 1.0f;    //!< 依頼した時点の効果音の音量(0〜1)
        };

        //--------------------------------------------------------------
        //! @name 音のスレッド
        //--------------------------------------------------------------
        //!@{

        //  音のスレッドへ依頼を積み、音のスレッドを起こす
        //! @param [in] request 再生または停止の依頼
        void PushSfxRequest(const SfxRequest& request)
        {
            StartSfxThread();
            {
                std::lock_guard<std::mutex> lock(m_sfxMutex);
                m_sfxRequests.push_back(request);
            }
            m_sfxWake.notify_one();
        }

        //  音のスレッドが動いていなければ始める
        void StartSfxThread()
        {
            if (m_sfxThread.joinable())
                return;
            m_sfxThreadQuit = false;
            m_sfxThread = std::thread([this]() { SfxThreadMain(); });
        }

        //  音のスレッドを止め、終わるまで待つ。処理していない依頼は捨てる
        void StopSfxThread()
        {
            if (!m_sfxThread.joinable())
                return;
            {
                std::lock_guard<std::mutex> lock(m_sfxMutex);
                m_sfxThreadQuit = true;
                m_sfxRequests.clear();
            }
            m_sfxWake.notify_one();
            m_sfxThread.join();
        }

        //  音のスレッドの本体。依頼を処理し、鳴り終わった出力先を片付ける
        //! @detail 効果音の出力先(m_sfxVoices)を操作するのはこのスレッドだけです。
        void SfxThreadMain()
        {
            std::deque<SfxRequest> pending;
            for (;;)
            {
                // 依頼が無くても 50 ms ごとに起き、鳴り終わった出力先を片付ける
                // waveOut の命令をロックの外で出すため、依頼はまとめて手元へ移す
                {
                    std::unique_lock<std::mutex> lock(m_sfxMutex);
                    m_sfxWake.wait_for(lock, std::chrono::milliseconds(50),
                        [this]() { return m_sfxThreadQuit || !m_sfxRequests.empty(); });
                    if (m_sfxThreadQuit)
                        return;
                    pending.swap(m_sfxRequests);
                }
                for (const SfxRequest& request : pending)
                {
                    if (request.stop)
                    {
                        for (SfxVoice& voice : m_sfxVoices)
                        {
                            if (voice.active && voice.tag == request.tag)
                                StopSfx(voice);
                        }
                    }
                    else if (request.samples != nullptr)
                    {
                        PlaySfxNow(*request.samples, request.tag, request.volume);
                    }
                }
                pending.clear();
                for (SfxVoice& voice : m_sfxVoices)
                {
                    // 鳴り終わった音は片付けるだけで、出力先は次の音のために開いたままにする
                    if (voice.active && (voice.header.dwFlags & WHDR_DONE) != 0)
                        StopSfx(voice);
                }
            }
        }

        //  音のスレッドの中で、空いている出力先から効果音を鳴らす
        //! @param [in] samples 鳴らす音データ
        //! @param [in] tag     途中で止めるための見分け。0 は区別しない
        //! @param [in] volume  効果音の音量(0〜1)
        void PlaySfxNow(const std::vector<int16_t>& samples, int tag, float volume)
        {
            const std::vector<int16_t>& scaled = ScaledSamples(samples, volume);
            if (scaled.empty())
                return;

            // 空いている出力先が無い場合は、先頭の出力先の音を止めて使う
            SfxVoice* selected = nullptr;
            for (SfxVoice& voice : m_sfxVoices)
            {
                if (!voice.active)
                {
                    selected = &voice;
                    break;
                }
            }
            if (selected == nullptr)
                selected = &m_sfxVoices.front();
            StopSfx(*selected);

            if (selected->device == nullptr)
            {
                const WAVEFORMATEX format = GetFormat();
                if (waveOutOpen(&selected->device, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR)
                {
                    selected->device = nullptr;
                    return;
                }
            }

            // waveOut では音データを読むだけのため、コピーせず、音量を掛けた共有の音データをそのまま渡す
            selected->header = {};
            selected->header.lpData = reinterpret_cast<LPSTR>(const_cast<int16_t*>(scaled.data()));
            selected->header.dwBufferLength = static_cast<DWORD>(scaled.size() * sizeof(int16_t));
            if (waveOutPrepareHeader(selected->device, &selected->header, sizeof(WAVEHDR)) != MMSYSERR_NOERROR)
            {
                selected->header = {};
                return;
            }
            if (waveOutWrite(selected->device, &selected->header, sizeof(WAVEHDR)) != MMSYSERR_NOERROR)
            {
                waveOutUnprepareHeader(selected->device, &selected->header, sizeof(WAVEHDR));
                selected->header = {};
                return;
            }
            selected->active = true;
            selected->tag = tag;
        }

        //!@}

    private:
        //--------------------------------------------------------------
        //! @name 音量の設定の保存
        //--------------------------------------------------------------
        //!@{

        //  audio_settings.ini から音量を読み込む。ファイルが無い場合は既定の音量のまま
        void LoadVolumeSettings()
        {
            std::ifstream input("audio_settings.ini");
            std::string line;
            while (std::getline(input, line))
            {
                try
                {
                    if (line.rfind("bgm=", 0) == 0)
                        m_bgmVolume = std::stof(line.substr(4));
                    else if (line.rfind("sfx=", 0) == 0)
                        m_sfxVolume = std::stof(line.substr(4));
                }
                catch (...)
                {
                    // 設定ファイルの値が数値として読めない場合は、読み込む前の音量を維持する
                }
            }
            m_bgmVolume = std::clamp(m_bgmVolume, 0.0f, 1.0f);
            m_sfxVolume = std::clamp(m_sfxVolume, 0.0f, 1.0f);
        }

        //  音量を audio_settings.ini へ小数点以下3桁で書き込む
        void SaveVolumeSettings() const
        {
            std::ofstream output("audio_settings.ini", std::ios::trunc);
            if (!output)
                return;
            output << std::fixed << std::setprecision(3);
            output << "bgm=" << m_bgmVolume << '\n';
            output << "sfx=" << m_sfxVolume << '\n';
        }

        //!@}
        //--------------------------------------------------------------
        //! @name 出力先の管理
        //--------------------------------------------------------------
        //!@{

        //  Init() を呼ぶ前に再生が依頼された場合に、初期化済みとして扱う
        //! @retval true 常に再生を続けてよい
        bool InitializeOnDemand()
        {
            m_initialized = true;
            return true;
        }

        //  再生する音声の形式を返す
        //! @return SAMPLE_RATE、左右2チャンネル、16 ビットの PCM の形式
        WAVEFORMATEX GetFormat() const
        {
            WAVEFORMATEX format{};
            format.wFormatTag = WAVE_FORMAT_PCM;
            format.nChannels = CHANNELS;
            format.nSamplesPerSec = SAMPLE_RATE;
            format.wBitsPerSample = 16;    // 読み込む WAV と合成する音の形式に合わせる
            format.nBlockAlign = static_cast<WORD>(CHANNELS * sizeof(int16_t));    // 1サンプルの全チャンネルぶんのバイト数
            format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;
            return format;
        }

        //  BGM の出力先を開き、音量を掛けた音データの再生を始める
        //! @param  [out] voice   BGM の出力先。開いていた場合は閉じてから開き直す
        //! @param  [in]  samples 再生する音データ。voice へ移す
        //! @param  [in]  volume  音データへ掛ける音量(0〜1)
        //! @retval true  再生を始めた
        //! @retval false 音データが空か、出力先を開けなかった
        bool OpenVoice(Voice& voice, std::vector<int16_t>&& samples, float volume)
        {
            CloseVoice(voice);
            voice.samples = std::move(samples);
            if (voice.samples.empty())
                return false;

            for (int16_t& sample : voice.samples)
            {
                const int scaled = static_cast<int>(std::lround(
                    static_cast<float>(sample) * volume));
                sample = static_cast<int16_t>(std::clamp(scaled, -32768, 32767));
            }

            const WAVEFORMATEX format = GetFormat();
            if (waveOutOpen(&voice.device, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR)
            {
                voice.samples.clear();
                return false;
            }

            voice.header = {};
            voice.header.lpData = reinterpret_cast<LPSTR>(voice.samples.data());
            voice.header.dwBufferLength = static_cast<DWORD>(voice.samples.size() * sizeof(int16_t));
            if (waveOutPrepareHeader(voice.device, &voice.header, sizeof(WAVEHDR)) != MMSYSERR_NOERROR ||
                waveOutWrite(voice.device, &voice.header, sizeof(WAVEHDR)) != MMSYSERR_NOERROR)
            {
                CloseVoice(voice);
                return false;
            }

            voice.active = true;
            return true;
        }

        //  鳴り終わった BGM を先頭から再生し直す。再生し直せない場合は BGM を閉じる
        void LoopBgmIfFinished()
        {
            if (!m_bgm.active || (m_bgm.header.dwFlags & WHDR_DONE) == 0)
                return;

            if (waveOutWrite(m_bgm.device, &m_bgm.header, sizeof(WAVEHDR)) != MMSYSERR_NOERROR)
            {
                CloseVoice(m_bgm);
                m_bgmTrack = BgmTrack::None;
            }
        }

        //  音量を掛けた効果音を返す。音量が変わっていたら作り直す
        //! @param  [in] source 元の音データ。アドレスで作り直す対象を見分ける
        //! @param  [in] volume 掛ける音量(0〜1)
        //! @return 音量を掛けた音データ。m_scaledSfx の中にあり、次に音量が変わるまで有効
        const std::vector<int16_t>& ScaledSamples(const std::vector<int16_t>& source, float volume)
        {
            ScaledSfx* entry = nullptr;
            for (ScaledSfx& candidate : m_scaledSfx)
            {
                if (candidate.source == &source)
                {
                    entry = &candidate;
                    break;
                }
            }
            if (entry == nullptr)
            {
                m_scaledSfx.push_back(ScaledSfx{});
                entry = &m_scaledSfx.back();
                entry->source = &source;
            }
            if (entry->volume == volume && entry->samples.size() == source.size())
                return entry->samples;

            // 再生中に音データを書き換えると壊れた音が出るため、作り直す前に古い音データを読んでいる出力先を止める
            for (SfxVoice& voice : m_sfxVoices)
            {
                if (voice.active && !entry->samples.empty() &&
                    voice.header.lpData == reinterpret_cast<LPSTR>(entry->samples.data()))
                {
                    StopSfx(voice);
                }
            }
            entry->volume = volume;
            entry->samples.resize(source.size());
            for (size_t i = 0; i < source.size(); ++i)
            {
                const int scaled = static_cast<int>(std::lround(static_cast<float>(source[i]) * volume));
                entry->samples[i] = static_cast<int16_t>(std::clamp(scaled, -32768, 32767));
            }
            return entry->samples;
        }

        //  鳴っている効果音を止めて片付ける。出力先は開いたままにする
        //! @param [out] voice 片付ける出力先
        void StopSfx(SfxVoice& voice)
        {
            if (voice.device != nullptr && (voice.header.dwFlags & WHDR_PREPARED) != 0)
            {
                if ((voice.header.dwFlags & WHDR_DONE) == 0)
                    waveOutReset(voice.device);
                waveOutUnprepareHeader(voice.device, &voice.header, sizeof(WAVEHDR));
            }
            voice.header = {};
            voice.active = false;
            voice.tag = 0;
        }

        //  効果音を止め、出力先を閉じる
        //! @param [out] voice 閉じる出力先
        void CloseSfx(SfxVoice& voice)
        {
            StopSfx(voice);
            if (voice.device != nullptr)
                waveOutClose(voice.device);
            voice.device = nullptr;
        }

        //  BGM を止め、出力先を閉じて音データを捨てる
        //! @param [out] voice 閉じる出力先
        void CloseVoice(Voice& voice)
        {
            if (voice.device != nullptr)
            {
                waveOutReset(voice.device);
                if ((voice.header.dwFlags & WHDR_PREPARED) != 0)
                    waveOutUnprepareHeader(voice.device, &voice.header, sizeof(WAVEHDR));
                waveOutClose(voice.device);
            }
            voice = Voice{};
        }

        //!@}
        //--------------------------------------------------------------
        //! @name 出力先と音データの状態
        //--------------------------------------------------------------
        //!@{

        bool m_initialized = false;
        BgmTrack m_bgmTrack = BgmTrack::None;
        Voice m_bgm;

        //! 効果音の出力先。同時に鳴らせる効果音は4つまで
        std::array<SfxVoice, 4> m_sfxVoices{};

        //! 音量を掛けた効果音。要素が増えて並びが移っても、中の音データ(samples)の置き場所は変わらないため、鳴っている出力先は読み続けられる
        std::vector<ScaledSfx> m_scaledSfx;

        //!@}
        //--------------------------------------------------------------
        //! @name 音のスレッドの状態
        //--------------------------------------------------------------
        //!@{

        //! PlaySfx() の依頼を受けて waveOut の命令を出すスレッド
        std::thread m_sfxThread;

        //! m_sfxRequests と m_sfxThreadQuit を音のスレッドと共有するための排他
        std::mutex m_sfxMutex;

        std::condition_variable m_sfxWake;
        std::deque<SfxRequest> m_sfxRequests;
        bool m_sfxThreadQuit = false;

        //!@}
        //--------------------------------------------------------------
        //! @name 読み込んだ音データと音量
        //--------------------------------------------------------------
        //!@{

        //! 戦闘の BGM。空の場合は MakeGameBgm() で合成した曲を使う
        std::vector<int16_t> m_gameBgmSamples;

        std::vector<int16_t> m_swordSwingSamples;
        std::vector<int16_t> m_enemyRoarSamples;
        std::vector<int16_t> m_dodgeSamples;
        std::vector<int16_t> m_dragonAttackSamples;

        //! 依頼書へ判を押す音。MakeStampSound() で合成する
        std::vector<int16_t> m_stampSamples;

        //! 依頼書をはがす紙の音。MakePaperSound() で合成する
        std::vector<int16_t> m_paperSamples;

        float m_bgmVolume = BGM_MASTER_VOLUME;    //!< 0〜1
        float m_sfxVolume = SFX_MASTER_VOLUME;    //!< 0〜1

        //!@}
    };

    //! 音声の再生をまとめて管理する唯一の実体
    RuntimeAudio g_audio;

    //! true の間は BGM も効果音も鳴らさない。自動で試合を繰り返す調整用 (dev_settings.ini の mute=1)
    bool g_muted = false;
}    // namespace

namespace SoundManager
{
    //----------------------------------------------------------------------------
    //! 音量の設定と WAV を読み込み、効果音の出力先を開く
    //----------------------------------------------------------------------------
    void Init() { g_audio.Init(); }

    //----------------------------------------------------------------------------
    //! BGM と効果音を鳴らさないようにする。音量の設定は変えない
    //----------------------------------------------------------------------------
    void SetMuted(bool muted) { g_muted = muted; }

    //----------------------------------------------------------------------------
    //! 鳴り終わった BGM を先頭から再生し直す。毎フレーム呼ぶ
    //----------------------------------------------------------------------------
    void Update() { g_audio.Update(); }

    //----------------------------------------------------------------------------
    //! 音声の出力先を閉じ、音量の設定を保存する
    //----------------------------------------------------------------------------
    void Shutdown() { g_audio.Shutdown(); }

    //----------------------------------------------------------------------------
    //! 今流れている BGM だけを一時的に小さくする。画面の暗転に合わせて曲を消すために使う
    //----------------------------------------------------------------------------
    void SetBgmFade(float amount) { g_audio.SetBgmFade(amount); }

    //----------------------------------------------------------------------------
    //! タイトル画面の BGM を再生する。同じ曲が流れている場合は何もしない
    //----------------------------------------------------------------------------
    void PlayTitleBgm() { if (!g_muted) g_audio.PlayBgm(BgmTrack::Title); }

    //----------------------------------------------------------------------------
    //! 戦闘の BGM を再生する。同じ曲が流れている場合は何もしない
    //----------------------------------------------------------------------------
    void PlayGameBgm() { if (!g_muted) g_audio.PlayBgm(BgmTrack::Game); }

    //----------------------------------------------------------------------------
    //! BGM を止め、SetBgmFade() で小さくした音量も元に戻す
    //----------------------------------------------------------------------------
    void StopBgm() { g_audio.StopBgm(); }

    //----------------------------------------------------------------------------
    //! 剣を振る音を鳴らす
    //----------------------------------------------------------------------------
    void PlaySwordSwing() { if (!g_muted) g_audio.PlaySwordSwing(); }

    //----------------------------------------------------------------------------
    //! 敵の咆哮を鳴らす
    //----------------------------------------------------------------------------
    void PlayEnemyRoar() { if (!g_muted) g_audio.PlayEnemyRoar(); }

    //----------------------------------------------------------------------------
    //! 鳴っている咆哮だけを止める。登場の演出を飛ばしたときに、声だけが戦闘へ残らないようにするために使う
    //----------------------------------------------------------------------------
    void StopEnemyRoar() { g_audio.StopEnemyRoar(); }

    //----------------------------------------------------------------------------
    //! 回避の音を鳴らす
    //----------------------------------------------------------------------------
    void PlayDodge() { if (!g_muted) g_audio.PlayDodge(); }

    //----------------------------------------------------------------------------
    //! 敵の攻撃の音を鳴らす
    //----------------------------------------------------------------------------
    void PlayDragonAttack() { if (!g_muted) g_audio.PlayDragonAttack(); }

    //----------------------------------------------------------------------------
    //! 依頼書へ判を押す音を鳴らす
    //----------------------------------------------------------------------------
    void PlayStamp() { g_audio.PlayStamp(); }

    //----------------------------------------------------------------------------
    //! 掲示板から依頼書をはがす紙の音を鳴らす
    //----------------------------------------------------------------------------
    void PlayPaper() { g_audio.PlayPaper(); }

    //----------------------------------------------------------------------------
    //! BGM の音量(0〜1)を返す
    //----------------------------------------------------------------------------
    float GetBgmVolume() { return g_audio.GetBgmVolume(); }

    //----------------------------------------------------------------------------
    //! 効果音の音量(0〜1)を返す
    //----------------------------------------------------------------------------
    float GetSfxVolume() { return g_audio.GetSfxVolume(); }

    //----------------------------------------------------------------------------
    //! BGM の音量を設定して保存する。流れている BGM は新しい音量で最初から再生し直す
    //----------------------------------------------------------------------------
    void SetBgmVolume(float volume) { g_audio.SetBgmVolume(volume); }

    //----------------------------------------------------------------------------
    //! 効果音の音量を設定して保存する
    //----------------------------------------------------------------------------
    void SetSfxVolume(float volume) { g_audio.SetSfxVolume(volume); }

    //----------------------------------------------------------------------------
    //! BGM と効果音の音量を既定値へ戻して保存する
    //----------------------------------------------------------------------------
    void ResetVolumes() { g_audio.ResetVolumes(); }
}    // namespace SoundManager
