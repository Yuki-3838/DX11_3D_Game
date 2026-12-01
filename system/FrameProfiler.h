#pragma once
/**
 * @file FrameProfiler.h
 * @brief 1フレームの中で、どの処理に何ミリ秒かかっているかを測る(CPUとGPUの両方)。
 *
 * 使い方:
 *   - gameloop の始めに BeginFrame()、終わりに EndFrame() を呼ぶ。
 *   - 測りたい処理を PROFILE_CPU("名前") / PROFILE_GPU("名前") のブロックで囲む。
 *     PROFILE_SCOPE("名前") は両方を同時に測る。
 *   - 1秒ごとに平均と最大をまとめる。デバッグ表示(F4)の「処理時間」ウィンドウに出す。
 *   - dev_settings.ini に perf_log=ファイル名 があれば、1秒ごとのまとめと
 *     カクついたフレーム(perf_hitch_ms 以上かかったフレーム)の内訳をそのファイルへ書く。
 *
 * GPUの時間は D3D11 のタイムスタンプクエリで測る。結果は数フレーム遅れて届くので、
 * 待たずに届いた分だけ集計する(測ること自体でフレームを止めない)。
 */
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <array>
#include <vector>
#include <string>
#include <cstring>
#include <cstdio>
#include <algorithm>
#include <dxgi.h>

class FrameProfiler
{
public:
    static FrameProfiler& Get()
    {
        static FrameProfiler instance;
        return instance;
    }

    void Init(ID3D11Device* device, ID3D11DeviceContext* context, const std::string& logPath, float hitchMs, float exitSeconds = 0.0f)
    {
        m_device = device;
        m_context = context;
        m_hitchMs = hitchMs;
        m_exitSeconds = exitSeconds;
        QueryPerformanceFrequency(&m_qpcFrequency);
        if (!logPath.empty())
        {
            fopen_s(&m_log, logPath.c_str(), "w");
            if (m_log)
                std::fprintf(m_log, "# 1秒ごとの平均/最大(ミリ秒)。HITCH はカクついたフレームの内訳。\n");
        }
        for (auto& slot : m_gpuSlots)
        {
            D3D11_QUERY_DESC desc{};
            desc.Query = D3D11_QUERY_TIMESTAMP_DISJOINT;
            m_device->CreateQuery(&desc, slot.disjoint.GetAddressOf());
            desc.Query = D3D11_QUERY_TIMESTAMP;
            for (auto& q : slot.stamps)
                m_device->CreateQuery(&desc, q.GetAddressOf());
        }
        m_windowStart = Now();
        m_logStart = m_windowStart;
        m_ready = true;
    }

    void Shutdown()
    {
        if (m_log)
        {
            std::fclose(m_log);
            m_log = nullptr;
        }
        m_ready = false;
        for (auto& slot : m_gpuSlots)
        {
            slot.disjoint.Reset();
            for (auto& q : slot.stamps)
                q.Reset();
        }
    }

    // ---- フレーム ----
    void BeginFrame()
    {
        if (!m_ready)
            return;
        m_frameStart = Now();
        std::fill(m_cpuFrame.begin(), m_cpuFrame.end(), 0.0);

        // これから使うGPUの枠に、前の周回の結果が残っていれば集計する(届いていなければ捨てる)。
        GpuSlot& slot = m_gpuSlots[m_gpuFrameIndex % kGpuSlots];
        if (slot.inUse)
            CollectGpu(slot);
        slot.inUse = true;
        slot.used = 0;
        slot.frameNumber = m_frameNumber;
        m_context->Begin(slot.disjoint.Get());
        m_gpuOpenStack = 0;
        m_frameGpuOpen = true;
        GpuBeginInternal(kGpuFrameName);
    }

    // GPUの計測を閉じる。Present より前に呼ぶ(呼ばなければ EndFrame で閉じる)。
    void EndGpuFrame()
    {
        if (!m_ready || !m_frameGpuOpen)
            return;
        while (m_gpuOpenStack > 0)
            GpuEndInternal();
        GpuSlot& slot = m_gpuSlots[m_gpuFrameIndex % kGpuSlots];
        m_context->End(slot.disjoint.Get());
        m_frameGpuOpen = false;
        ++m_gpuFrameIndex;
    }

    void EndFrame()
    {
        if (!m_ready)
            return;
        EndGpuFrame();

        const LARGE_INTEGER frameEnd = Now();
        const double frameMs = Ms(m_frameStart, frameEnd);
        // 前のフレームが終わってから、このフレームが始まるまで(ウィンドウのメッセージ処理など)。
        const double outsideMs = m_prevFrameEnd.QuadPart ? Ms(m_prevFrameEnd, m_frameStart) : 0.0;
        m_prevFrameEnd = frameEnd;
        // 前フレームの開始からの間隔(画面に出る実際の間隔)。
        const double intervalMs = m_prevFrameStart.QuadPart ? Ms(m_prevFrameStart, m_frameStart) : frameMs;
        m_prevFrameStart = m_frameStart;

        for (size_t i = 0; i < m_names.size(); ++i)
        {
            Stat& s = m_cpuStats[i];
            s.sum += m_cpuFrame[i];
            s.max = (std::max)(s.max, m_cpuFrame[i]);
        }
        m_intervalSum += intervalMs;
        m_intervalMax = (std::max)(m_intervalMax, intervalMs);
        ++m_windowFrames;

        if (intervalMs >= m_hitchMs && m_frameNumber > 0)
            ++m_windowHitches;
        // 内訳はこのフレーム自身の時間で判定する(間隔だと前のフレームの分が混ざる)。
        if (m_log && m_frameNumber > 0 && (frameMs >= m_hitchMs || outsideMs >= m_hitchMs))
            LogHitch(frameMs, outsideMs);
        ++m_frameNumber;

        // 計測だけの起動(perf_exit_seconds)では、決めた秒数で終える。
        if (m_exitSeconds > 0.0f && !m_exitRequested && Ms(m_logStart, frameEnd) >= m_exitSeconds * 1000.0)
        {
            m_exitRequested = true;
            PostQuitMessage(0);
        }

        const double windowMs = Ms(m_windowStart, Now());
        if (windowMs >= 1000.0)
            CloseWindow(windowMs);
    }

    // ---- CPU区間 ----
    struct CpuScope
    {
        CpuScope(const char* name) : index(Get().IndexOf(name)) { start = Now(); }
        ~CpuScope() { Get().AddCpu(index, Ms(start, Now())); }
        int index;
        LARGE_INTEGER start;
    };

    // ---- CPU区間(区切りで次へ) ----
    // 長い関数の中を、ブロックで囲まずに順に区切って測る。Next("名前") でそこまでを閉じて次を始める。
    struct CpuLap
    {
        CpuLap(const char* name) : index(Get().IndexOf(name)) { start = Now(); }
        void Next(const char* name)
        {
            const LARGE_INTEGER now = Now();
            Get().AddCpu(index, Ms(start, now));
            index = Get().IndexOf(name);
            start = now;
        }
        ~CpuLap() { Get().AddCpu(index, Ms(start, Now())); }
        int index;
        LARGE_INTEGER start;
    };

    // ---- GPU区間 ----
    struct GpuScope
    {
        GpuScope(const char* name) { active = Get().GpuBeginInternal(name); }
        ~GpuScope() { if (active) Get().GpuEndInternal(); }
        bool active;
    };

    // ---- 表示 ----
    const std::vector<std::string>& ReportLines() const { return m_report; }
    double LastFps() const { return m_lastFps; }
    double LastIntervalMaxMs() const { return m_lastIntervalMax; }
    int LastHitches() const { return m_lastHitches; }

    // Present の直後に呼ぶ。フレームの始まり(入力を読んだ時)から、その絵が実際に画面へ出た時までを測る。
    // 画面に出た時刻はDXGIのフレーム統計から取る(フリップ方式のときだけ取れる)。
    void OnPresented(IDXGISwapChain* swapChain)
    {
        if (!m_ready || swapChain == nullptr)
            return;
        UINT presentCount = 0;
        if (SUCCEEDED(swapChain->GetLastPresentCount(&presentCount)))
            m_presentStart[presentCount % kPresentHistory] = m_frameStart;
        DXGI_FRAME_STATISTICS stats{};
        if (FAILED(swapChain->GetFrameStatistics(&stats)) || stats.PresentCount == m_lastStatsPresent)
            return;
        m_lastStatsPresent = stats.PresentCount;
        const LARGE_INTEGER start = m_presentStart[stats.PresentCount % kPresentHistory];
        if (start.QuadPart == 0 || stats.SyncQPCTime.QuadPart <= start.QuadPart)
            return;
        const double latency = Ms(start, stats.SyncQPCTime);
        if (latency > 500.0)
            return;
        m_latencySum += latency;
        m_latencyMax = (std::max)(m_latencyMax, latency);
        ++m_latencyCount;
    }

    void DrawImGui();

private:
    static constexpr int kMaxSections = 64;
    static constexpr int kGpuSlots = 6;
    static constexpr int kMaxGpuScopes = 48;
    static constexpr const char* kGpuFrameName = "GPU全体";

    struct Stat
    {
        double sum = 0.0;
        double max = 0.0;
    };
    struct GpuSlot
    {
        Microsoft::WRL::ComPtr<ID3D11Query> disjoint;
        std::array<Microsoft::WRL::ComPtr<ID3D11Query>, kMaxGpuScopes * 2> stamps;
        std::array<int, kMaxGpuScopes> section{};
        int used = 0;
        bool inUse = false;
        uint64_t frameNumber = 0;
    };

    FrameProfiler()
    {
        m_cpuFrame.fill(0.0);
    }

    static LARGE_INTEGER Now()
    {
        LARGE_INTEGER t;
        QueryPerformanceCounter(&t);
        return t;
    }
    static double Ms(LARGE_INTEGER a, LARGE_INTEGER b)
    {
        return static_cast<double>(b.QuadPart - a.QuadPart) * 1000.0 /
            static_cast<double>(Get().m_qpcFrequency.QuadPart ? Get().m_qpcFrequency.QuadPart : 1);
    }

    int IndexOf(const char* name)
    {
        // 名前は文字列リテラルなので、まずアドレスで探し、無ければ中身で探す。
        for (size_t i = 0; i < m_names.size(); ++i)
            if (m_namePtrs[i] == name)
                return static_cast<int>(i);
        for (size_t i = 0; i < m_names.size(); ++i)
            if (m_names[i] == name)
                return static_cast<int>(i);
        if (m_names.size() >= kMaxSections)
            return kMaxSections - 1;
        m_names.emplace_back(name);
        m_namePtrs.push_back(name);
        return static_cast<int>(m_names.size() - 1);
    }

    void AddCpu(int index, double ms)
    {
        if (index >= 0 && index < kMaxSections)
            m_cpuFrame[index] += ms;
    }

    bool GpuBeginInternal(const char* name)
    {
        if (!m_ready || !m_frameGpuOpen)
            return false;
        GpuSlot& slot = m_gpuSlots[m_gpuFrameIndex % kGpuSlots];
        if (slot.used >= kMaxGpuScopes || m_gpuOpenStack >= kMaxGpuScopes)
            return false;
        const int scope = slot.used++;
        slot.section[scope] = IndexOf(name);
        m_context->End(slot.stamps[scope * 2].Get());
        m_gpuOpen[m_gpuOpenStack++] = scope;
        return true;
    }

    void GpuEndInternal()
    {
        if (m_gpuOpenStack <= 0)
            return;
        GpuSlot& slot = m_gpuSlots[m_gpuFrameIndex % kGpuSlots];
        const int scope = m_gpuOpen[--m_gpuOpenStack];
        m_context->End(slot.stamps[scope * 2 + 1].Get());
    }

    void CollectGpu(GpuSlot& slot)
    {
        slot.inUse = false;
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj{};
        if (m_context->GetData(slot.disjoint.Get(), &dj, sizeof(dj), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK)
        {
            ++m_gpuMissed;
            return;
        }
        if (dj.Disjoint || dj.Frequency == 0)
            return;
        std::array<double, kMaxSections> frameGpu{};
        for (int i = 0; i < slot.used; ++i)
        {
            UINT64 a = 0, b = 0;
            if (m_context->GetData(slot.stamps[i * 2].Get(), &a, sizeof(a), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK ||
                m_context->GetData(slot.stamps[i * 2 + 1].Get(), &b, sizeof(b), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK)
                return;
            const int section = slot.section[i];
            if (section >= 0 && section < kMaxSections && b >= a)
                frameGpu[section] += static_cast<double>(b - a) * 1000.0 / static_cast<double>(dj.Frequency);
        }
        for (size_t i = 0; i < m_names.size(); ++i)
        {
            if (frameGpu[i] <= 0.0)
                continue;
            Stat& s = m_gpuStats[i];
            s.sum += frameGpu[i];
            s.max = (std::max)(s.max, frameGpu[i]);
            m_gpuCount[i] += 1;
        }
    }

    void LogHitch(double frameMs, double outsideMs)
    {
        // CPUの内訳を多い順に書く(GPUは結果が遅れて届くので、このフレームの分はまだ無い)。
        std::vector<std::pair<double, int>> items;
        for (size_t i = 0; i < m_names.size(); ++i)
            if (m_cpuFrame[i] >= 0.5)
                items.emplace_back(m_cpuFrame[i], static_cast<int>(i));
        std::sort(items.begin(), items.end(), [](auto& a, auto& b) { return a.first > b.first; });
        std::fprintf(m_log, "HITCH frame=%llu t=%.2fs frame=%.1fms outside=%.1fms :",
            static_cast<unsigned long long>(m_frameNumber),
            Ms(m_logStart, m_frameStart) / 1000.0, frameMs, outsideMs);
        for (auto& it : items)
            std::fprintf(m_log, " %s=%.1f", m_names[it.second].c_str(), it.first);
        std::fprintf(m_log, "\n");
    }

    void CloseWindow(double windowMs)
    {
        m_report.clear();
        const double frames = static_cast<double>((std::max)(1, m_windowFrames));
        m_lastFps = m_windowFrames * 1000.0 / windowMs;
        m_lastIntervalMax = m_intervalMax;
        m_lastHitches = m_windowHitches;

        char line[256];
        std::snprintf(line, sizeof(line), "FPS %.1f  間隔 平均%.1f/最大%.1f ms  カクつき(>%.0fms) %d回",
            m_lastFps, m_intervalSum / frames, m_intervalMax, m_hitchMs, m_windowHitches);
        m_report.emplace_back(line);
        if (m_latencyCount > 0)
            std::snprintf(line, sizeof(line), "入力→表示 平均%.1f/最大%.1f ms", m_latencySum / m_latencyCount, m_latencyMax);
        else
            std::snprintf(line, sizeof(line), "入力→表示 (この表示方式では測れない)");
        m_report.emplace_back(line);
        for (size_t i = 0; i < m_names.size(); ++i)
        {
            const Stat& c = m_cpuStats[i];
            const Stat& g = m_gpuStats[i];
            const double gpuFrames = static_cast<double>((std::max)(1, m_gpuCount[i]));
            if (c.sum <= 0.0 && g.sum <= 0.0)
                continue;
            if (g.sum > 0.0 && c.sum > 0.0)
                std::snprintf(line, sizeof(line), "%-24s CPU %6.2f/%6.2f  GPU %6.2f/%6.2f",
                    m_names[i].c_str(), c.sum / frames, c.max, g.sum / gpuFrames, g.max);
            else if (g.sum > 0.0)
                std::snprintf(line, sizeof(line), "%-24s                     GPU %6.2f/%6.2f",
                    m_names[i].c_str(), g.sum / gpuFrames, g.max);
            else
                std::snprintf(line, sizeof(line), "%-24s CPU %6.2f/%6.2f",
                    m_names[i].c_str(), c.sum / frames, c.max);
            m_report.emplace_back(line);
        }
        if (m_log)
        {
            std::fprintf(m_log, "---- t=%.1fs\n", Ms(m_logStart, Now()) / 1000.0);
            for (auto& l : m_report)
                std::fprintf(m_log, "%s\n", l.c_str());
            std::fflush(m_log);
        }

        for (auto& s : m_cpuStats) s = {};
        for (auto& s : m_gpuStats) s = {};
        m_gpuCount.fill(0);
        m_intervalSum = 0.0;
        m_intervalMax = 0.0;
        m_latencySum = 0.0;
        m_latencyMax = 0.0;
        m_latencyCount = 0;
        m_windowFrames = 0;
        m_windowHitches = 0;
        m_windowStart = Now();
    }

    ID3D11Device* m_device = nullptr;
    ID3D11DeviceContext* m_context = nullptr;
    bool m_ready = false;
    LARGE_INTEGER m_qpcFrequency{};
    LARGE_INTEGER m_frameStart{};
    LARGE_INTEGER m_prevFrameStart{};
    LARGE_INTEGER m_prevFrameEnd{};
    LARGE_INTEGER m_windowStart{};
    LARGE_INTEGER m_logStart{};
    uint64_t m_frameNumber = 0;

    std::vector<std::string> m_names;
    std::vector<const char*> m_namePtrs;
    std::array<double, kMaxSections> m_cpuFrame{};
    std::array<Stat, kMaxSections> m_cpuStats{};
    std::array<Stat, kMaxSections> m_gpuStats{};
    std::array<int, kMaxSections> m_gpuCount{};

    std::array<GpuSlot, kGpuSlots> m_gpuSlots;
    uint64_t m_gpuFrameIndex = 0;
    std::array<int, kMaxGpuScopes> m_gpuOpen{};
    int m_gpuOpenStack = 0;
    bool m_frameGpuOpen = false;
    int m_gpuMissed = 0;

    double m_intervalSum = 0.0;
    double m_intervalMax = 0.0;
    int m_windowFrames = 0;
    int m_windowHitches = 0;
    float m_hitchMs = 25.0f;
    float m_exitSeconds = 0.0f;
    bool m_exitRequested = false;

    std::vector<std::string> m_report;
    double m_lastFps = 0.0;
    double m_lastIntervalMax = 0.0;
    int m_lastHitches = 0;

    FILE* m_log = nullptr;

    static constexpr UINT kPresentHistory = 16;
    std::array<LARGE_INTEGER, kPresentHistory> m_presentStart{};
    UINT m_lastStatsPresent = 0;
    double m_latencySum = 0.0;
    double m_latencyMax = 0.0;
    int m_latencyCount = 0;
};

#define FRAME_PROFILER_CONCAT2(a, b) a##b
#define FRAME_PROFILER_CONCAT(a, b) FRAME_PROFILER_CONCAT2(a, b)
#define PROFILE_CPU(name) FrameProfiler::CpuScope FRAME_PROFILER_CONCAT(profCpu_, __LINE__)(name)
#define PROFILE_GPU(name) FrameProfiler::GpuScope FRAME_PROFILER_CONCAT(profGpu_, __LINE__)(name)
#define PROFILE_SCOPE(name) PROFILE_CPU(name); PROFILE_GPU(name)

#include "imgui/imgui.h"

inline void FrameProfiler::DrawImGui()
{
    const ImGuiViewport* mainViewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(
        ImVec2(mainViewport->WorkPos.x + mainViewport->WorkSize.x - 470.0f, mainViewport->WorkPos.y + 120.0f),
        ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(460.0f, 420.0f), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("処理時間", nullptr, ImGuiWindowFlags_NoSavedSettings))
    {
        ImGui::TextUnformatted("1秒ごとの 平均/最大 (ミリ秒)");
        for (const std::string& line : m_report)
            ImGui::TextUnformatted(line.c_str());
    }
    ImGui::End();
}
