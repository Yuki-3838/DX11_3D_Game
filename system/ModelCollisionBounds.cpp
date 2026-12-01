//----------------------------------------------------------------------------
//! @file   ModelCollisionBounds.cpp
//! @brief  モデルの頂点と描画用の SRT から当たり判定の AABB と OBB を作る関数群
//! @detail 判定の箱を読み込んだ頂点の寸法から作り、描画と同じ SRT で変換します。
//!         モデルの倍率や回転を変えても、表示されるモデルと判定の箱の位置がずれません。
//----------------------------------------------------------------------------
#include "collision.h"

#include <cmath>

namespace GM31::GE::Collision
{

    //----------------------------------------------------------------------------
    //! モデルの頂点の位置からローカル空間の AABB を求める
    //! @param  [in] vertices モデルのローカル空間の頂点の位置
    //! @return 全頂点を内包する最小の AABB。頂点が空の場合は原点に置いた大きさ 0 の箱
    //----------------------------------------------------------------------------
    BoundingBoxAABB BuildLocalAABBFromVertices(const std::vector<Vector3>& vertices)
    {
        if (vertices.empty())
            return { Vector3(0.0f, 0.0f, 0.0f), Vector3(0.0f, 0.0f, 0.0f) };

        // 最小値と最大値の初期値を原点ではなく最初の頂点にする
        // 原点を含めないため、原点から離れた位置にあるモデルでも判定の箱が原点まで広がらない
        Vector3 minimum = vertices.front();
        Vector3 maximum = vertices.front();
        for (const Vector3& vertex : vertices)
        {
            minimum = Vector3::Min(minimum, vertex);
            maximum = Vector3::Max(maximum, vertex);
        }
        return { minimum, maximum };
    }

    //----------------------------------------------------------------------------
    //! OBB を内包する最小のワールド軸平行の箱を求める
    //! @param  [in] obb ワールド空間の OBB
    //! @return obb を内包する最小のワールド空間の AABB
    //----------------------------------------------------------------------------
    BoundingBoxAABB BuildWorldAABBFromOBB(const BoundingBoxOBB& obb)
    {
        // OBB の3本の半軸をワールドの各軸へ投影した長さの和が、その軸方向の AABB の大きさの半分になる
        //   |axisX| * halfX + |axisY| * halfY + |axisZ| * halfZ
        const Vector3 half(
            std::abs(obb.axisX.x) * obb.lengthx * 0.5f +
            std::abs(obb.axisY.x) * obb.lengthy * 0.5f +
            std::abs(obb.axisZ.x) * obb.lengthz * 0.5f,
            std::abs(obb.axisX.y) * obb.lengthx * 0.5f +
            std::abs(obb.axisY.y) * obb.lengthy * 0.5f +
            std::abs(obb.axisZ.y) * obb.lengthz * 0.5f,
            std::abs(obb.axisX.z) * obb.lengthx * 0.5f +
            std::abs(obb.axisY.z) * obb.lengthy * 0.5f +
            std::abs(obb.axisZ.z) * obb.lengthz * 0.5f);
        return { obb.worldcenter - half, obb.worldcenter + half };
    }

    //----------------------------------------------------------------------------
    //! ローカル空間の AABB を描画と同じ SRT で変換し、ワールド空間の OBB を求める
    //! @param  [in] localBounds モデルのローカル空間の AABB
    //! @param  [in] transform   モデルの描画に使う SRT
    //! @return ワールド空間の OBB。min と max には、この OBB を内包するワールド空間の AABB が入る
    //----------------------------------------------------------------------------
    BoundingBoxOBB BuildWorldOBBFromLocalAABB(
        const BoundingBoxAABB& localBounds,
        const SRT& transform)
    {
        const Vector3 localCenter = (localBounds.min + localBounds.max) * 0.5f;
        const Vector3 localSize = localBounds.max - localBounds.min;
        const Matrix4x4 world = transform.GetMatrix();

        // SRT::GetMatrix は行ベクトルの順で計算するため、1～3行目は変換後のローカル X/Y/Z 軸に倍率を掛けたベクトルになる
        // 各行の長さを実効の倍率とし、正規化したベクトルを回転後の OBB の軸として使う
        Vector3 scaledAxisX(world._11, world._12, world._13);
        Vector3 scaledAxisY(world._21, world._22, world._23);
        Vector3 scaledAxisZ(world._31, world._32, world._33);
        const float scaleX = scaledAxisX.Length();
        const float scaleY = scaledAxisY.Length();
        const float scaleZ = scaledAxisZ.Length();

        // 倍率が 0 に近い軸は長さで割って正規化できないため、ワールドの軸で代える
        const Vector3 axisX = scaleX > 0.000001f
            ? scaledAxisX / scaleX : Vector3(1.0f, 0.0f, 0.0f);
        const Vector3 axisY = scaleY > 0.000001f
            ? scaledAxisY / scaleY : Vector3(0.0f, 1.0f, 0.0f);
        const Vector3 axisZ = scaleZ > 0.000001f
            ? scaledAxisZ / scaleZ : Vector3(0.0f, 0.0f, 1.0f);

        BoundingBoxOBB result{};
        result.center = localCenter;                                    // ローカル空間での箱の中心
        result.worldcenter = Vector3::Transform(localCenter, world);    // 行列全体で変換するため、メッシュの幾何中心と異なる原点や SRT のピボットにも対応できる
        result.axisX = axisX;                                           // 回転後のローカル X 軸。長さ 1
        result.axisY = axisY;                                           // 回転後のローカル Y 軸。長さ 1
        result.axisZ = axisZ;                                           // 回転後のローカル Z 軸。長さ 1
        result.lengthx = std::abs(localSize.x) * scaleX;                // axisX 方向の箱の全長 (半分の長さではない)。倍率を掛けたワールドの長さ
        result.lengthy = std::abs(localSize.y) * scaleY;                // axisY 方向の箱の全長 (半分の長さではない)。倍率を掛けたワールドの長さ
        result.lengthz = std::abs(localSize.z) * scaleZ;                // axisZ 方向の箱の全長 (半分の長さではない)。倍率を掛けたワールドの長さ

        const BoundingBoxAABB enclosingAabb = BuildWorldAABBFromOBB(result);
        result.min = enclosingAabb.min;    // OBB を内包するワールド空間の AABB の最小の角
        result.max = enclosingAabb.max;    // OBB を内包するワールド空間の AABB の最大の角
        return result;
    }
}    // namespace GM31::GE::Collision
