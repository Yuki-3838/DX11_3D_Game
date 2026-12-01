//----------------------------------------------------------------------------
//! @file   StartupLog.h
//! @brief  起動にかかる時間を段階ごとに標準出力へ記録する関数
//! @detail 起動直後の黒い画面が長いときに、どの段階に時間がかかっているかを調べるために使います。
//----------------------------------------------------------------------------
#pragma once

#include <chrono>
#include <iostream>

//  最初の呼び出しからの経過ミリ秒を、[Startup] を付けて標準出力へ書き出す
//! @param [in] label 計測した段階の名前。経過ミリ秒の後ろに続けて出力される
inline void LogStartup(const char* label)
{
    // 関数内の static のため、最初の呼び出しの時刻だけが保持され、以降の呼び出しの経過時間の基準になる
    static const auto start = std::chrono::steady_clock::now();
    const auto now = std::chrono::steady_clock::now();
    const long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - start).count();
    std::cout << "[Startup] " << ms << "ms " << label << std::endl;
}
