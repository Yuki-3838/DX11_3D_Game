//----------------------------------------------------------------------------
//! @file   FrameProfiler.h
//! @brief  1フレームの中で、処理ごとに CPU と GPU の時間 (ミリ秒) を測るプロファイラー
//! @detail GPU の時間は D3D11 のタイムスタンプクエリで測ります。結果は数フレーム遅れて得られるため、
//!         待たずに得られた分だけを集計し、計測のためにフレームを止めないようにしています。
//----------------------------------------------------------------------------
#pragma once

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

//============================================================================
//! 処理ごとの CPU と GPU の時間を測り、1秒ごとに平均と最大をまとめるプロファイラー
//! @detail 1フレームの始めに BeginFrame、終わりに EndFrame を呼びます。
//!         測りたい処理を PROFILE_CPU("名前") か PROFILE_GPU("名前") のブロックで囲みます。PROFILE_SCOPE("名前") は両方を同時に測ります。
//!         1秒ごとの平均と最大は、デバッグ表示 (F4) の「処理時間」ウィンドウに表示されます。
//!         dev_settings.ini に perf_log=ファイル名 がある場合は、1秒ごとのまとめと、perf_hitch_ms 以上かかったフレームの内訳をそのファイルへ書き出します。
//============================================================================
class FrameProfiler
{
public:
    //--------------------------------------------------------------
    //! @name 初期化
    //--------------------------------------------------------------
    //!@{

    //  プログラム全体で1つのインスタンスを返す。区間の計測のマクロから呼び出すため、引数なしで取得できるようにしている
    static FrameProfiler& Get()
    {
        static FrameProfiler instance;
        return instance;
    }

    //  タイムスタンプクエリを作成し、計測を始める
    //! @param [in] device      クエリの作成に使うデバイス
    //! @param [in] context     クエリの発行と結果の取得に使うデバイスコンテキスト
    //! @param [in] logPath     書き出すファイルのパス。空の場合はファイルへ書き出さない
    //! @param [in] hitchMs     カクつきとみなすフレームの時間 (ミリ秒)
    //! @param [in] exitSeconds 計測だけの起動で、終了するまでの秒数。0 以下の場合は終了しない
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

    //  ファイルを閉じ、クエリを解放する。以降の計測の呼び出しは何もしない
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

    //!@}
    //--------------------------------------------------------------
    //! @name フレームの計測
    //--------------------------------------------------------------
    //!@{

    //  1フレームの計測を始める。フレームの処理の最初に呼ぶ
    void BeginFrame()
    {
        if (!m_ready)
            return;
        m_frameStart = Now();
        std::fill(m_cpuFrame.begin(), m_cpuFrame.end(), 0.0);

        // クエリの組は kGpuSlots フレームごとに使い回すため、これから使う組に前の周回の結果が残っていれば先に集計する。結果がまだ得られていない場合は捨てる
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

    //  GPU の計測を閉じる。Present より前に呼ぶ。呼ばなかった場合は EndFrame の中で閉じる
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

    //  1フレームの計測を終え、1秒経過していれば平均と最大をまとめる。フレームの処理の最後に呼ぶ
    void EndFrame()
    {
        if (!m_ready)
            return;
        EndGpuFrame();

        const LARGE_INTEGER frameEnd = Now();
        const double frameMs = Ms(m_frameStart, frameEnd);
        // 前のフレームが終わってから、このフレームが始まるまでの時間 (ミリ秒)。ウィンドウのメッセージ処理などにかかった時間
        const double outsideMs = m_prevFrameEnd.QuadPart ? Ms(m_prevFrameEnd, m_frameStart) : 0.0;
        m_prevFrameEnd = frameEnd;
        // 前のフレームの開始からの間隔 (ミリ秒)。画面が更新される実際の間隔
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
        // 内訳を書くかどうかは、このフレーム自身の時間で判定する。間隔で判定すると、前のフレームの時間が混ざるため
        if (m_log && m_frameNumber > 0 && (frameMs >= m_hitchMs || outsideMs >= m_hitchMs))
            LogHitch(frameMs, outsideMs);
        ++m_frameNumber;

        // 計測だけの起動 (dev_settings.ini の perf_exit_seconds) では、指定した秒数で終了する
        if (m_exitSeconds > 0.0f && !m_exitRequested && Ms(m_logStart, frameEnd) >= m_exitSeconds * 1000.0)
        {
            m_exitRequested = true;
            PostQuitMessage(0);
        }

        const double windowMs = Ms(m_windowStart, Now());
        if (windowMs >= 1000.0)
            CloseWindow(windowMs);
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 区間の計測
    //--------------------------------------------------------------
    //!@{

    //--------------------------------------------------------------
    //! 生成から破棄までの CPU の時間を、名前を付けた区間の時間に加える
    //--------------------------------------------------------------
    struct CpuScope
    {
        //! @param [in] name 区間の名前。文字列リテラルを渡す
        CpuScope(const char* name) : index(Get().IndexOf(name)) { start = Now(); }
        ~CpuScope() { Get().AddCpu(index, Ms(start, Now())); }
        int index;              //!< 区間の番号
        LARGE_INTEGER start;    //!< 生成した時刻 (パフォーマンスカウンターの値)
    };

    //--------------------------------------------------------------
    //! 長い関数の中を、ブロックで囲まずに順に区切って CPU の時間を測る
    //! @detail Next("名前") を呼ぶと、そこまでの区間を閉じて次の区間を始めます。最後の区間は破棄のときに閉じます。
    //--------------------------------------------------------------
    struct CpuLap
    {
        //! @param [in] name 最初の区間の名前。文字列リテラルを渡す
        CpuLap(const char* name) : index(Get().IndexOf(name)) { start = Now(); }

        //  そこまでの区間を閉じ、次の区間を始める
        //! @param [in] name 次の区間の名前。文字列リテラルを渡す
        void Next(const char* name)
        {
            const LARGE_INTEGER now = Now();
            Get().AddCpu(index, Ms(start, now));
            index = Get().IndexOf(name);
            start = now;
        }
        ~CpuLap() { Get().AddCpu(index, Ms(start, Now())); }
        int index;              //!< 計測中の区間の番号

        //! 計測中の区間を始めた時刻 (パフォーマンスカウンターの値)
        LARGE_INTEGER start;
    };

    //--------------------------------------------------------------
    //! 生成から破棄までの GPU の時間を、名前を付けた区間の時間に加える
    //--------------------------------------------------------------
    struct GpuScope
    {
        //! @param [in] name 区間の名前。文字列リテラルを渡す
        GpuScope(const char* name) { active = Get().GpuBeginInternal(name); }
        ~GpuScope() { if (active) Get().GpuEndInternal(); }

        //! false の場合は計測を始められなかったため、破棄のときに区間を閉じない
        bool active;
    };

    //!@}
    //--------------------------------------------------------------
    //! @name 取得
    //--------------------------------------------------------------
    //!@{

    //  直近1秒のまとめを、表示用の行の配列で返す
    const std::vector<std::string>& ReportLines() const { return m_report; }

    //  直近1秒の平均の FPS を返す
    double LastFps() const { return m_lastFps; }

    //  直近1秒のフレームの間隔の最大 (ミリ秒) を返す
    double LastIntervalMaxMs() const { return m_lastIntervalMax; }

    //  直近1秒に、間隔が m_hitchMs 以上になったフレームの数を返す
    int LastHitches() const { return m_lastHitches; }

    //!@}
    //--------------------------------------------------------------
    //! @name 表示までの遅延の計測
    //--------------------------------------------------------------
    //!@{

    //  フレームの始まり (入力を読んだ時刻) から、その描画結果が実際に画面へ表示された時刻までを測る。Present の直後に呼ぶ
    //! @param  [in] swapChain Present を呼んだスワップチェーン
    //! @detail 画面に表示された時刻は DXGI のフレーム統計から取得します。フリップ方式のときだけ取得できます。
    void OnPresented(IDXGISwapChain* swapChain)
    {
        if (!m_ready || swapChain == nullptr)
            return;
        // フレーム統計で得られる表示済みの Present は数フレーム前のものなので、Present の回数ごとにフレームの開始時刻を覚えておき、回数で対応させる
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

    //!@}
    //--------------------------------------------------------------
    //! @name デバッグ表示
    //--------------------------------------------------------------
    //!@{

    //  直近1秒のまとめを ImGui の「処理時間」ウィンドウに表示する
    void DrawImGui();

    //!@}

private:
    //--------------------------------------------------------------
    //! @name 計測の上限
    //--------------------------------------------------------------
    //!@{

    //! 名前を付けた区間の数の上限。超えた後の新しい名前は最後の区間にまとめて数える
    static constexpr int kMaxSections = 64;

    //! クエリの組の数。GPU の結果は数フレーム遅れて得られるため、組を順に使い回し、同じ組を再び使うまでのこのフレーム数の間に結果が得られるようにする
    static constexpr int kGpuSlots = 6;

    //! 1フレームで測れる GPU の区間の数の上限
    static constexpr int kMaxGpuScopes = 48;

    //! フレーム全体の GPU の時間を測る区間の名前
    static constexpr const char* kGpuFrameName = "GPU全体";

    //!@}

    //--------------------------------------------------------------
    //! 1つの区間の、集計期間中の合計と最大 (ミリ秒)
    //! @detail 1秒分の積算で誤差が残らないように double で保持します。
    //--------------------------------------------------------------
    struct Stat
    {
        double sum = 0.0;    //!< 合計
        double max = 0.0;    //!< 1フレームでの最大
    };

    //--------------------------------------------------------------
    //! 1フレーム分の GPU のタイムスタンプクエリの組
    //--------------------------------------------------------------
    struct GpuSlot
    {
        //! 計測中に GPU のクロックが変わっていないかと、タイムスタンプの周波数を得るクエリ
        Microsoft::WRL::ComPtr<ID3D11Query> disjoint;

        //! 区間ごとの開始と終了のタイムスタンプ。区間 i の開始が i * 2、終了が i * 2 + 1
        std::array<Microsoft::WRL::ComPtr<ID3D11Query>, kMaxGpuScopes * 2> stamps;

        //! 区間ごとの、名前を付けた区間の番号
        std::array<int, kMaxGpuScopes> section{};

        int used = 0;                 //!< このフレームで使った区間の数
        bool inUse = false;           //!< true の間は結果がまだ集計されていない
        uint64_t frameNumber = 0;     //!< このクエリの組を使ったフレームの番号
    };

    //  区間ごとの CPU の時間を 0 で初期化する。インスタンスは Get でだけ作る
    FrameProfiler()
    {
        m_cpuFrame.fill(0.0);
    }

    //--------------------------------------------------------------
    //! @name 時刻の計測
    //--------------------------------------------------------------
    //!@{

    //  現在のパフォーマンスカウンターの値を返す
    static LARGE_INTEGER Now()
    {
        LARGE_INTEGER t;
        QueryPerformanceCounter(&t);
        return t;
    }

    //  2つのパフォーマンスカウンターの値の差をミリ秒で返す
    //! @param  [in] a 開始の値
    //! @param  [in] b 終了の値
    //! @detail カウンターの値の差は float では桁が足りず誤差が出るため、double で計算します。
    static double Ms(LARGE_INTEGER a, LARGE_INTEGER b)
    {
        return static_cast<double>(b.QuadPart - a.QuadPart) * 1000.0 /
            static_cast<double>(Get().m_qpcFrequency.QuadPart ? Get().m_qpcFrequency.QuadPart : 1);
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 区間の記録
    //--------------------------------------------------------------
    //!@{

    //  区間の名前に対応する番号を返す。初めての名前は新しい番号を割り当てる
    //! @param  [in] name 区間の名前。文字列リテラルを渡す
    //! @return 区間の番号。区間の数が kMaxSections に達した後の新しい名前は kMaxSections - 1
    int IndexOf(const char* name)
    {
        // 名前には文字列リテラルを渡す取り決めのため、文字列の比較より速いアドレスの比較で先に探す。同じ文字列が別のアドレスに置かれる場合に備えて、見つからなければ中身で探す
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

    //  このフレームの区間の CPU の時間に加える
    //! @param [in] index 区間の番号
    //! @param [in] ms    加える時間 (ミリ秒)
    void AddCpu(int index, double ms)
    {
        if (index >= 0 && index < kMaxSections)
            m_cpuFrame[index] += ms;
    }

    //  開始のタイムスタンプを発行し、GPU の区間を始める。区間は入れ子にできる
    //! @param  [in] name 区間の名前。文字列リテラルを渡す
    //! @retval true  区間を始めた
    //! @retval false フレームの計測が開かれていないか、区間の数が上限に達したため始めなかった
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

    //  終了のタイムスタンプを発行し、最後に始めた GPU の区間を閉じる
    void GpuEndInternal()
    {
        if (m_gpuOpenStack <= 0)
            return;
        GpuSlot& slot = m_gpuSlots[m_gpuFrameIndex % kGpuSlots];
        const int scope = m_gpuOpen[--m_gpuOpenStack];
        m_context->End(slot.stamps[scope * 2 + 1].Get());
    }

    //  クエリの組の結果を、区間ごとの GPU の時間として集計する
    //! @param  [in,out] slot 集計するクエリの組。集計後は未使用の状態に戻す
    //! @detail 結果を待たずに取得するため、まだ得られていない組は集計せずに捨てます。
    void CollectGpu(GpuSlot& slot)
    {
        slot.inUse = false;
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj{};
        if (m_context->GetData(slot.disjoint.Get(), &dj, sizeof(dj), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK)
        {
            ++m_gpuMissed;
            return;
        }
        // 計測中にタイムスタンプの信頼性が失われた場合は、時間に換算できないため集計しない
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

    //!@}
    //--------------------------------------------------------------
    //! @name 集計の出力
    //--------------------------------------------------------------
    //!@{

    //  カクついたフレームの CPU の内訳をファイルへ書き出す
    //! @param [in] frameMs   このフレームの処理の時間 (ミリ秒)
    //! @param [in] outsideMs 前のフレームの終わりからこのフレームの始まりまでの時間 (ミリ秒)
    void LogHitch(double frameMs, double outsideMs)
    {
        // CPU の内訳を時間の長い順に書く。GPU の結果は数フレーム遅れて得られるため、このフレームの分はまだない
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

    //  直近1秒の平均と最大をまとめて表示用の行とファイルへ書き出し、次の1秒の集計を始める
    //! @param [in] windowMs 集計した期間の長さ (ミリ秒)
    void CloseWindow(double windowMs)
    {
        m_report.clear();
        // 0 で割らないように、フレーム数は 1 以上として平均を求める
        const double frames = static_cast<double>((std::max)(1, m_windowFrames));
        m_lastFps = m_windowFrames * 1000.0 / windowMs;
        m_lastIntervalMax = m_intervalMax;
        m_lastHitches = m_windowHitches;

        char line[256];
        std::snprintf(line, sizeof(line), "FPS %.1f  間隔 平均%.1f/最大%.1f ms  カクつき(>%.0fms) %d回",
            m_lastFps, m_intervalSum / frames, m_intervalMax, m_hitchMs, m_windowHitches);
        m_report.emplace_back(line);
        // フレーム統計を取得できない表示方式では、表示までの遅延の計測値がない
        if (m_latencyCount > 0)
            std::snprintf(line, sizeof(line), "入力→表示 平均%.1f/最大%.1f ms", m_latencySum / m_latencyCount, m_latencyMax);
        else
            std::snprintf(line, sizeof(line), "入力→表示 (この表示方式では測れない)");
        m_report.emplace_back(line);
        // GPU の平均は、結果を集計できたフレームの数で割る。結果を捨てたフレームを数に含めると平均が小さくなるため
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

    //!@}
    //--------------------------------------------------------------
    //! @name 計測の準備
    //--------------------------------------------------------------
    //!@{

    ID3D11Device* m_device = nullptr;           //!< クエリの作成に使う
    ID3D11DeviceContext* m_context = nullptr;   //!< クエリの発行に使う

    //! false の間は計測しない
    bool m_ready = false;

    //!@}
    //--------------------------------------------------------------
    //! @name フレームの時刻
    //--------------------------------------------------------------
    //!@{

    LARGE_INTEGER m_qpcFrequency{};     //!< 1秒あたりのカウント数
    LARGE_INTEGER m_frameStart{};       //!< このフレームの開始
    LARGE_INTEGER m_prevFrameStart{};   //!< 前のフレームの開始
    LARGE_INTEGER m_prevFrameEnd{};     //!< 前のフレームの終了
    LARGE_INTEGER m_windowStart{};      //!< 集計中の1秒の開始
    LARGE_INTEGER m_logStart{};         //!< 計測の開始
    uint64_t m_frameNumber = 0;         //!< 計測を始めてからのフレームの番号

    //!@}
    //--------------------------------------------------------------
    //! @name 区間ごとの集計
    //--------------------------------------------------------------
    //!@{

    std::vector<std::string> m_names;   //!< 区間の名前。添字が区間の番号

    //! IndexOf でアドレスを比較するための、区間の名前の文字列リテラルのアドレス
    std::vector<const char*> m_namePtrs;

    //! このフレームの区間ごとの CPU の時間 (ミリ秒)
    std::array<double, kMaxSections> m_cpuFrame{};

    //! 集計中の1秒の区間ごとの CPU の時間
    std::array<Stat, kMaxSections> m_cpuStats{};

    //! 集計中の1秒の区間ごとの GPU の時間
    std::array<Stat, kMaxSections> m_gpuStats{};

    //! 区間ごとの、GPU の時間を集計できたフレームの数
    std::array<int, kMaxSections> m_gpuCount{};

    //!@}
    //--------------------------------------------------------------
    //! @name GPU のクエリの管理
    //--------------------------------------------------------------
    //!@{

    //! 順に使い回すクエリの組
    std::array<GpuSlot, kGpuSlots> m_gpuSlots;

    //! GPU の計測を始めたフレームの数。kGpuSlots で割った余りが使う組の番号
    uint64_t m_gpuFrameIndex = 0;

    //! 開いている GPU の区間の、組の中の番号のスタック
    std::array<int, kMaxGpuScopes> m_gpuOpen{};

    int m_gpuOpenStack = 0;           //!< m_gpuOpen に積んだ数
    bool m_frameGpuOpen = false;      //!< true の間は GPU の計測中
    int m_gpuMissed = 0;              //!< 結果が間に合わず捨てた組の数

    //!@}
    //--------------------------------------------------------------
    //! @name フレームの間隔の集計
    //--------------------------------------------------------------
    //!@{

    double m_intervalSum = 0.0;   //!< 集計中の1秒の間隔の合計 (ミリ秒)
    double m_intervalMax = 0.0;   //!< 集計中の1秒の間隔の最大 (ミリ秒)
    int m_windowFrames = 0;       //!< 集計中の1秒のフレーム数
    int m_windowHitches = 0;      //!< 集計中の1秒のカクつきの回数

    //!@}
    //--------------------------------------------------------------
    //! @name 計測の設定
    //--------------------------------------------------------------
    //!@{

    float m_hitchMs = 25.0f;          //!< カクつきとみなす時間 (ミリ秒)
    float m_exitSeconds = 0.0f;       //!< 0 以下では終了しない
    bool m_exitRequested = false;     //!< 終了を要求済み

    //!@}
    //--------------------------------------------------------------
    //! @name 直近1秒のまとめ
    //--------------------------------------------------------------
    //!@{

    std::vector<std::string> m_report;    //!< 表示用の行
    double m_lastFps = 0.0;               //!< 平均の FPS
    double m_lastIntervalMax = 0.0;       //!< 間隔の最大 (ミリ秒)
    int m_lastHitches = 0;                //!< カクつきの回数

    //!@}
    //--------------------------------------------------------------
    //! @name ファイルへの書き出し
    //--------------------------------------------------------------
    //!@{

    FILE* m_log = nullptr;    //!< nullptr の場合は書き出さない

    //!@}
    //--------------------------------------------------------------
    //! @name 表示までの遅延の集計
    //--------------------------------------------------------------
    //!@{

    static constexpr UINT kPresentHistory = 16;    //!< 履歴の要素数

    //! Present の回数で割った余りを添字とする、フレームの開始時刻
    std::array<LARGE_INTEGER, kPresentHistory> m_presentStart{};

    UINT m_lastStatsPresent = 0;    //!< 最後に集計した Present の回数
    double m_latencySum = 0.0;      //!< 遅延の合計 (ミリ秒)
    double m_latencyMax = 0.0;      //!< 遅延の最大 (ミリ秒)
    int m_latencyCount = 0;         //!< 遅延を集計した回数

    //!@}
};

//============================================================================
//! @name 区間の計測のマクロ
//============================================================================
//!@{

//! 展開済みの引数を連結する。FRAME_PROFILER_CONCAT から呼び出す
#define FRAME_PROFILER_CONCAT2(a, b) a##b

//! __LINE__ を展開してから連結し、行ごとに別の変数名を作る
#define FRAME_PROFILER_CONCAT(a, b) FRAME_PROFILER_CONCAT2(a, b)

//! そのブロックの終わりまでの CPU の時間を、名前を付けた区間の時間に加える
#define PROFILE_CPU(name) FrameProfiler::CpuScope FRAME_PROFILER_CONCAT(profCpu_, __LINE__)(name)

//! そのブロックの終わりまでの GPU の時間を、名前を付けた区間の時間に加える
#define PROFILE_GPU(name) FrameProfiler::GpuScope FRAME_PROFILER_CONCAT(profGpu_, __LINE__)(name)

//! そのブロックの終わりまでの CPU と GPU の時間を、同じ名前の区間で測る
#define PROFILE_SCOPE(name) PROFILE_CPU(name); PROFILE_GPU(name)

//!@}

#include "imgui/imgui.h"

//----------------------------------------------------------------------------
//! 直近1秒のまとめを ImGui の「処理時間」ウィンドウに表示する
//----------------------------------------------------------------------------
inline void FrameProfiler::DrawImGui()
{
    // 初回だけ画面の右上寄りに置く。ImGuiWindowFlags_NoSavedSettings のため、位置と大きさは ini ファイルへ保存しない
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
