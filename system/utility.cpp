//----------------------------------------------------------------------------
//! @file  utility.cpp
//! @brief 文字コードの変換、行列と回転の計算、乱数での点の生成をまとめた補助関数の実装
//----------------------------------------------------------------------------
#include    "CommonTypes.h"
#include    "utility.h"
#include    <filesystem>
#include    <string>
#include    <Windows.h>
#include    <random>
#include    <assimp/scene.h>

namespace utility {

    //----------------------------------------------------------------------------
    //! ファイルのパスから、そのファイルがあるディレクトリのパスを取得する
    //! @param  [in] path ファイルのパス
    //! @return ディレクトリのパス
    //----------------------------------------------------------------------------
    std::filesystem::path get_directory(const std::string& path) {
        return std::filesystem::path(path).parent_path();
    }

    //----------------------------------------------------------------------------
    //! UTF-8 のファイルのパスから、そのファイルがあるディレクトリのパスを取得する
    //! @param  [in] path ファイルのパス
    //! @return ディレクトリのパス
    //----------------------------------------------------------------------------
    std::filesystem::path get_directory(const std::u8string& path) {
        return std::filesystem::path(path).parent_path();
    }

    //----------------------------------------------------------------------------
    //! UTF-16 のファイルのパスから、そのファイルがあるディレクトリのパスを取得する
    //! @param  [in] path ファイルのパス
    //! @return ディレクトリのパス
    //----------------------------------------------------------------------------
    std::filesystem::path get_directory(const std::wstring& path) {
        return std::filesystem::path(path).parent_path();
    }

    //----------------------------------------------------------------------------
    //! UTF-16 の文字列を、システムの既定のコードページ (日本語の Windows では Shift_JIS) の文字列へ変換する
    //----------------------------------------------------------------------------
    std::string wide_to_multi_winapi(std::wstring const& src)
    {
        // 1回目の呼び出しで終端の文字を含む変換後の長さを求め、2回目で変換する
        auto const dest_size = ::WideCharToMultiByte(
            CP_ACP,
            0U,
            src.data(),
            -1,
            nullptr,
            0,
            nullptr,
            nullptr);
        std::vector<char> dest(dest_size, '\0');
        if (::WideCharToMultiByte(
            CP_ACP,
            0U,
            src.data(),
            -1,
            dest.data(),
            static_cast<int>(dest.size()),
            nullptr,
            nullptr) == 0) {
            throw std::system_error{ static_cast<int>(::GetLastError()), std::system_category() };
        }
        // 終端の文字を文字列に含めない
        dest.resize(std::char_traits<char>::length(dest.data()));
        dest.shrink_to_fit();
        return std::string(dest.begin(), dest.end());
    }

    //----------------------------------------------------------------------------
    //! UTF-8 の文字列を UTF-16 の文字列へ変換する
    //----------------------------------------------------------------------------
    std::wstring utf8_to_wide_winapi(std::string const& src)
    {
        // 1回目の呼び出しで終端の文字を含む変換後の長さを求め、2回目で変換する
        auto const dest_size = ::MultiByteToWideChar(
            CP_UTF8,
            0U,
            src.data(),
            -1,
            nullptr,
            0U);
        std::vector<wchar_t> dest(dest_size, L'\0');
        if (::MultiByteToWideChar(CP_UTF8, 0U, src.data(), -1, dest.data(), static_cast<int>(dest.size())) == 0) {
            throw std::system_error{ static_cast<int>(::GetLastError()), std::system_category() };
        }
        // 終端の文字を文字列に含めない
        dest.resize(std::char_traits<wchar_t>::length(dest.data()));
        dest.shrink_to_fit();
        return std::wstring(dest.begin(), dest.end());
    }

    //----------------------------------------------------------------------------
    //! UTF-8 の文字列を、システムの既定のコードページの文字列へ変換する
    //----------------------------------------------------------------------------
    std::string utf8_to_multi_winapi(std::string const& src)
    {
        // Windows API には UTF-8 から直接変換する関数がないため、UTF-16 を経由する
        auto const wide = utf8_to_wide_winapi(src);
        return wide_to_multi_winapi(wide);
    }

    //----------------------------------------------------------------------------
    //! assimp の行列を DirectX の行列へ変換する
    //----------------------------------------------------------------------------
    Matrix4x4 aiMtxToDxMtx(aiMatrix4x4 asimpmtx)
    {
        Matrix4x4 dxmtx;

        // assimp は列ベクトル、DirectX は行ベクトルを掛ける並びのため、転置して代入する
        dxmtx._11 = asimpmtx.a1; dxmtx._12 = asimpmtx.b1; dxmtx._13 = asimpmtx.c1; dxmtx._14 = asimpmtx.d1;
        dxmtx._21 = asimpmtx.a2; dxmtx._22 = asimpmtx.b2; dxmtx._23 = asimpmtx.c2; dxmtx._24 = asimpmtx.d2;
        dxmtx._31 = asimpmtx.a3; dxmtx._32 = asimpmtx.b3; dxmtx._33 = asimpmtx.c3; dxmtx._34 = asimpmtx.d3;
        dxmtx._41 = asimpmtx.a4; dxmtx._42 = asimpmtx.b4; dxmtx._43 = asimpmtx.c4; dxmtx._44 = asimpmtx.d4;
        return dxmtx;
    }

    //----------------------------------------------------------------------------
    //! 常にカメラの方を向くビルボードのワールド行列を求める
    //----------------------------------------------------------------------------
    Matrix4x4 CaliculateBillBoardMtx(Matrix4x4 mtxView)
    {
        Matrix4x4 mtxWorld = Matrix4x4::Identity;

        // 回転行列の逆行列は転置行列なので、ビュー行列の回転の部分を転置してカメラの回転を打ち消す
        mtxWorld._11 = mtxView._11;
        mtxWorld._12 = mtxView._21;
        mtxWorld._13 = mtxView._31;
        mtxWorld._21 = mtxView._12;
        mtxWorld._22 = mtxView._22;
        mtxWorld._23 = mtxView._32;
        mtxWorld._31 = mtxView._13;
        mtxWorld._32 = mtxView._23;
        mtxWorld._33 = mtxView._33;

        return mtxWorld;
    }

    //----------------------------------------------------------------------------
    //! start の向きを end の向きへ回す回転を求める。上方向は固定しない
    //----------------------------------------------------------------------------
    Quaternion CreateTargetQuaternion(
        const Vector3 start,
        const Vector3 end)
    {

        Vector3 normalizedStart = start;
        Vector3 normalizedEnd = end;

        normalizedStart.Normalize();
        normalizedEnd.Normalize();

        Vector3 cross = normalizedStart.Cross(normalizedEnd);
        float dotFloat = normalizedStart.Dot(normalizedEnd);

        // 2つの向きがほぼ反対の場合は外積が 0 に近く回転軸が決まらないため、start に直交する軸で180度回す
        // start が X 軸とほぼ平行で X 軸との外積が短い場合は、Y 軸を回転軸にする
        if (dotFloat < -0.999999f) {
            Vector3 orthogonal = normalizedStart.Cross(Vector3(1.0f, 0.0f, 0.0f));

            if (orthogonal.LengthSquared() < 0.1f) {
                orthogonal = Vector3(0.0f, 1.0f, 0.0f);
            }
            orthogonal.Normalize();
            return Quaternion::CreateFromAxisAngle(orthogonal, DirectX::XM_PI);
        }

        // 2つの向きがほぼ同じ場合も外積から回転軸が決まらないため、回転なし (0度の回転) を返す
        if (dotFloat > 0.999999f) {
            Vector3 orthogonal = normalizedStart.Cross(Vector3(1.0f, 0.0f, 0.0f));

            if (orthogonal.LengthSquared() < 0.1f) {
                orthogonal = Vector3(0.0f, 1.0f, 0.0f);
            }
            orthogonal.Normalize();
            return Quaternion::CreateFromAxisAngle(orthogonal, 0.0f);
        }

        float angle = acosf(dotFloat);
        cross.Normalize();
        return Quaternion::CreateFromAxisAngle(cross, angle);
    }

    //----------------------------------------------------------------------------
    //! start から end への向きを Z 軸とし、up を上方向に保つ回転を求める
    //----------------------------------------------------------------------------
    Quaternion CreateLookatQuaternion(
        const Vector3 start,
        const Vector3 end,
        const Vector3 up,
        Matrix4x4& mtx)
    {

        Vector3 axisx{};
        Vector3 axisy{};
        Vector3 axisz=(end-start);

        // up と Z 軸の両方に直交する X 軸を先に求め、Y 軸は Z 軸と X 軸から求め直す
        // up は Z 軸と直交するとは限らないため、Y 軸にそのまま使わない
        axisx = up.Cross(axisz);

        axisy = axisz.Cross(axisx);

        axisx.Normalize();
        axisy.Normalize();
        axisz.Normalize();

        mtx = Matrix4x4::Identity;

        mtx._11 = axisx.x;
        mtx._12 = axisx.y;
        mtx._13 = axisx.z;

        mtx._21 = axisy.x;
        mtx._22 = axisy.y;
        mtx._23 = axisy.z;

        mtx._31 = axisz.x;
        mtx._32 = axisz.y;
        mtx._33 = axisz.z;

        return Quaternion::CreateFromRotationMatrix(mtx);
    }

    //----------------------------------------------------------------------------
    //! スクリーン座標と深度からワールド座標を求める
    //----------------------------------------------------------------------------
    Vector3 UnprojectSimpleMath(
        const Vector3& screenPos,
        float viewportX, float viewportY,
        float viewportWidth, float viewportHeight,
        float minZ, float maxZ,
        const Matrix4x4& projection,
        const Matrix4x4& view,
        const Matrix4x4& world)
    {
        DirectX::XMVECTOR v = DirectX::XMVectorSet(screenPos.x, screenPos.y, screenPos.z, 1.0f);

        v = DirectX::XMVector3Unproject(
            v,
            viewportX, viewportY,
            viewportWidth, viewportHeight,
            minZ, maxZ,
            projection,
            view,
            world
        );

        Vector3 worldPos;
        XMStoreFloat3(&worldPos, v);
    
        return worldPos;
    }
    
    //----------------------------------------------------------------------------
    //! XZ 平面上の円の内側に、ランダムな点を作る。Y は 0
    //----------------------------------------------------------------------------
    std::vector<Vector3> GenerateRandomPointInCircle(
        float radius,
        unsigned int num) {

        std::vector<Vector3> points{};

        std::random_device rd;
        std::mt19937    mt(rd());

        std::uniform_real_distribution<float> distazumith(0, 2 * PI);
        // 中心からの距離の下限を半径の10%にして、中心の1点に重ならないようにする
        std::uniform_real_distribution<float> distradius(radius * 0.1f, radius);

        points.resize(num);

        for (auto& p : points) {
            float azumith = distazumith(mt);    // 方位角（ラジアン、0〜2π）
            float radius = distradius(mt);      // 中心からの距離

            p.x = radius * cosf(azumith);
            p.z = radius * sinf(azumith);
            p.y = 0.0f;
        }

        return points;
    }

    //----------------------------------------------------------------------------
    //! 原点を頂点として上へ開く円錐の内側に、ランダムな点を作る
    //----------------------------------------------------------------------------
    std::vector<Vector3> GeneratePointsInsideCone(
        float radius,
        float height,
        unsigned int num
    )
    {
        std::vector<Vector3> points{};

        std::random_device rd;
        std::mt19937    mt(rd());

        std::uniform_real_distribution<float> distheight(height * 0.1f, height);
        points = GenerateRandomPointInCircle(radius, num);

        // 円の内側の点に高さを与え、その高さでの円錐の断面の半径に収まるよう水平の位置を縮める
        for (auto& p : points)
        {
            p.y = distheight(mt);
            // 断面の半径 r は高さに比例する (height : radius = p.y : r)
            float r = radius * p.y / height;
            p.x = p.x * r / radius;
            p.z = p.z * r / radius;
        }

        return points;
    }

    //----------------------------------------------------------------------------
    //! UTF-16 の文字列を UTF-8 の文字列へ変換する
    //----------------------------------------------------------------------------
    std::string WideToUtf8(const std::wstring& ws)
    {
        if (ws.empty()) return {};
        const int sizeNeeded = ::WideCharToMultiByte(
            CP_UTF8, 0,
            ws.data(), (int)ws.size(),
            nullptr, 0,
            nullptr, nullptr);

        std::string result(sizeNeeded, '\0');
        ::WideCharToMultiByte(
            CP_UTF8, 0,
            ws.data(), (int)ws.size(),
            result.data(), sizeNeeded,
            nullptr, nullptr);
        return result;
    }

    //----------------------------------------------------------------------------
    //! パスを UTF-8 の文字列へ変換する。日本語を含むパスも、システムの既定のコードページに依存せずに変換できる
    //----------------------------------------------------------------------------
    std::string PathToUtf8String(const std::filesystem::path& p)
    {
        // Windows のパスは UTF-16 で保持されているため、UTF-16 から変換すると日本語も文字化けしない
        return WideToUtf8(p.wstring());
    }
}    // namespace utility
