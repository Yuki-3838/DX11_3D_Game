//----------------------------------------------------------------------------
//! @file   collision.h
//! @brief  球・AABB・OBB・円柱・カプセルなどの境界形状と、その当たり判定と距離の計算
//----------------------------------------------------------------------------
#pragma once
#include    "CommonTypes.h"
#include    "transform.h"
#include    "C3DShape.h"
#include    "cplane.h"
#include    <algorithm>

namespace GM31 {namespace GE {namespace {}
    namespace Collision {

        //--------------------------------------------------------------
        //! 底面と上面の中心と半径で表す境界円柱
        //--------------------------------------------------------------
        struct BoundingCylinder {
            Vector3    bottom;                      //!< 底面の中心（ワールド座標）
            Vector3    top;                         //!< 上面の中心（ワールド座標）
            float      radius;                      //!< 半径
        };

        //--------------------------------------------------------------
        //! 中心と半径で表す境界球
        //--------------------------------------------------------------
        struct BoundingSphere {
            Vector3 center;                         //!< 中心（ワールド座標）
            float   radius;                         //!< 半径
        };

        //--------------------------------------------------------------
        //! 始点と終点で表す線分
        //--------------------------------------------------------------
        struct Segment {
            Vector3     startpoint;             //!< 始点。パラメーター t = 0 の位置
            Vector3     endpoint;               //!< 終点。パラメーター t = 1 の位置
        };

        //--------------------------------------------------------------
        //! 通る点と向きで表す直線
        //--------------------------------------------------------------
        struct Line {
            Vector3     point;                  //!< 直線上の任意の点
            Vector3     direction;              //!< 向き。正規化していなくてもよい
        };

        //--------------------------------------------------------------
        //! 座標軸に平行な境界ボックス（AABB）
        //--------------------------------------------------------------
        struct BoundingBoxAABB {
            Vector3 min;                            //!< 各成分の最小値
            Vector3 max;                            //!< 各成分の最大値
        };

        //--------------------------------------------------------------
        //! 回転した境界ボックス（OBB）
        //! @detail 継承した min と max には、このOBBを含むワールドの AABB を入れます。
        //--------------------------------------------------------------
        struct BoundingBoxOBB : public BoundingBoxAABB {
            Vector3 center;                         //!< ローカル座標での中心
            Vector3 worldcenter;                    //!< ワールド座標での中心

            Vector3 axisX;                          //!< ローカルの X 軸のワールドでの向き。正規化済み
            Vector3 axisY;                          //!< ローカルの Y 軸のワールドでの向き。正規化済み
            Vector3 axisZ;                          //!< ローカルの Z 軸のワールドでの向き。正規化済み

            float   lengthx;                        //!< axisX 方向の辺の長さ（半分ではない）
            float   lengthy;                        //!< axisY 方向の辺の長さ（半分ではない）
            float   lengthz;                        //!< axisZ 方向の辺の長さ（半分ではない）
        };

        //--------------------------------------------------------------
        //! 中心線の線分と半径で表す境界カプセル
        //--------------------------------------------------------------
        struct BoundingCapsule {
            Vector3     startpoint;             //!< 中心線の始点（ワールド座標）
            Vector3     endpoint;               //!< 中心線の終点（ワールド座標）
            float       radius;                 //!< 半径
        };

        //  2つの球が接しているか重なっているかを判定する
        //! @retval true  中心間の距離が半径の和以下
        //! @retval false 離れている
        bool CollisionSphere(BoundingSphere p1, BoundingSphere p2);

        //  2つの AABB が重なっているかを判定する。面が接している場合も重なりとする
        //! @retval true  重なっている
        //! @retval false 離れている
        bool CollisionAABB(BoundingBoxAABB p1, BoundingBoxAABB p2);

        //  中心と大きさから AABB を作る
        //! @param  [in] centerposition 中心（ワールド座標）
        //! @param  [in] width          X 方向の長さ。負の値は絶対値として扱う
        //! @param  [in] height         Y 方向の長さ。負の値は絶対値として扱う
        //! @param  [in] depth          Z 方向の長さ。負の値は絶対値として扱う
        BoundingBoxAABB SetAABB(Vector3 centerposition, float width, float height, float depth);

        //  線分を延ばした直線と点の距離を求める
        //! @param  [in]  point             点
        //! @param  [in]  segment           直線の向きを決める線分。始点と終点が一致していてはならない
        //! @param  [out] intersectionpoint 点から直線へ下ろした垂線の足
        //! @param  [out] t                 垂線の足の位置。始点が 0、終点が 1 で、線分の外は範囲外の値
        //! @return 点と垂線の足の距離
        float calcPointLineDist(
            const Vector3& point,
            const Segment& segment,
            Vector3& intersectionpoint,
            float& t);

        //  線分を延ばした直線と点の距離を求める
        float calcPointLineDist(
            const Vector3& point,
            const Segment& segment,
            Vector3& intersectionpoint,
            float& t);

        //  線分と点の距離を求める
        //! @param  [in]  p                 点
        //! @param  [in]  segment           線分
        //! @param  [out] intersectionpoint 線分上で点に最も近い位置
        //! @param  [out] t                 垂線の足の位置。始点が 0、終点が 1 で、線分の外は範囲外の値のまま返す
        //! @return 点と intersectionpoint の距離
        float calcPointSegmentDist(
            const Vector3& p,
            const Segment& segment,
            Vector3& intersectionpoint,
            float& t);

        //  円柱と球の当たりを判定する
        //! @retval true  当たっている
        //! @retval false 離れている
        bool CollisionSphereCylinder(
            BoundingSphere sphere,
            BoundingCylinder cylinder);

        //  AABB の中または表面で、点に最も近い位置を求める
        //! @param  [in]  p    点
        //! @param  [in]  aabb AABB
        //! @param  [out] q    最も近い位置。点が AABB の中にある場合は点そのもの
        void ClosestPtPointAABB(Vector3 p, BoundingBoxAABB aabb, Vector3& q);

        //  AABB と点の距離の2乗を求める。点が AABB の中にある場合は 0
        float SqDistPointAABB(Vector3 p, BoundingBoxAABB aabb);

        //  AABB と球の当たりを判定する
        //! @retval true  当たっている
        //! @retval false 離れているか、ちょうど接している
        bool CollisionSphereAABB(
            BoundingSphere sphere,
            BoundingBoxAABB aabb);

        //  OBB の中または表面で、点に最も近い位置を求める
        //! @param  [in]  point  点
        //! @param  [in]  obb    OBB。軸は正規化済みであること
        //! @param  [out] answer 最も近い位置（ワールド座標）
        void ClosestPtPointOBB(Vector3 point, BoundingBoxOBB obb, Vector3& answer);

        //  OBB と点の距離を求める。点が OBB の中にある場合は 0
        float DistPointOBB(Vector3 point, BoundingBoxOBB obb);

        //  回転角と中心と大きさから OBB を作る
        //! @param  [in] rot    回転角（ラジアン）。x がピッチ、y がヨー、z がロール
        //! @param  [in] pos    中心（ワールド座標）
        //! @param  [in] width  axisX 方向の長さ
        //! @param  [in] height axisY 方向の長さ
        //! @param  [in] depth  axisZ 方向の長さ
        //! @detail min と max には回転を含まない AABB が入ります。
        BoundingBoxOBB SetOBB(
            Vector3 rot,
            Vector3 pos,
            float width,
            float height,
            float depth);

        //  モデルの頂点の位置から、ローカル座標の境界ボックスを作る（定義は ModelCollisionBounds.cpp）
        //! @param  [in] vertices モデルのローカル座標の頂点。空の場合は大きさ 0 の箱を返す
        BoundingBoxAABB BuildLocalAABBFromVertices(const std::vector<Vector3>& vertices);

        //  ローカル座標の境界ボックスを、描画と同じ SRT でワールドの OBB へ変換する（定義は ModelCollisionBounds.cpp）
        //! @param  [in] localBounds ローカル座標の境界ボックス
        //! @param  [in] transform   描画に使うのと同じ SRT。拡大縮小は辺の長さへ反映する
        //! @return ワールドの OBB。min と max にはこの OBB を含むワールドの AABB が入る
        BoundingBoxOBB BuildWorldOBBFromLocalAABB(
            const BoundingBoxAABB& localBounds,
            const SRT& transform);

        //  OBB を含む、ワールドの座標軸に平行な最小の箱を求める（定義は ModelCollisionBounds.cpp）
        BoundingBoxAABB BuildWorldAABBFromOBB(const BoundingBoxOBB& obb);

        //  OBB と球の当たりを判定する
        //! @retval true  当たっている
        //! @retval false 離れているか、ちょうど接している
        bool CollisionSphereOBB(
            BoundingSphere sphere,
            BoundingBoxOBB obb);

        //  2つのカプセルの当たりを判定する
        //! @retval true  当たっている
        //! @retval false 離れているか、ちょうど接している
        bool CollisionCapsule(BoundingCapsule p1, BoundingCapsule p2);

        //  2つの線分の最短距離と、最短距離を与える線分上の点を求める
        //! @param  [in]  seg1 1つ目の線分
        //! @param  [in]  seg2 2つ目の線分
        //! @param  [out] s    seg1 上の最も近い点の位置。始点が 0、終点が 1
        //! @param  [out] t    seg2 上の最も近い点の位置。始点が 0、終点が 1
        //! @param  [out] p1   seg1 上の最も近い点
        //! @param  [out] p2   seg2 上の最も近い点
        //! @return p1 と p2 の距離
        float ClosestPtSegmentSegment(
            const Segment& seg1,
            const Segment& seg2,
            float& s,
            float& t,
            Vector3& p1,
            Vector3& p2);

        //  頂点を回転させた後の AABB を求める
        //! @param  [in] vertices 頂点。空であってはならない
        //! @param  [in] transform 回転だけを使い、拡大縮小と平行移動は使わない
        //! @detail 結果には原点 (0, 0, 0) も含まれます。
        BoundingBoxAABB calcAABB(
            const std::vector<Vector3>& vertices,
            SRT transform);

        //  AABB の8つの頂点を返す
        std::vector<Vector3> GetCorners(const BoundingBoxAABB& box);

        //  AABB の8つの頂点を SRT で変換し、それを含む AABB を求める
        BoundingBoxAABB TransformAABB(
            const BoundingBoxAABB& inAABB,
            SRT transform);

        //  2つの OBB の当たりを判定する
        //! @retval true  常に true。分離軸による判定は実装していない
        bool CollisionOBB(
            const BoundingBoxOBB& obbA,
            const BoundingBoxOBB& obbB);

        //  描画用の円柱の大きさと姿勢から境界円柱を作る
        //! @param  [in] transform 円柱の姿勢。pos が底面の中心、回転後の上方向が軸の向き
        //! @param  [in] cylinder  描画用の円柱。半径と高さを使う
        BoundingCylinder SetBoundingCylinder(
            SRT transform,
            Cylinder cylinder);

        //  2つの円柱の当たりを、中心線の線分同士の最短距離と半径の和で判定する
        //! @retval true  当たっている
        //! @retval false 離れている
        bool CollisionCylinder(
            const BoundingCylinder& Cylinder1,
            const BoundingCylinder& Cylinder2);

        //  点が線分の上にあるかを判定する
        //! @param  [in] seg     線分
        //! @param  [in] point   点
        //! @param  [in] epsilon 直線からのずれの許容量
        //! @retval true         線分の上にある
        //! @retval false        線分の上にない
        bool isPointOnSegment(
            const Segment& seg,
            const Vector3& point,
            float epsilon = 1e-6f);

        //  2つの直線の最短距離と、最短距離を与える直線上の点を求める
        //! @param  [in]  line1 1つ目の直線
        //! @param  [in]  line2 2つ目の直線
        //! @param  [out] s     line1 上の最も近い点のパラメーター。範囲の制限なし
        //! @param  [out] t     line2 上の最も近い点のパラメーター。範囲の制限なし
        //! @param  [out] p1    line1 上の最も近い点
        //! @param  [out] p2    line2 上の最も近い点
        //! @return p1 と p2 の距離
        //! @detail 2つの直線が平行な場合は s を 0 にして t を求めます。
        float ClosestDistanceBetweenLines(
            const Line& line1,
            const Line& line2,
            float& s,
            float& t,
            Vector3& p1,
            Vector3& p2);

        //  2つの円柱の当たりを、上下の端の円と側面まで含めて判定する
        //! @retval true  当たっている
        //! @retval false 離れている
        bool PreciseCylinderCollision(
            const BoundingCylinder& Cylinder1,
            const BoundingCylinder& Cylinder2);

        //  other の上下の端の中心が、cylinderSide の側面に触れているかを判定する
        //! @retval true  触れている
        //! @retval false 触れていない
        bool CylinderSideIntersect(
            const BoundingCylinder& cylinderSide,
            const BoundingCylinder& other);

        //  姿勢と大きさから境界カプセルを作る
        //! @param  [in] transform カプセルの姿勢。pos が中心線の始点、回転後の上方向が中心線の向き
        //! @param  [in] radius    半径
        //! @param  [in] height    中心線の長さ
        BoundingCapsule SetBoundingCapsule(
            SRT transform,
            float radius,
            float height);

        //  頂点を SRT で変換した後の境界球を求める
        //! @param  [in] vertices  頂点。空の場合は半径 0 の球を返す
        //! @param  [in] transform 頂点の変換
        //! @detail 中心は変換後の頂点の AABB の中心で、半径はそこから最も遠い頂点までの距離です。
        BoundingSphere calcBSphere(
            const std::vector<Vector3>& vertices,
            SRT transform);

        //  直線と平面の交点を求める
        //! @param  [in]  plane 平面の方程式の係数。a、b、c は正規化した法線
        //! @param  [in]  p0    直線の起点
        //! @param  [in]  wv    直線の向き
        //! @param  [out] t     交点の位置。ans = p0 + t × wv
        //! @param  [out] ans   交点
        //! @retval true        交点がある
        //! @retval false       直線と平面が平行
        bool LinetoPlaneCross(
            const Plane& plane,
            const Vector3& p0,
            const Vector3& wv,
            float& t,
            Vector3& ans);

        //  点が三角形の内側にあるかを判定する
        //! @param  [in] a 三角形の頂点
        //! @param  [in] b 三角形の頂点
        //! @param  [in] c 三角形の頂点
        //! @param  [in] p 点。三角形と同じ平面上にあること
        //! @retval true   内側か辺の上にある
        //! @retval false  外側にある
        bool CheckInTriangle(
            const Vector3& a,
            const Vector3& b,
            const Vector3& c,
            const Vector3& p);

    }    // namespace Collision
}}    // namespace GM31::GE
