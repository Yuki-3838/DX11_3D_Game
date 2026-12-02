//----------------------------------------------------------------------------
//! @file   fpscontrol.h
//! @brief  ゲームループを指定したフレーム数の上限で回すための計時と待機
//----------------------------------------------------------------------------
#pragma once
#include <windows.h>
#include <chrono>
#include <thread>
#include <cstdint>

//============================================================================
//! ゲームループを指定したフレーム数の上限で回すための計時と待機
//! @detail 次のフレームの開始時刻は「前の予定時刻 + 1フレームの時間」で決めます。
//!         毎回「現在時刻 + 1フレームの時間」にすると、待ちのはみ出しが積み重なって目標より遅くなるためです。
//!         高精度の待機タイマーで予定の少し手前まで待ち、残りの1ミリ秒未満は空回りで合わせます。
//!         1ミリ秒単位の Sleep では 120 fps の 8.3 ミリ秒の間隔に対して1ミリ秒前後はみ出し、110 fps 程度に落ちます。
//============================================================================
class FPS {
public:
    //--------------------------------------------------------------
    //! @name 初期化
    //--------------------------------------------------------------
    //!@{

    FPS() = delete;

    //  1秒あたりの目標のフレーム数を指定して初期化する
    //! @param  [in] fps 1秒あたりの目標のフレーム数。0 は上限なし
    explicit FPS(uint64_t fps)
    {
        SetTargetFps(fps);
        const auto now = std::chrono::steady_clock::now();
        m_frameStartTime = now;
        m_prevFrameStartTime = now;
        m_nextFrameTime = now;
        // 1ミリ秒より細かく待てる待機タイマー。作成に失敗した場合は sleep_for で待つ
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

    //!@}
    //--------------------------------------------------------------
    //! @name 設定
    //--------------------------------------------------------------
    //!@{

    //  1秒あたりの目標のフレーム数を変える
    //! @param  [in] fps 1秒あたりの目標のフレーム数。0 は上限なし
    void SetTargetFps(uint64_t fps)
    {
        m_frameDuration = fps == 0
            ? std::chrono::steady_clock::duration::zero()
            : std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                std::chrono::nanoseconds(1000000000ull / fps));
    }

    //!@}
    //--------------------------------------------------------------
    //! @name フレームの計時
    //--------------------------------------------------------------
    //!@{

    //  フレームの開始時に呼び、前のフレームからの経過時間を返す
    //! @return 前のフレームの開始から現在のフレームの開始までの経過時間（マイクロ秒）
    uint64_t BeginFrame()
    {
        const auto now = std::chrono::steady_clock::now();
        const auto delta_us =
            std::chrono::duration_cast<std::chrono::microseconds>(now - m_prevFrameStartTime).count();
        m_prevFrameStartTime = now;
        m_frameStartTime = now;
        return static_cast<uint64_t>(delta_us);
    }

    //  フレームの終了時に呼び、次のフレームの予定時刻まで待つ
    //! @detail 処理が早く終わった場合だけ待ちます。目標のフレーム数が 0 の場合は待ちません。
    void EndFrame()
    {
        if (m_frameDuration == std::chrono::steady_clock::duration::zero())
            return;

        auto now = std::chrono::steady_clock::now();
        m_nextFrameTime += m_frameDuration;
        // 重いフレームや読み込みで大きく遅れた場合は、遅れを取り戻すために待たないフレームを続けて回さないよう、予定を現在時刻へ合わせ直す
        if (m_nextFrameTime < now - m_frameDuration)
            m_nextFrameTime = now;
        if (m_nextFrameTime <= now)
            return;

        // 待機タイマーで予定の約1ミリ秒手前まで待ち、残りは下の空回りで合わせる
        constexpr auto spinMargin = std::chrono::microseconds(1000);
        const auto sleepUntil = m_nextFrameTime - spinMargin;
        if (sleepUntil > now)
        {
            const auto sleepFor = std::chrono::duration_cast<std::chrono::nanoseconds>(sleepUntil - now);
            if (m_timer != nullptr)
            {
                LARGE_INTEGER due{};
                due.QuadPart = -static_cast<LONGLONG>(sleepFor.count() / 100); // 単位は 100 ナノ秒。負の値は相対時間を表す
                if (SetWaitableTimerEx(m_timer, &due, 0, nullptr, nullptr, nullptr, 0))
                    WaitForSingleObject(m_timer, INFINITE);
            }
            else
            {
                std::this_thread::sleep_for(sleepFor);
            }
        }
        // 1ミリ秒未満の残りを空回りで合わせる。空回りの間も他のスレッドへ実行を譲る
        while (std::chrono::steady_clock::now() < m_nextFrameTime)
            std::this_thread::yield();
    }

    //!@}

private:
    //--------------------------------------------------------------
    //! @name 計時の状態
    //--------------------------------------------------------------
    //!@{

    //! 1フレームの時間。0 は上限なし
    std::chrono::steady_clock::duration m_frameDuration{};

    HANDLE m_timer = nullptr;    //!< 高精度の待機タイマー。作成に失敗した場合は nullptr

    //! 現在のフレームの開始時刻
    std::chrono::steady_clock::time_point m_frameStartTime;

    //! 前回の BeginFrame の時刻。フレームの経過時間の計算に使う
    std::chrono::steady_clock::time_point m_prevFrameStartTime;

    //! 次のフレームを始める予定の時刻
    std::chrono::steady_clock::time_point m_nextFrameTime;

    //!@}
};
