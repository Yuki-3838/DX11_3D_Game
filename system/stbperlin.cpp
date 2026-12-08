//----------------------------------------------------------------------------
//! @file   stbperlin.cpp
//! @brief  stb_perlin.h のパーリンノイズ関数の定義を置く翻訳単位
//! @detail stb_perlin.h はヘッダーだけで構成されるライブラリで、STB_PERLIN_IMPLEMENTATION を定義して include した翻訳単位にだけ関数の定義が展開されます。
//!         この定義を1つの cpp に限ると、関数の多重定義によるリンクエラーが起きません。
//----------------------------------------------------------------------------
#define STB_PERLIN_IMPLEMENTATION
#include "../system/stb_perlin.h"
