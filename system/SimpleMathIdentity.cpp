//----------------------------------------------------------------------------
//! @file   SimpleMathIdentity.cpp
//! @brief  DirectXTK の SimpleMath のうちヘッダーだけでは定義されない単位行列と単位クォータニオンの定義
//! @detail SimpleMath の static 定数 Matrix::Identity と Quaternion::Identity は、ヘッダーでは宣言だけで、定義は DirectXTK.lib にあります。
//!         DirectXTK.lib をリンクせずに SimpleMath のヘッダーだけを使うため、このファイルで定義します。
//----------------------------------------------------------------------------
#include <SimpleMath.h>

namespace DirectX::SimpleMath
{
const Matrix Matrix::Identity = Matrix(
    1.0f, 0.0f, 0.0f, 0.0f,
    0.0f, 1.0f, 0.0f, 0.0f,
    0.0f, 0.0f, 1.0f, 0.0f,
    0.0f, 0.0f, 0.0f, 1.0f);

const Quaternion Quaternion::Identity = Quaternion(0, 0, 0, 1);
}    // namespace DirectX::SimpleMath
