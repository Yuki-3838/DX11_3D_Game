//----------------------------------------------------------------------------
//! @file   main.h
//! @brief  アプリケーション全体で使う標準ヘッダーの読み込みと、描画の解像度の定数
//----------------------------------------------------------------------------
#pragma once

#define _CRT_SECURE_NO_WARNINGS    //!< C ランタイムの安全でない関数への警告を出さない
#include <stdio.h>
#include <windows.h>
#include <assert.h>
#include <functional>
#include <locale.h>
#include <string>
#include <cstdint>

#pragma warning(push)
#pragma warning(disable:4005)

#pragma warning(pop)

//============================================================================
//! @name 描画の解像度
//============================================================================
//!@{

constexpr uint32_t SCREEN_WIDTH = 1920;     //!< 描画の幅(ピクセル)
constexpr uint32_t SCREEN_HEIGHT = 1080;    //!< 描画の高さ(ピクセル)

//!@}
