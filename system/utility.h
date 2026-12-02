//----------------------------------------------------------------------------
//! @file  utility.h
//! @brief 文字コードの変換、行列と回転の計算、乱数での点の生成をまとめた補助関数
//----------------------------------------------------------------------------
#pragma once

#include    "CommonTypes.h"
#include    <string>
#include    <filesystem>
#include    <assimp/scene.h>
#include    <directxmath.h>

namespace utility
{
    namespace fs = std::filesystem;

    //  UTF-16 の文字列を、システムの既定のコードページ (日本語の Windows では Shift_JIS) の文字列へ変換する
    //! @param  [in] src 変換する UTF-16 の文字列
    //! @return 変換した文字列。変換に失敗した場合は std::system_error を投げる
    std::string wide_to_multi_winapi(std::wstring const& src);

    //  UTF-8 の文字列を UTF-16 の文字列へ変換する
    //! @param  [in] src 変換する UTF-8 の文字列
    //! @return 変換した文字列。変換に失敗した場合は std::system_error を投げる
    std::wstring utf8_to_wide_winapi(std::string const& src);

    //  UTF-8 の文字列を、システムの既定のコードページの文字列へ変換する
    //! @param  [in] src 変換する UTF-8 の文字列
    //! @return 変換した文字列。変換に失敗した場合は std::system_error を投げる
    std::string utf8_to_multi_winapi(std::string const& src);

    //  assimp の行列を DirectX の行列へ変換する
    //! @param  [in] asimpmtx 列ベクトルを掛ける並びの assimp の行列
    //! @return 行ベクトルを掛ける並びへ転置した行列
    Matrix4x4 aiMtxToDxMtx(aiMatrix4x4 asimpmtx);

    //  常にカメラの方を向くビルボードのワールド行列を求める
    //! @param  [in] mtxView ビュー行列
    //! @return ビュー行列の回転を打ち消す回転だけを持つワールド行列。平行移動は含まない
    Matrix4x4 CaliculateBillBoardMtx(Matrix4x4 mtxView);

    //  start の向きを end の向きへ回す回転を求める。上方向は固定しない
    //! @param  [in] start 回す前の向き。正規化してから使う
    //! @param  [in] end   回した後の向き。正規化してから使う
    //! @return 回転のクォータニオン。2つの向きがほぼ同じ場合は回転なし
    Quaternion CreateTargetQuaternion(
        const Vector3 start,
        const Vector3 end);

    //  start から end への向きを Z 軸とし、up を上方向に保つ回転を求める
    //! @param  [in]  start 視点の位置
    //! @param  [in]  end   注視する位置
    //! @param  [in]  up    上方向
    //! @param  [out] mtx   同じ回転の行列。平行移動は含まない
    //! @return 回転のクォータニオン
    Quaternion CreateLookatQuaternion(
        Vector3 start,
        Vector3 end,
        Vector3 up,
        Matrix4x4& mtx);

    //  スクリーン座標と深度からワールド座標を求める
    //! @param  [in] screenPos      [xy_]: スクリーン座標（ピクセル）   [__z]: 深度 (minZ〜maxZ)
    //! @param  [in] viewportX      ビューポートの左端（ピクセル）
    //! @param  [in] viewportY      ビューポートの上端（ピクセル）
    //! @param  [in] viewportWidth  ビューポートの幅（ピクセル）
    //! @param  [in] viewportHeight ビューポートの高さ（ピクセル）
    //! @param  [in] minZ           ビューポートの深度の最小値
    //! @param  [in] maxZ           ビューポートの深度の最大値
    //! @param  [in] projection     プロジェクション行列
    //! @param  [in] view           ビュー行列
    //! @param  [in] world          ワールド行列。単位行列ならワールド座標が得られる
    //! @return 求めた座標
    Vector3 UnprojectSimpleMath(
        const Vector3& screenPos,
        float viewportX, float viewportY,
        float viewportWidth, float viewportHeight,
        float minZ, float maxZ,
        const Matrix4x4& projection,
        const Matrix4x4& view,
        const Matrix4x4& world);

    //  原点を頂点として上へ開く円錐の内側に、ランダムな点を作る
    //! @param  [in] radius 高さ height での円錐の半径
    //! @param  [in] height 円錐の高さ。点の高さは height の 10%〜100% の範囲
    //! @param  [in] num    作る点の数
    //! @return 作った点
    std::vector<Vector3> GeneratePointsInsideCone(
        float radius,
        float height,
        unsigned int num
    );

    //  XZ 平面上の円の内側に、ランダムな点を作る。Y は 0
    //! @param  [in] radius 円の半径。中心からの距離は radius の 10%〜100% の範囲
    //! @param  [in] num    作る点の数
    //! @return 作った点
    std::vector<Vector3> GenerateRandomPointInCircle(
        float radius,
        unsigned int num);

    //  UTF-16 の文字列を UTF-8 の文字列へ変換する
    //! @param  [in] ws 変換する UTF-16 の文字列
    //! @return 変換した文字列。空の文字列には空の文字列を返す
    std::string WideToUtf8(const std::wstring& ws);

    //  パスを UTF-8 の文字列へ変換する。日本語を含むパスも、システムの既定のコードページに依存せずに変換できる
    //! @param  [in] p 変換するパス
    //! @return UTF-8 のパスの文字列
    std::string PathToUtf8String(const fs::path& p);
}    // namespace utility