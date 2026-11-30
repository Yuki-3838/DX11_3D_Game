#pragma once
#include <windows.h>
#include <chrono>
#include <thread>
#include <cstdint>

/**
 * @class FPS
 * @brief 指定したFPSでゲームループを動かすためのクラス
 *
 * 待ち方:
 *   - 次のフレームの開始時刻は「前の予定時刻 + 1フレームの時間」で決める。
 *     毎回「今 + 1フレームの時間」にすると、待ちのはみ出しが積もって目標より遅くなる。
 *   - 高精度の待機タイマーで予定の少し手前まで眠り、残り(1ms未満)は空回りで合わせる。
 *     1ms単位の Sleep だと 8.3ms(120fps)の刻みに対して1ms前後はみ出し、110fps程度に落ちる。
 *   - fps が0なら上限を掛けない。
 */
class FPS {
public:
    FPS() = delete;

    /**
     * @brief FPSを指定して初期化
     * @param fps 目標FPS(0なら上限なし)
     */
    explicit FPS(uint64_t fps)
    {
        SetTargetFps(fps);
        const auto now = std::chrono::steady_clock::now();
        m_frameStartTime = now;
        m_prevFrameStartTime = now;
        m_nextFrameTime = now;
        m_timer = CreateWaitableTimerExW(
            nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    }

    ~FPS()
    {
        if (m_timer != nullptr)
            CloseHandle(m_timer);
    }

    FPS(const FPS&) = delete;
    FPS& operator=(const FPS&) = delete;

    void SetTargetFps(uint64_t fps)
    {
        m_frameDuration = fps == 0
            ? std::chrono::steady_clock::duration::zero()
            : std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                std::chrono::nanoseconds(1000000000ull / fps));
    }

    /**
     * @brief フレーム開始時に呼ぶ
     * @return 前フレーム開始から今回フレーム開始までの経過時間 マイクロ秒
     */
    uint64_t BeginFrame()
    {
        const auto now = std::chrono::steady_clock::now();
        const auto delta_us =
            std::chrono::duration_cast<std::chrono::microseconds>(now - m_prevFrameStartTime).count();
        m_prevFrameStartTime = now;
        m_frameStartTime = now;
        return static_cast<uint64_t>(delta_us);
    }

    /**
     * @brief フレーム終了時に呼ぶ
     *
     * 処理が早く終わった場合、目標FPSになるまで待機する。
     */
    void EndFrame()
    {
        if (m_frameDuration == std::chrono::steady_clock::duration::zero())
            return;

        auto now = std::chrono::steady_clock::now();
        m_nextFrameTime += m_frameDuration;
        // 大きく遅れた(重いフレーム・読み込み)ときは、遅れを取り戻そうと連続で詰めて回さない。
        if (m_nextFrameTime < now - m_frameDuration)
            m_nextFrameTime = now;
        if (m_nextFrameTime <= now)
            return;

        // 予定の約1ms手前まで眠る。
        constexpr auto spinMargin = std::chrono::microseconds(1000);
        const auto sleepUntil = m_nextFrameTime - spinMargin;
        if (sleepUntil > now)
        {
            const auto sleepFor = std::chrono::duration_cast<std::chrono::nanoseconds>(sleepUntil - now);
            if (m_timer != nullptr)
            {
                LARGE_INTEGER due{};
                due.QuadPart = -static_cast<LONGLONG>(sleepFor.count() / 100); // 100ナノ秒単位・相対時間
                if (SetWaitableTimerEx(m_timer, &due, 0, nullptr, nullptr, nullptr, 0))
                    WaitForSingleObject(m_timer, INFINITE);
            }
            else
            {
                std::this_thread::sleep_for(sleepFor);
            }
        }
        // 残りは空回りで合わせる(他のスレッドへは譲る)。
        while (std::chrono::steady_clock::now() < m_nextFrameTime)
            std::this_thread::yield();
    }

private:
    std::chrono::steady_clock::duration m_frameDuration{};
    HANDLE m_timer = nullptr;

    std::chrono::steady_clock::time_point m_frameStartTime;
    std::chrono::steady_clock::time_point m_prevFrameStartTime;
    std::chrono::steady_clock::time_point m_nextFrameTime;
};
