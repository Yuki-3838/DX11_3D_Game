// stb_image の実体。
// このファイルだけは Debug でも最適化してコンパイルする(DX11_3D_Game.vcxproj の stb.cpp の項目)。
// 最適化なしだと、騎士の 2048x2048 のテクスチャ9枚を展開するだけで約1.1秒かかり、
// 保存ファイル(cache/model)の無い初回のローディングが長くなっていた。
// 中身は外部のライブラリなので、ここで止めて調べることはまず無い。
#define STB_IMAGE_IMPLEMENTATION
#include    "stb_image.h"
