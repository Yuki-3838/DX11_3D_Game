//----------------------------------------------------------------------------
//! @file  collision.cpp
//! @brief 球・AABB・OBB・円柱・カプセルなどの境界形状の当たり判定と距離の計算
//----------------------------------------------------------------------------
#include    "commontypes.h"
#include    "collision.h"

namespace GM31 {
    namespace GE {
        namespace {}
        namespace Collision {

            //----------------------------------------------------------------------------
            //! 分離軸へ投影した2つの OBB の長さを比べ、重なっているかを判定する
            //! @param  [in] ObbA        1つ目の OBB
            //! @param  [in] ObbB        2つ目の OBB
            //! @param  [in] vecSeparate 分離軸
            //! @param  [in] vecDistance 2つの OBB の中心を結んだベクトル
            //! @retval true             常に true。分離軸による判定は実装していない
            //----------------------------------------------------------------------------
            bool CompareLengthOBB(
                const BoundingBoxOBB& ObbA,
                const BoundingBoxOBB& ObbB,
                const Vector3& vecSeparate,
                const Vector3& vecDistance)
            {
                return true;
            }

            //----------------------------------------------------------------------------
            //! 線分を中心線とし、XY 平面上で線分に直交する方向へ指定の幅を持つ四角形の4頂点を求める
            //! @param  [in]  startpos 線分の始点
            //! @param  [in]  endpos   線分の終点
            //! @param  [out] v        4頂点の書き込み先。始点の片側、終点の片側、始点の反対側、終点の反対側の順
            //! @param  [in]  width    四角形の幅
            //----------------------------------------------------------------------------
            void CalcQuadOrientedLine(
                Vector3 startpos,
                Vector3 endpos,
                Vector3* v,
                float width)
            {

                // 線分と Z 軸の両方に直交する向きへ幅を広げる
                Vector3 zaxis(0, 0, 1);
                Vector3 line = endpos - startpos;

                Vector3 ans;
                ans = line.Cross(zaxis);
                ans.Normalize();

                Vector3 startposplus = startpos + ans * width / 2.0f;
                Vector3 startposminus = startpos - ans * width / 2.0f;

                Vector3 endposplus = endpos + ans * width / 2.0f;
                Vector3 endposminus = endpos - ans * width / 2.0f;

                v[0] = startposplus;
                v[1] = endposplus;

                v[2] = startposminus;
                v[3] = endposminus;

            }

            //----------------------------------------------------------------------------
            //! 線分を中心線とし、線分と up の両方に直交する方向へ指定の幅を持つ四角形の4頂点を求める
            //! @param  [in]  startpos 線分の始点
            //! @param  [in]  endpos   線分の終点
            //! @param  [in]  up       四角形の面の法線にあたる向き。線分と平行であってはならない
            //! @param  [out] v        4頂点の書き込み先。始点の片側、終点の片側、始点の反対側、終点の反対側の順
            //! @param  [in]  width    四角形の幅
            //----------------------------------------------------------------------------
            void CalcQuadOrientedLine(
                Vector3 startpos,
                Vector3 endpos,
                Vector3 up,
                Vector3* v,
                float width)
            {

                Vector3 zaxis = up;
                Vector3 line = endpos - startpos;

                Vector3 ans;
                ans = line.Cross(zaxis);
                ans.Normalize();

                Vector3 startposplus = startpos + ans * width / 2.0f;
                Vector3 startposminus = startpos - ans * width / 2.0f;

                Vector3 endposplus = endpos + ans * width / 2.0f;
                Vector3 endposminus = endpos - ans * width / 2.0f;

                v[0] = startposplus;
                v[1] = endposplus;

                v[2] = startposminus;
                v[3] = endposminus;

            }



            //----------------------------------------------------------------------------
            //! 線分を延ばした直線と点の距離を求める
            //----------------------------------------------------------------------------
            float calcPointLineDist(
                const Vector3& point,
                const Segment& segment,
                Vector3& intersectionpoint,
                float& t) {

                float distance = 0.0f;

                double ABx = segment.endpoint.x - segment.startpoint.x;
                double ABy = segment.endpoint.y - segment.startpoint.y;
                double ABz = segment.endpoint.z - segment.startpoint.z;

                double APx = point.x - segment.startpoint.x;
                double APy = point.y - segment.startpoint.y;
                double APz = point.z - segment.startpoint.z;

                double AB2 = ABx * ABx + ABy * ABy + ABz * ABz;    // 線分 AB の長さの2乗

                double ABdotAP = ABx * APx + ABy * APy + ABz * APz;

                // AP を AB へ射影した長さを AB の長さで割った、垂線の足の位置。始点が 0、終点が 1
                double tt = ABdotAP / AB2;

                intersectionpoint.x = static_cast<float>(segment.startpoint.x + ABx * tt);
                intersectionpoint.y = static_cast<float>(segment.startpoint.y + ABy * tt);
                intersectionpoint.z = static_cast<float>(segment.startpoint.z + ABz * tt);

                t = static_cast<float>(tt);
                distance = (intersectionpoint - point).Length();
                return distance;
            }

            //----------------------------------------------------------------------------
            //! 線分と点の距離を求める
            //----------------------------------------------------------------------------
            float calcPointSegmentDist(
                const Vector3& p,
                const Segment& segment,
                Vector3& intersectionpoint,
                float& t) {

                float distance = calcPointLineDist(p, segment, intersectionpoint, t);

                // 垂線の足が始点より外側にある場合は、始点が線分上で最も近い点
                if (t < 0.0f) {

                    intersectionpoint = segment.startpoint;

                    float l = (p - intersectionpoint).Length();

                    return l;
                }

                // 垂線の足が終点より外側にある場合は、終点が線分上で最も近い点
                if (t > 1.0f) {

                    intersectionpoint = segment.endpoint;

                    float l = (p - intersectionpoint).Length();

                    return l;
                }

                return distance;
            }

            //----------------------------------------------------------------------------
            //! 円柱と球の当たりを判定する
            //----------------------------------------------------------------------------
            bool CollisionSphereCylinder(BoundingSphere sphere, BoundingCylinder cylinder)
            {
                Vector3 intersectionpoint;    // 円柱の中心線上で、球の中心に最も近い点
                float t{};

                Segment seg;
                seg.startpoint = cylinder.bottom;
                seg.endpoint = cylinder.top;

                float length = calcPointSegmentDist(
                    sphere.center,
                    seg,
                    intersectionpoint,
                    t);

                // 球の中心と中心線の距離が半径の和より大きい場合は、どの向きでも当たらない
                if (length > sphere.radius + cylinder.radius) {
                    return false;
                }

                // 球の中心が底面より外側にある場合は、円柱を囲む箱と球の距離で判定する
                if (t < 0) {
                    BoundingBoxAABB aabb;

                    aabb.max.x = cylinder.top.x + cylinder.radius;
                    aabb.max.y = cylinder.top.y;
                    aabb.max.z = cylinder.top.z + cylinder.radius;

                    aabb.min.x = cylinder.bottom.x - cylinder.radius;
                    aabb.min.y = cylinder.bottom.y;
                    aabb.min.z = cylinder.bottom.z - cylinder.radius;

                    float length = SqDistPointAABB(sphere.center, aabb);
                    length = sqrt(length);

                    if (length < sphere.radius) {
                        return true;
                    }
                }
                // 球の中心が上面より外側にある場合も、円柱を囲む箱と球の距離で判定する
                else if (t > 1) {
                    BoundingBoxAABB aabb;

                    aabb.max.x = cylinder.top.x + cylinder.radius;
                    aabb.max.y = cylinder.top.y;
                    aabb.max.z = cylinder.top.z + cylinder.radius;

                    aabb.min.x = cylinder.bottom.x - cylinder.radius;
                    aabb.min.y = cylinder.bottom.y;
                    aabb.min.z = cylinder.bottom.z - cylinder.radius;

                    float length = SqDistPointAABB(sphere.center, aabb);
                    length = sqrt(length);

                    if (length < sphere.radius) {
                        return true;
                    }
                }
                // 球の中心が底面と上面の間にあり、側面からの距離が半径の和以下
                else {
                    return true;
                }

                return false;
            }

            //----------------------------------------------------------------------------
            //! 2つの球が接しているか重なっているかを判定する
            //----------------------------------------------------------------------------
            bool CollisionSphere(BoundingSphere p1, BoundingSphere p2)
            {

                double length = (p1.center - p2.center).Length();

                double radiussum = p1.radius + p2.radius;

                return length <= radiussum;
            }

            //----------------------------------------------------------------------------
            //! 2つの OBB の当たりを判定する
            //----------------------------------------------------------------------------
            bool CollisionOBB(
                const BoundingBoxOBB& obbA,
                const BoundingBoxOBB& obbB) {

                return true;
            }

            //----------------------------------------------------------------------------
            //! 2つの AABB が重なっているかを判定する。面が接している場合も重なりとする
            //----------------------------------------------------------------------------
            bool CollisionAABB(BoundingBoxAABB p1, BoundingBoxAABB p2) {

                // 1つの軸でも区間が離れていれば重ならないため、その時点で判定を終える
                if (p1.max.x < p2.min.x) {
                    return false;
                }

                if (p1.min.x > p2.max.x) {
                    return false;
                }

                if (p1.max.y < p2.min.y) {
                    return false;
                }

                if (p1.min.y > p2.max.y) {
                    return false;
                }

                if (p1.max.z < p2.min.z) {
                    return false;
                }

                if (p1.min.z > p2.max.z) {
                    return false;
                }

                return true;
            }

            //----------------------------------------------------------------------------
            //! 中心と大きさから AABB を作る
            //----------------------------------------------------------------------------
            BoundingBoxAABB SetAABB(Vector3 centerposition, float width, float height, float depth) {

                BoundingBoxAABB aabb{};

                width = fabs(width);
                height = fabs(height);
                depth = fabs(depth);

                aabb.min.x = centerposition.x - width / 2.0f;
                aabb.min.y = centerposition.y - height / 2.0f;
                aabb.min.z = centerposition.z - depth / 2.0f;

                aabb.max.x = centerposition.x + width / 2.0f;
                aabb.max.y = centerposition.y + height / 2.0f;
                aabb.max.z = centerposition.z + depth / 2.0f;

                return aabb;
            }

            //----------------------------------------------------------------------------
            //! AABB の中または表面で、点に最も近い位置を求める
            //----------------------------------------------------------------------------
            void ClosestPtPointAABB(Vector3 p, BoundingBoxAABB aabb, Vector3& q)
            {
                q.x = std::max(aabb.min.x, std::min(p.x, aabb.max.x));
                q.y = std::max(aabb.min.y, std::min(p.y, aabb.max.y));
                q.z = std::max(aabb.min.z, std::min(p.z, aabb.max.z));
            }

            //----------------------------------------------------------------------------
            //! AABB と点の距離の2乗を求める。点が AABB の中にある場合は 0
            //----------------------------------------------------------------------------
            float SqDistPointAABB(Vector3 p, BoundingBoxAABB aabb)
            {
                // 軸ごとに、点が区間の外へ出ている量の2乗を足す
                float sqDist = 0.0f;

                if (p.x < aabb.min.x) sqDist += (aabb.min.x - p.x) * (aabb.min.x - p.x);
                if (p.x > aabb.max.x) sqDist += (p.x - aabb.max.x) * (p.x - aabb.max.x);

                if (p.y < aabb.min.y) sqDist += (aabb.min.y - p.y) * (aabb.min.y - p.y);
                if (p.y > aabb.max.y) sqDist += (p.y - aabb.max.y) * (p.y - aabb.max.y);

                if (p.z < aabb.min.z) sqDist += (aabb.min.z - p.z) * (aabb.min.z - p.z);
                if (p.z > aabb.max.z) sqDist += (p.z - aabb.max.z) * (p.z - aabb.max.z);

                return sqDist;
            }

            //----------------------------------------------------------------------------
            //! AABB と球の当たりを判定する
            //----------------------------------------------------------------------------
            bool CollisionSphereAABB(
                BoundingSphere sphere,
                BoundingBoxAABB aabb)
            {
                // 平方根を求めずに済むよう、距離の2乗と半径の2乗を比べる
                float lng = SqDistPointAABB(sphere.center, aabb);

                if (lng < sphere.radius * sphere.radius)
                {
                    return true;
                }

                return false;
            }

            //----------------------------------------------------------------------------
            //! OBB の中または表面で、点に最も近い位置を求める
            //----------------------------------------------------------------------------
            void ClosestPtPointOBB(Vector3 point, BoundingBoxOBB obb, Vector3& answer)
            {
                Vector3 diff = point - obb.worldcenter;    // OBB の中心から点へのベクトル

                answer = obb.worldcenter;

                // OBB のローカル座標へ変換する。軸が正規化されていることが前提
                float obbaxisx = diff.Dot(obb.axisX);
                float obbaxisy = diff.Dot(obb.axisY);
                float obbaxisz = diff.Dot(obb.axisZ);

                // 各軸で、辺の長さの半分の範囲に収めた位置が最も近い点の座標
                obbaxisx = std::clamp(obbaxisx, -0.5f * obb.lengthx, 0.5f * obb.lengthx);
                obbaxisy = std::clamp(obbaxisy, -0.5f * obb.lengthy, 0.5f * obb.lengthy);
                obbaxisz = std::clamp(obbaxisz, -0.5f * obb.lengthz, 0.5f * obb.lengthz);

                answer = obb.worldcenter + obb.axisX * obbaxisx + obb.axisY * obbaxisy + obb.axisZ * obbaxisz;
            }

            //----------------------------------------------------------------------------
            //! OBB と点の距離を求める。点が OBB の中にある場合は 0
            //----------------------------------------------------------------------------
            float DistPointOBB(Vector3 point, BoundingBoxOBB obb)
            {
                Vector3 answer{};

                ClosestPtPointOBB(point, obb, answer);
                float length = (answer - point).Length();

                return length;
            }

            //----------------------------------------------------------------------------
            //! 回転角と中心と大きさから OBB を作る
            //----------------------------------------------------------------------------
            BoundingBoxOBB SetOBB(
                Vector3 rot,
                Vector3 pos,
                float width,
                float height,
                float depth)
            {
                BoundingBoxOBB obb{};

                BoundingBoxAABB aabb = SetAABB(pos, width, height, depth);
                obb.max = aabb.max;
                obb.min = aabb.min;

                // 行ベクトルの規約の回転行列では、1〜3行目が回転後のローカルの X、Y、Z 軸になる
                Matrix4x4 mtx = Matrix4x4::CreateFromYawPitchRoll(rot.y, rot.x, rot.z);

                obb.axisX = Vector3(mtx._11, mtx._12, mtx._13);
                obb.axisY = Vector3(mtx._21, mtx._22, mtx._23);
                obb.axisZ = Vector3(mtx._31, mtx._32, mtx._33);

                obb.lengthx = width;
                obb.lengthy = height;
                obb.lengthz = depth;

                obb.worldcenter = pos;
                obb.center = Vector3(0, 0, 0);

                return obb;
            }

            //----------------------------------------------------------------------------
            //! OBB と球の当たりを判定する
            //----------------------------------------------------------------------------
            bool CollisionSphereOBB(
                BoundingSphere sphere,
                BoundingBoxOBB obb)
            {
                float lng = DistPointOBB(sphere.center, obb);

                if (lng < sphere.radius)
                {
                    return true;
                }

                return false;
            }

            //----------------------------------------------------------------------------
            //! 2つのカプセルの当たりを判定する
            //----------------------------------------------------------------------------
            bool CollisionCapsule(BoundingCapsule caps1, BoundingCapsule caps2)
            {
                // カプセルは中心線から半径以内の点の集まりなので、中心線同士の最短距離を半径の和と比べる
                Segment seg1;
                seg1.startpoint = caps1.startpoint;
                seg1.endpoint = caps1.endpoint;

                Segment seg2;
                seg2.startpoint = caps2.startpoint;
                seg2.endpoint = caps2.endpoint;

                Vector3 p1, p2;
                float s, t;
                float length = ClosestPtSegmentSegment(seg1, seg2, s, t, p1, p2);

                if (length < caps1.radius + caps2.radius) {
                    return true;
                }

                return false;
            }

            //----------------------------------------------------------------------------
            //! 2つの線分の最短距離と、最短距離を与える線分上の点を求める
            //----------------------------------------------------------------------------
            float ClosestPtSegmentSegment(
                const Segment& seg1,
                const Segment& seg2,
                float& s,
                float& t,
                Vector3& p1,
                Vector3& p2)
            {
                Vector3 d1 = seg1.endpoint - seg1.startpoint;
                Vector3 d2 = seg2.endpoint - seg2.startpoint;
                Vector3 r = seg1.startpoint - seg2.startpoint;  // seg2 の始点から seg1 の始点へのベクトル

                float a = d1.Dot(d1);   // seg1 の長さの2乗
                float e = d2.Dot(d2);   // seg2 の長さの2乗
                float f = d2.Dot(r);

                // 長さの2乗が 1e-5 以下の線分は点とみなす。両方が点の場合は2点の距離
                if (a <= 1e-5 && e <= 1e-5) {
                    s = t = 0.0f;
                    p1 = seg1.startpoint;
                    p2 = seg2.startpoint;
                    return (p1 - p2).Length();
                }

                if (a <= 1e-5) {                    // seg1 だけが点の場合
                    s = 0.0f;
                    t = std::clamp(f / e, 0.0f, 1.0f);
                }
                else {
                    float c = d1.Dot(r);
                    if (e <= 1e-5) {    // seg2 だけが点の場合
                        t = 0.0f;
                        s = std::clamp(-c / a, 0.0f, 1.0f);
                    }
                    else {
                        float b = d1.Dot(d2);

                        float denom = a * e - b * b; // 常に 0 以上。0 は2つの線分が平行

                        // 平行でない場合は、直線同士で最も近い seg1 上の点を求めて線分の範囲に収める
                        // 平行な場合は s を任意に決めてよいため 0 にする
                        if (denom != 0.0f) {
                            s = std::clamp((b * f - c * e) / denom, 0.0f, 1.0f);
                        }
                        else {
                            s = 0.0f;
                        }

                        // s に対して seg2 上で最も近い点を求め、範囲外なら t を端に収めて s を求め直す
                        t = (b * s + f) / e;

                        if (t < 0.0f) {
                            t = 0.0f;
                            s = std::clamp(-c / a, 0.0f, 1.0f);
                        }
                        else if (t > 1.0f) {
                            t = 1.0f;
                            s = std::clamp((b - c) / a, 0.0f, 1.0f);
                        }
                    }
                }

                p1 = seg1.startpoint + d1 * s;
                p2 = seg2.startpoint + d2 * t;
                return (p1 - p2).Length();

            }

            //----------------------------------------------------------------------------
            //! 頂点を SRT で変換した後の境界球を求める
            //----------------------------------------------------------------------------
            BoundingSphere calcBSphere(const std::vector<Vector3>& vertices, const SRT transform)
            {
                if (vertices.empty()) {
                    return BoundingSphere{ Vector3(0,0,0), 0.0f };
                }

                Matrix4x4 mtx = transform.GetMatrix();

                // 要素数を指定して作ると原点の要素が混ざるため、容量だけを確保して push_back で追加する
                std::vector<Vector3> transformedVertices;
                transformedVertices.reserve(vertices.size());

                // 最初の頂点で必ず置き換わるよう、表せる最大と最小の値から始める
                Vector3 minVec = { FLT_MAX, FLT_MAX, FLT_MAX };
                Vector3 maxVec = { -FLT_MAX, -FLT_MAX, -FLT_MAX };

                // 中心は、変換後の頂点を囲む AABB の中心とする
                for (const auto& v : vertices) {
                    Vector3 tv = Vector3::Transform(v, mtx);
                    transformedVertices.push_back(tv);

                    minVec.x = std::min(minVec.x, tv.x);
                    minVec.y = std::min(minVec.y, tv.y);
                    minVec.z = std::min(minVec.z, tv.z);

                    maxVec.x = std::max(maxVec.x, tv.x);
                    maxVec.y = std::max(maxVec.y, tv.y);
                    maxVec.z = std::max(maxVec.z, tv.z);
                }

                Vector3 center = (minVec + maxVec) / 2.0f;

                // 頂点ごとに平方根を求めずに済むよう、距離の2乗で最も遠い頂点を探し、平方根は最後に1回だけ求める
                float maxRadiusSq = 0.0f;
                for (const auto& tv : transformedVertices) {
                    float dx = tv.x - center.x;
                    float dy = tv.y - center.y;
                    float dz = tv.z - center.z;
                    float distSq = (dx * dx) + (dy * dy) + (dz * dz);

                    if (distSq > maxRadiusSq) {
                        maxRadiusSq = distSq;
                    }
                }

                BoundingSphere bs;
                bs.center = center;
                bs.radius = std::sqrt(maxRadiusSq);

                return bs;
            }

            //----------------------------------------------------------------------------
            //! 頂点を回転させた後の AABB を求める
            //----------------------------------------------------------------------------
            BoundingBoxAABB calcAABB(
                const std::vector<Vector3>& vertices,
                SRT transform)
            {

                Matrix4x4 mtx = Matrix4x4::CreateFromYawPitchRoll(transform.rot.y, transform.rot.x, transform.rot.z);

                std::vector<Vector3> transformedVertices(vertices.size());  

                // 要素数を指定して作った配列の後ろへ追加するため、先頭の要素は原点のまま残り、結果の AABB に原点が含まれる
                for (const auto& v : vertices) {
                    transformedVertices.push_back(Vector3::Transform(v,mtx));
                }

                BoundingBoxAABB aabb{};

                Vector3 minVec = transformedVertices.front();
                Vector3 maxVec = transformedVertices.front();

                for (const auto& v : transformedVertices) {
                    minVec.x = std::min(minVec.x, v.x);
                    minVec.y = std::min(minVec.y, v.y);
                    minVec.z = std::min(minVec.z, v.z);

                    maxVec.x = std::max(maxVec.x, v.x);
                    maxVec.y = std::max(maxVec.y, v.y);
                    maxVec.z = std::max(maxVec.z, v.z);
                }

                aabb.min.x = minVec.x;
                aabb.min.y = minVec.y;
                aabb.min.z = minVec.z;
                aabb.max.x = maxVec.x;
                aabb.max.y = maxVec.y;
                aabb.max.z = maxVec.z;

                return aabb;
            }

            //----------------------------------------------------------------------------
            //! AABB の8つの頂点を返す
            //----------------------------------------------------------------------------
            std::vector<Vector3> GetCorners(const BoundingBoxAABB& box) {
                const auto& min = box.min;
                const auto& max = box.max;

                return {
                    Vector3(min.x, min.y, min.z),
                    Vector3(max.x, min.y, min.z),
                    Vector3(min.x, max.y, min.z),
                    Vector3(max.x, max.y, min.z),
                    Vector3(min.x, min.y, max.z),
                    Vector3(max.x, min.y, max.z),
                    Vector3(min.x, max.y, max.z),
                    Vector3(max.x, max.y, max.z)
                };
            }

            //----------------------------------------------------------------------------
            //! AABB の8つの頂点を SRT で変換し、それを含む AABB を求める
            //----------------------------------------------------------------------------
            BoundingBoxAABB TransformAABB(
                const BoundingBoxAABB& inAABB,
                SRT transform)
            {

                // 回転すると箱の向きが変わるため、8つの頂点を全て変換してから囲み直す
                std::vector<Vector3> corners = GetCorners(inAABB);

                Matrix4x4 mtx = transform.GetMatrix();

                std::vector<Vector3> transformedVertices{};

                for (const auto& v : corners) {
                    transformedVertices.push_back(Vector3::Transform(v, mtx));
                }

                BoundingBoxAABB aabb{};

                Vector3 minVec = transformedVertices.front();
                Vector3 maxVec = transformedVertices.front();

                for (const auto& v : transformedVertices) {
                    minVec.x = std::min(minVec.x, v.x);
                    minVec.y = std::min(minVec.y, v.y);
                    minVec.z = std::min(minVec.z, v.z);

                    maxVec.x = std::max(maxVec.x, v.x);
                    maxVec.y = std::max(maxVec.y, v.y);
                    maxVec.z = std::max(maxVec.z, v.z);
                }

                aabb.min.x = minVec.x;
                aabb.min.y = minVec.y;
                aabb.min.z = minVec.z;
                aabb.max.x = maxVec.x;
                aabb.max.y = maxVec.y;
                aabb.max.z = maxVec.z;

                return aabb;
            }

            //----------------------------------------------------------------------------
            //! 姿勢と大きさから境界カプセルを作る
            //----------------------------------------------------------------------------
            BoundingCapsule SetBoundingCapsule(
                SRT transform,
                float radius,
                float height)
            {
                BoundingCapsule boundingcapsule{};

                boundingcapsule.radius = radius;

                // 回転だけを使い、拡大縮小は中心線の長さへ反映しない
                Matrix4x4 mtx = Matrix4x4::CreateFromYawPitchRoll(
                    transform.rot.y,
                    transform.rot.x,
                    transform.rot.z);

                Vector3 up = mtx.Up();

                boundingcapsule.startpoint = transform.pos;
                boundingcapsule.endpoint = transform.pos + height * up;

                return boundingcapsule;
            }

            //----------------------------------------------------------------------------
            //! 描画用の円柱の大きさと姿勢から境界円柱を作る
            //----------------------------------------------------------------------------
            BoundingCylinder SetBoundingCylinder(
                SRT transform,
                Cylinder cylinder)
            {
                BoundingCylinder boundingcylinder{};

                boundingcylinder.radius = cylinder.GetRadius();
                float height = cylinder.GetHeight();

                Matrix4x4 mtx = Matrix4x4::CreateFromYawPitchRoll(
                    transform.rot.y,
                    transform.rot.x,
                    transform.rot.z);

                Vector3 up = mtx.Up();

                boundingcylinder.bottom = transform.pos;
                boundingcylinder.top = transform.pos + height * up;

                return boundingcylinder;
            }

            //----------------------------------------------------------------------------
            //! 2つの円柱の当たりを、中心線の線分同士の最短距離と半径の和で判定する
            //----------------------------------------------------------------------------
            bool CollisionCylinder(
                const BoundingCylinder& Cylinder1,
                const BoundingCylinder& Cylinder2)
            {
                Segment seg1;
                seg1.startpoint = Cylinder1.bottom;
                seg1.endpoint = Cylinder1.top;

                Segment seg2;
                seg2.startpoint = Cylinder2.bottom;
                seg2.endpoint = Cylinder2.top;

                Vector3 p1, p2;
                float s = 0.0f;
                float t = 0.0f;

                float distance = ClosestPtSegmentSegment(
                    seg1,
                    seg2,
                    s,
                    t,
                    p1,
                    p2);


                // 上下の端の形は考えず、中心線同士の最短距離が半径の和より大きい場合だけ離れているとみなす
                if (distance > Cylinder1.radius + Cylinder2.radius) {
                    return false;
                }

                return true;
            }

            //--------------------------------------------------------------
            //! 円柱の上下の端の円
            //--------------------------------------------------------------
            struct Cap {
                Vector3 center; //!< 円の中心
                Vector3 normal; //!< 円の法線。円柱の軸のベクトル
                float radius;   //!< 円の半径
            };

            //----------------------------------------------------------------------------
            //! 2つの円が重なっているかを、capA の面へ capB の中心を投影した距離で判定する
            //! @param  [in] capA 投影先の面を持つ円
            //! @param  [in] capB 中心を投影する円
            //! @retval true      面上の中心間の距離が半径の和以下
            //! @retval false     離れている
            //----------------------------------------------------------------------------
            bool CapCircleIntersect(const Cap& capA, const Cap& capB) {
                // capA の法線方向の成分を除き、capA の面上へ capB の中心を投影する
                Vector3 delta = capB.center - capA.center;
                float distToPlane = delta.Dot(capA.normal);
                Vector3 projectedB = capB.center - capA.normal * distToPlane;

                float planarDist = (projectedB - capA.center).Length();

                return planarDist <= (capA.radius + capB.radius);
            }

            //----------------------------------------------------------------------------
            //! 2つの円柱の上下の端の円同士が重なっているかを判定する
            //! @retval true  上下の端の4通りの組み合わせのどれかが重なっている
            //! @retval false どれも重なっていない
            //----------------------------------------------------------------------------
            bool CylinderCapIntersect(
                const BoundingCylinder& c1, 
                const BoundingCylinder& c2) 
            {
                Vector3 top1 = c1.top;
                Vector3 top2 = c2.top;

                Vector3 c1axis = c1.top - c1.bottom;
                Vector3 c2axis = c2.top - c2.bottom;

                Cap c1_bottom = { c1.bottom, c1axis, c1.radius };
                Cap c1_top = { top1,         c1axis, c1.radius };
                Cap c2_bottom = { c2.bottom, c2axis, c2.radius };
                Cap c2_top = { top2,         c2axis, c2.radius };

                return
                    CapCircleIntersect(c1_bottom, c2_bottom) ||
                    CapCircleIntersect(c1_bottom, c2_top) ||
                    CapCircleIntersect(c1_top, c2_bottom) ||
                    CapCircleIntersect(c1_top, c2_top);
            }

            //----------------------------------------------------------------------------
            //! 2つの円柱の当たりを、上下の端の円と側面まで含めて判定する
            //----------------------------------------------------------------------------
            bool PreciseCylinderCollision(
                const BoundingCylinder& Cylinder1,
                const BoundingCylinder& Cylinder2)
            {
                Vector3 p1;
                Vector3 p2;
                float s = 0.0f;
                float t = 0.0f;

                Segment seg1;
                seg1.startpoint = Cylinder1.bottom;
                seg1.endpoint = Cylinder1.top;

                Segment seg2;
                seg2.startpoint = Cylinder2.bottom;
                seg2.endpoint = Cylinder2.top;

                // 中心線同士が十分離れている場合は、端と側面を調べずに終える
                float distance = ClosestPtSegmentSegment(
                    seg1,
                    seg2,
                    s,
                    t,
                    p1,
                    p2);

                if (distance > Cylinder1.radius * Cylinder2.radius) {
                    return false;
                }

                bool sts = CylinderCapIntersect(Cylinder1, Cylinder2);
                if (sts) {
                    return true;
                }

                // 一方の端が他方の側面に入り込んでいる場合
                if (CylinderSideIntersect(Cylinder1, Cylinder2))
                    return true;
                if (CylinderSideIntersect(Cylinder2, Cylinder1))
                    return true;

                return false;

            }

            //----------------------------------------------------------------------------
            //! 点が線分の上にあるかを判定する
            //----------------------------------------------------------------------------
            bool isPointOnSegment(
                const Segment& seg, 
                const Vector3& point, 
                float epsilon)
            {   
                Vector3 AB = seg.endpoint - seg.startpoint;
                Vector3 AP = point - seg.startpoint;
                Vector3 BP = point - seg.endpoint;

                // AB と AP の外積の大きさが epsilon を超える場合は、点が直線から外れている
                Vector3 cross = AB.Cross(AP);
                if (cross.LengthSquared() > epsilon * epsilon) {
                    return false;
                }

                // 直線上の点のうち、始点より前と終点より後を内積の符号で除く
                float dot1 = AB.Dot(AP);
                float dot2 = (-AB).Dot(BP);

                return dot1 >= 0 && dot2 >= 0;
            }

            float ClosestDistanceBetweenLines(
                const Line& line1, 
                const Line& line2,
                float& s,
                float& t,
                Vector3& p1,
                Vector3& p2
            ) 
            {
                const Vector3& p = line1.point;
                const Vector3& q = line2.point;
                const Vector3& d1 = line1.direction;
                const Vector3& d2 = line2.direction;

                Vector3 r = p - q;

                float a = d1.Dot(d1);
                float e = d2.Dot(d2);
                float f = d2.Dot(r);
                float c = d1.Dot(r);
                float b = d1.Dot(d2);
                float denom = a * e - b * b;

                // 平行か同一の直線の場合は最も近い点の組が1つに決まらないため、s を 0 に固定して t を求める
                if (std::abs(denom) < 1e-6f) {
                    s = 0.0f;
                    t = f / e;
                }
                else {
                    s = (b * f - c * e) / denom;
                    t = (a * f - b * c) / denom;
                }

                p1 = p + d1 * s;
                p2 = q + d2 * t;

                return (p1 - p2).Length();
            }

            //----------------------------------------------------------------------------
            //! other の上下の端の中心が、cylinderSide の側面に触れているかを判定する
            //----------------------------------------------------------------------------
            bool CylinderSideIntersect(
                const BoundingCylinder& cylinderSide, 
                const BoundingCylinder& other)
            {
                Vector3 axis = cylinderSide.top - cylinderSide.bottom;
                float height = axis.Length();
                Vector3 axisDir = axis / height;

                Vector3 otherCapCenters[2] = { other.bottom, other.top };

                for (const Vector3& point : otherCapCenters) {
                    // 点を cylinderSide の軸へ投影した、底面からの高さ
                    Vector3 baseToPoint = point - cylinderSide.bottom;
                    float h = baseToPoint.Dot(axisDir);

                    // 底面より下か上面より上にある点は、側面には触れない
                    if (h < 0.0f || h > height)
                        continue;

                    Vector3 closestPoint = cylinderSide.bottom + axisDir * h;

                    // 軸から点までの距離を、2つの半径の和と比べる
                    float radialDist = (point - closestPoint).Length();

                    if (radialDist <= cylinderSide.radius + other.radius) {
                        return true;
                    }
                }

                return false;
            }

            //----------------------------------------------------------------------------
            //! 直線と平面の交点を求める
            //----------------------------------------------------------------------------
            bool LinetoPlaneCross(
                const Plane& plane,
                const Vector3& p0,
                const Vector3& wv,
                float& t,
                Vector3& ans)
            {

                Vector3 n;              // 平面の法線（正規化済み）
                n.x = plane.a;
                n.y = plane.b;
                n.z = plane.c;

                float dot;          // t を求める式の分母

                dot = wv.Dot(n);
                // 直線の向きと法線の内積が 0 に近い場合は、直線と平面が平行で交点が無い
                if (fabsf(dot) < FLT_EPSILON) {

                    printf("平行です \n");
                    return false;
                }

                // 平面の方程式 n・p + d = 0 に p = p0 + t × wv を代入して t を求める
                t = -(n.Dot(p0) + plane.d) / dot;

                ans = p0 + t * wv;

                return true;
            }

            //----------------------------------------------------------------------------
            //! 点が三角形の内側にあるかを判定する
            //----------------------------------------------------------------------------
            bool CheckInTriangle(
                const Vector3& a,
                const Vector3& b,
                const Vector3& c,
                const Vector3& p) {

                // 3辺それぞれについて、辺と「辺の始点から点へのベクトル」の外積が三角形の法線と同じ向きなら、点は辺の内側にある
                Vector3 ab, bc, ca;         // 3辺のベクトル
                Vector3 ap, bp, cp;         // 各頂点から点へのベクトル
                Vector3 normal;             // 三角形の法線
                Vector3 n1, n2, n3;         // 各辺と、その辺の始点から点へのベクトルの外積

                ab = b - a;

                bc = c - b;

                ca = a - c;

                ap = p - a;

                bp = p - b;

                cp = p - c;

                normal = ab.Cross(bc);

                n1 = ab.Cross(ap);

                n2 = bc.Cross(bp);

                n3 = ca.Cross(cp);

                // 内積が負の場合は外積が法線と逆向きで、点はその辺の外側にある
                float dot = n1.Dot(normal);
                if (dot < 0) return false;

                dot = n2.Dot(normal);
                if (dot < 0) return false;

                dot = n3.Dot(normal);
                if (dot < 0) return false;

                return true;
            }
        }    // namespace Collision
    }    // namespace GE
}    // namespace GM31