//----------------------------------------------------------------------------
//! @file   commontypes.h
//! @brief  プロジェクト全体で使う数学型の別名と円周率の定数
//----------------------------------------------------------------------------
#pragma once

#include    <DirectXMath.h>
#include    <wrl/client.h>
#include    <cstdint>
#include    <numbers>
#include    <SimpleMath.h>

//============================================================================
//! @name SimpleMath の型の別名
//============================================================================
//!@{

using Vector4 = DirectX::SimpleMath::Vector4;
using Vector3 = DirectX::SimpleMath::Vector3;
using Vector2 = DirectX::SimpleMath::Vector2;

using Matrix4x4 = DirectX::SimpleMath::Matrix;

using Color = DirectX::SimpleMath::Color;

using Quaternion = DirectX::SimpleMath::Quaternion;

//!@}

using Microsoft::WRL::ComPtr;    //!< COM の参照カウントを自動で管理するポインター。名前空間を書かずに使うための宣言

constexpr float PI = std::numbers::pi_v<float>;    //!< float 精度の円周率。ラジアンで表す角度の計算に使う
