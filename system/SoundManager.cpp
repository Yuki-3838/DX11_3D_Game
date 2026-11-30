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
    constexpr int SAMPLE_RATE = 44100;
    constexpr int CHANNELS = 2;
    constexpr float PI_F = 3.14159265358979323846f;
    constexpr float BGM_MASTER_VOLUME = 0.42f;
    constexpr float SFX_MASTER_VOLUME = 0.45f;

    struct Voice
    {
        HWAVEOUT device = nullptr;
        WAVEHDR header{};
        std::vector<int16_t> samples;
        bool active = false;
        // 何の音を鳴らしているか(途中で止めたい音だけ見分ける。0は区別しない)。
        int tag = 0;
    };

    // 効果音の出口。デバイスは一度開いたら閉じずに使い回す。
    // 以前は鳴らすたびに waveOutOpen と音データの丸ごとコピー・音量の掛け算をし、鳴り終わると
    // waveOutClose していた。命中・回避・咆哮のたびにゲームの1フレームが数ミリ秒止まっていた
    // (計測: 命中音の再生が最大6.4ms)。
    struct SfxVoice
    {
        HWAVEOUT device = nullptr;
        WAVEHDR header{};
        // 鳴っているか(鳴り終わってまだ片付けていないものも含む)。
        bool active = false;
        int tag = 0;
    };

    // 音量を掛けた後の効果音。音量が変わったときだけ作り直す。
    struct ScaledSfx
    {
        const std::vector<int16_t>* source = nullptr;
        float volume = -1.0f;
        std::vector<int16_t> samples;
    };

    // 途中で止めることがある効果音の見分け。
    constexpr int SFX_TAG_ENEMY_ROAR = 1;

    enum class BgmTrack
    {
        None,
        Title,
        Game,
    };

    float Tone(float frequency, float time)
    {
        return std::sinf(2.0f * PI_F * frequency * time);
    }

    int16_t ToPcm(float value)
    {
        const float limited = std::tanh(value * 1.25f);
        return static_cast<int16_t>(std::clamp(limited, -1.0f, 1.0f) * 30000.0f);
    }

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

    std::vector<int16_t> MakeTitleBgm()
    {
        constexpr float duration = 28.0f;
        constexpr float beat = 60.0f / 72.0f;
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

    std::vector<int16_t> MakeGameBgm()
    {
        // 112 BPMの短調ループとして、低音のパルス、裏拍、短い反復音を
        // 組み合わせ、静かなパッド音ではなく戦闘曲として聞こえるようにする。
        constexpr float duration = 36.0f;
        constexpr float beat = 60.0f / 112.0f;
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

    std::vector<int16_t> LoadWaveFile(const char* path)
    {
        std::ifstream input(path, std::ios::binary);
        if (!input)
            return {};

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

            if ((chunkSize & 1u) != 0)
                input.seekg(1, std::ios::cur);
        }

        if (audioFormat != WAVE_FORMAT_PCM || channels == 0 || bitsPerSample != 16 ||
            sampleRate != SAMPLE_RATE || data.empty())
            return {};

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

    class RuntimeAudio
    {
    public:
        void Init()
        {
            m_initialized = true;
            LoadVolumeSettings();
            m_gameBgmSamples = LoadWaveFile("assets/audio/game_bgm.wav");
            m_swordSwingSamples = LoadWaveFile("assets/audio/sword_swing.wav");
            m_enemyRoarSamples = LoadWaveFile("assets/audio/dragon_roar.wav");
            m_dodgeSamples = LoadWaveFile("assets/audio/dodge.wav");
            m_dragonAttackSamples = LoadWaveFile("assets/audio/dragon_attack.wav");

            // 戦闘中に初めて鳴らした瞬間に止まらないよう、出口を開き、音量を掛けた音を先に作っておく。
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
            StartSfxThread();
        }

        ~RuntimeAudio()
        {
            // Shutdown を通らずに終わっても、スレッドを残したまま壊さない(残すと強制終了になる)。
            StopSfxThread();
        }

        void Update()
        {
            if (!m_initialized)
                return;

            // 効果音の片付けは音のスレッドが行う(SfxThreadMain)。
            LoopBgmIfFinished();
        }

        void Shutdown()
        {
            StopBgm();
            // 出口を閉じる前に音のスレッドを止める(出口は音のスレッドが使っている)。
            StopSfxThread();
            for (SfxVoice& voice : m_sfxVoices)
                CloseSfx(voice);
            m_scaledSfx.clear();
            m_swordSwingSamples.clear();
            m_enemyRoarSamples.clear();
            m_dodgeSamples.clear();
            m_dragonAttackSamples.clear();
            m_gameBgmSamples.clear();
            SaveVolumeSettings();
            m_initialized = false;
        }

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

        void StopBgm()
        {
            SetBgmFade(1.0f);
            CloseVoice(m_bgm);
            m_bgmTrack = BgmTrack::None;
        }

        void SetBgmFade(float amount)
        {
            if (!m_bgm.active || m_bgm.device == nullptr)
                return;
            const DWORD level = static_cast<DWORD>(std::clamp(amount, 0.0f, 1.0f) * 65535.0f);
            waveOutSetVolume(m_bgm.device, level | (level << 16));
        }

        void PlaySwordSwing()
        {
            PlaySfx(m_swordSwingSamples);
        }

        void PlayEnemyRoar()
        {
            PlaySfx(m_enemyRoarSamples, SFX_TAG_ENEMY_ROAR);
        }

        // 鳴っている咆哮を止める(登場の演出を飛ばしたとき、声だけが戦闘へ残らないように)。
        void StopEnemyRoar()
        {
            if (!m_initialized)
                return;
            PushSfxRequest(SfxRequest{ nullptr, SFX_TAG_ENEMY_ROAR, true, m_sfxVolume });
        }

        void PlayDodge()
        {
            PlaySfx(m_dodgeSamples);
        }

        void PlayDragonAttack()
        {
            PlaySfx(m_dragonAttackSamples);
        }

        float GetBgmVolume() const { return m_bgmVolume; }
        float GetSfxVolume() const { return m_sfxVolume; }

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

        void SetSfxVolume(float volume)
        {
            m_sfxVolume = std::clamp(volume, 0.0f, 1.0f);
            SaveVolumeSettings();
        }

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

        // 効果音を鳴らす。ゲームのスレッドは頼むだけで、waveOut の命令は音のスレッドが出す。
        // waveOut の命令はドライバーの都合で数十ミリ秒止まることがあり(計測: 回避の音で約32ms)、
        // ゲームのスレッドで出すと、回避・被弾のたびに一瞬フレームが落ちていた。
        void PlaySfx(const std::vector<int16_t>& samples, int tag = 0)
        {
            if (!m_initialized && !InitializeOnDemand())
                return;
            if (samples.empty())
                return;
            PushSfxRequest(SfxRequest{ &samples, tag, false, m_sfxVolume });
        }

    private:
        // 音のスレッドへの頼みごと。stop のときは tag の音を止める。
        struct SfxRequest
        {
            const std::vector<int16_t>* samples = nullptr;
            int tag = 0;
            bool stop = false;
            float volume = 1.0f;
        };

        void PushSfxRequest(const SfxRequest& request)
        {
            StartSfxThread();
            {
                std::lock_guard<std::mutex> lock(m_sfxMutex);
                m_sfxRequests.push_back(request);
            }
            m_sfxWake.notify_one();
        }

        void StartSfxThread()
        {
            if (m_sfxThread.joinable())
                return;
            m_sfxThreadQuit = false;
            m_sfxThread = std::thread([this]() { SfxThreadMain(); });
        }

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

        // 音のスレッド。頼みごとを処理し、鳴り終わった出口を片付ける。出口(m_sfxVoices)はこのスレッドだけが触る。
        void SfxThreadMain()
        {
            std::deque<SfxRequest> pending;
            for (;;)
            {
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
                    // 鳴り終わったら片付けるだけ。出口は開いたままにする。
                    if (voice.active && (voice.header.dwFlags & WHDR_DONE) != 0)
                        StopSfx(voice);
                }
            }
        }

        void PlaySfxNow(const std::vector<int16_t>& samples, int tag, float volume)
        {
            const std::vector<int16_t>& scaled = ScaledSamples(samples, volume);
            if (scaled.empty())
                return;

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

            // 音データはコピーせず、音量を掛けた共有の音をそのまま渡す(waveOut は読むだけ)。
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

    private:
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
                    // 設定ファイルの値が不正な場合は安全な初期値を維持する。
                }
            }
            m_bgmVolume = std::clamp(m_bgmVolume, 0.0f, 1.0f);
            m_sfxVolume = std::clamp(m_sfxVolume, 0.0f, 1.0f);
        }

        void SaveVolumeSettings() const
        {
            std::ofstream output("audio_settings.ini", std::ios::trunc);
            if (!output)
                return;
            output << std::fixed << std::setprecision(3);
            output << "bgm=" << m_bgmVolume << '\n';
            output << "sfx=" << m_sfxVolume << '\n';
        }

        bool InitializeOnDemand()
        {
            m_initialized = true;
            return true;
        }

        WAVEFORMATEX GetFormat() const
        {
            WAVEFORMATEX format{};
            format.wFormatTag = WAVE_FORMAT_PCM;
            format.nChannels = CHANNELS;
            format.nSamplesPerSec = SAMPLE_RATE;
            format.wBitsPerSample = 16;
            format.nBlockAlign = static_cast<WORD>(CHANNELS * sizeof(int16_t));
            format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;
            return format;
        }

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

        // 音量を掛けた効果音を返す。音量が変わっていたら作り直す。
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

            // 作り直す前に、古い音を読んでいる出口を止める(読み終わる前に消すと壊れた音が出る)。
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

        // 鳴っている効果音を止めて片付ける。出口は開いたまま。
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

        void CloseSfx(SfxVoice& voice)
        {
            StopSfx(voice);
            if (voice.device != nullptr)
                waveOutClose(voice.device);
            voice.device = nullptr;
        }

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

        bool m_initialized = false;
        BgmTrack m_bgmTrack = BgmTrack::None;
        Voice m_bgm;
        std::array<SfxVoice, 4> m_sfxVoices{};
        // 要素が増えて並びが移っても、中の音データ(samples)の置き場所は変わらない(鳴っている出口が読み続けられる)。
        std::vector<ScaledSfx> m_scaledSfx;
        // 音のスレッド(PlaySfx の頼みごとを受けて waveOut の命令を出す)。
        std::thread m_sfxThread;
        std::mutex m_sfxMutex;
        std::condition_variable m_sfxWake;
        std::deque<SfxRequest> m_sfxRequests;
        bool m_sfxThreadQuit = false;
        std::vector<int16_t> m_gameBgmSamples;
        std::vector<int16_t> m_swordSwingSamples;
        std::vector<int16_t> m_enemyRoarSamples;
        std::vector<int16_t> m_dodgeSamples;
        std::vector<int16_t> m_dragonAttackSamples;
        float m_bgmVolume = BGM_MASTER_VOLUME;
        float m_sfxVolume = SFX_MASTER_VOLUME;
    };

    RuntimeAudio g_audio;
}

namespace SoundManager
{
    void Init() { g_audio.Init(); }
    void Update() { g_audio.Update(); }
    void Shutdown() { g_audio.Shutdown(); }
    void SetBgmFade(float amount) { g_audio.SetBgmFade(amount); }
    void PlayTitleBgm() { g_audio.PlayBgm(BgmTrack::Title); }
    void PlayGameBgm() { g_audio.PlayBgm(BgmTrack::Game); }
    void StopBgm() { g_audio.StopBgm(); }
    void PlaySwordSwing() { g_audio.PlaySwordSwing(); }
    void PlayEnemyRoar() { g_audio.PlayEnemyRoar(); }
    void StopEnemyRoar() { g_audio.StopEnemyRoar(); }
    void PlayDodge() { g_audio.PlayDodge(); }
    void PlayDragonAttack() { g_audio.PlayDragonAttack(); }
    float GetBgmVolume() { return g_audio.GetBgmVolume(); }
    float GetSfxVolume() { return g_audio.GetSfxVolume(); }
    void SetBgmVolume(float volume) { g_audio.SetBgmVolume(volume); }
    void SetSfxVolume(float volume) { g_audio.SetSfxVolume(volume); }
    void ResetVolumes() { g_audio.ResetVolumes(); }
}
