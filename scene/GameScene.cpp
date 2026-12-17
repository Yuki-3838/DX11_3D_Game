//----------------------------------------------------------------------------
//! @file  GameScene.cpp
//! @brief 闘技場でプレイヤーと竜が戦う本編シーンの更新・描画・デバッグ表示
//----------------------------------------------------------------------------
#include    <memory>
#include    <string>
#include    <array>
#include    <cstdint>
#include    <filesystem>
#include    <string_view>
#include    <utility>
#include    <vector>
#include    <unordered_map>
#include    <initializer_list>
#include    <cmath>
#include    <iostream>
#include    <chrono>
#include    <share.h>
#include    "GameScene.h"
#include    "../system/LineDrawer.h"
#include    "../system/StartupLog.h"
#include    "../system/CShader.h"
#include    "../system/MeshManager.h"
#include    "../system/CStaticMesh.h"
#include    "../system/CStaticMeshRenderer.h"
#include    "../system/renderer.h"
#include    "../system/transform.h"
#include    "../system/C3DShape.h"
#include    "../system/commontypes.h"
#include    "../system/Inputmanager.h"
#include    "../system/GameInput.h"
#include    "../system/AttackTimelineFile.h"
#include    <dinput.h>
#include    "../system/PlaneDrawer.h"
#include    "../system/imgui/imgui.h"
#include    "../system/DebugUI.h"
#include    "../system/EffectGlow.h"
#include    "../system/GameFlow.h"
#include    "../system/LoadingCaption.h"
#include    "../system/SoundManager.h"
#include    "../system/CPlane.h"
#include    "../system/CharacterModelProfile.h"
#include    "../system/collision.h"
#include    "../gameobject/player.h"
#include    "../gameobject/field.h"
#include    "../gameobject/wall.h"
#include    "../gameobject/enemy.h"
#include    "../system/SphereDrawer.h"
#include    "../application.h"
#include <algorithm>
#include <cmath>
#include <DirectXMath.h>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include "../system/FrameProfiler.h"

//----------------------------------------------------------------------------
//! 操作しているプレイヤーを返す
//----------------------------------------------------------------------------
player* GameScene::getplayer()
{
    return m_player.get();
}

namespace {

    //----------------------------------------------------------------------------
    //! 開発用の設定ファイル dev_settings.ini から、キーに対応する値を読み出す
    //! @param  [in] key      設定のキー。行頭が「キー=」の行の値を返す
    //! @param  [in] fallback ファイルかキーの行が無い場合と、値が空の場合に返す値
    //! @return 行末の空白と改行文字を除いた値
    //! @detail モーションの選定は実際に動かして見比べないと判断できないため、クリップの差し替えをビルドなしで試せるようにしています。
    //!         ファイルが無い環境では全ての設定が既定値で動きます。
    //----------------------------------------------------------------------------
    std::string GetDevSetting(const std::string& key, const std::string& fallback)
    {
        // 環境変数 DX11_SETTING_<キー> があれば、ファイルより優先する
        // 腕前の違う自動のプレイヤーを、同じフォルダから同時に何本も動かして難易度を測るため
        {
            char* env = nullptr;
            size_t length = 0;
            if (_dupenv_s(&env, &length, ("DX11_SETTING_" + key).c_str()) == 0 && env)
            {
                std::string value(env);
                free(env);
                if (!value.empty())
                    return value;
            }
        }
        std::ifstream input("dev_settings.ini");
        std::string line;
        const std::string prefix = key + "=";
        while (std::getline(input, line))
        {
            if (line.rfind(prefix, 0) != 0)
                continue;
            std::string value = line.substr(prefix.size());
            // 手で編集したファイルでは行末に空白や改行文字が混ざりやすく、そのままでは値として使えないため取り除く
            while (!value.empty() &&
                (value.back() == '\r' || value.back() == '\n' ||
                 value.back() == ' ' || value.back() == '\t'))
            {
                value.pop_back();
            }
            if (!value.empty())
                return value;
        }
        return fallback;
    }

    //! 難易度の調整用の自動のプレイヤーが終えた試合の数。決着のたびにシーンが作り直されても数え続けるため、シーンの外に置く
    int g_autoPlayFightIndex = 0;

    //--------------------------------------------------------------
    //! 読み込むモデル1体分のメッシュの登録名とファイルの場所
    //--------------------------------------------------------------
    struct Load3DInfo {
        std::string meshid{};               //!< メッシュの管理表での登録名
        std::string filename;               //!< モデルファイルの相対パス
        std::string texdirectoryname;       //!< テクスチャのフォルダの相対パス
        Load3DInfo(std::string id,std::string p1, std::string p2) {
            meshid = id;
            filename = p1;
            texdirectoryname = p2;
        }
    };

    //----------------------------------------------------------------------------
    //! パスからフォルダの部分を除いたファイル名を返す
    //! @param  [in] filestring 区切りが / と \ のどちらでもよいパス
    //! @return 最後の区切りより後ろの文字列。区切りが無ければパス全体
    //----------------------------------------------------------------------------
    std::string getfilename(std::string_view filestring) {
        const auto separator = filestring.find_last_of("/\\");
        const auto filename = separator == std::string_view::npos
            ? filestring
            : filestring.substr(separator + 1);
        return std::string(filename);
    }

    //! 読み込むモデルの一覧。要素0はプレイヤー、要素1は敵で、init でモデルの表の値に置き換えられる。要素2は読み込まない
    std::array<Load3DInfo, 3> g_loadmodel =
    {
            Load3DInfo(
                "warrior_player",
                "assets/model/FallenPaladin/runtime/FallenPaladin_Player_clean.glb", // CC BY 4.0 / Pigcraft: 軽量化・リギング済み
                "assets/model/FallenPaladin/runtime/"),

            Load3DInfo(
                "car001.x",
                "assets/model/car001.x",
                "assets/model/"),

            Load3DInfo(
                "car002.x",
                "assets/model/car002.x",
                "assets/model/"),
    };

    //============================================================================
    //! @name 当たり判定の基準になる寸法
    //============================================================================
    //!@{

    //! 床の上面の高さ (ワールド座標の Y)。床の初期化に渡す値と同じで、火球はこの高さまで落ちたら爆発する
    constexpr float ARENA_FLOOR_TOP_Y = -0.29f;

    //! プレイヤーの体の中心の高さ (ワールドの長さ)。身長が約18のため、その半分にする。火球との当たり判定に使う
    constexpr float PLAYER_BODY_CENTER_HEIGHT = 9.0f;

    //! プレイヤーの体の太さ (半径、ワールドの長さ)。火球との当たり判定と、壁の判定の半径の下限に使う
    constexpr float PLAYER_BODY_RADIUS = 5.0f;

    //!@}
    //============================================================================
    //! @name 敵の動きの演出
    //============================================================================
    //!@{

    //! 踏んだ瞬間に土煙を出す足の骨。前脚の左右、後脚の左右の順
    constexpr EnemyBone ENEMY_FOOT_BONES[4] = {
        EnemyBone::FrontFootL, EnemyBone::FrontFootR,
        EnemyBone::BackFootL, EnemyBone::BackFootR };

    //! 踏んだとみなす足の骨の高さ (床からの高さ、ワールドの長さ)。足の骨は足首にあるため、接地していても床から約2の高さにある
    //! 撮影の記録では、立っている間と構えている間は4本とも 1.75〜2.1、歩きの後脚は 1.6〜5 の高さで地面を踏む
    constexpr float ENEMY_FOOT_CONTACT_HEIGHT = 3.0f;

    //! 踏んだ後、次に踏んだとみなすまでに足を上げる高さ (ワールドの長さ)。小さな揺れで何度も土煙が出ないようにする
    //! 突進の構えの足踏みでは前脚が約3.5までしか上がらないため、その足踏みでも1回ずつ土煙が出る値にする
    constexpr float ENEMY_FOOT_LIFT_MIN = 0.4f;

    //! 突進で走っている間に土煙を出す間隔 (秒)
    constexpr float ENEMY_CHARGE_DUST_INTERVAL = 0.05f;

    //! 突進で滑っている間に土煙を出す間隔 (秒)
    constexpr float ENEMY_SKID_DUST_INTERVAL = 0.03f;

    //! 咆哮の衝撃波を出す間隔 (秒)
    constexpr float ENEMY_ROAR_RING_INTERVAL = 0.22f;

    //! 咆哮の衝撃波が広がる半径 (ワールドの長さ)
    constexpr float ENEMY_ROAR_RING_RADIUS = 75.0f;

    //!@}
    //============================================================================
    //! @name 闘技場の形
    //============================================================================
    //!@{

    //! 闘技場を囲む壁の枚数。小さめの多角形の闘技場にして戦闘を見やすくしつつ、竜の大きな当たり判定と回避1回分の空間を確保する
    constexpr int ARENA_WALL_SEGMENTS = 16;

    //! 闘技場の半径 (ワールドの長さ)。敵の拡大率に合わせて init の中で SetArenaRadius から設定し、大型の Wyvern では広くする
    //! 床・壁・カメラの範囲は、この値を設定した後に作る
    float ARENA_RADIUS = 300.0f;

    //! 壁の高さ (ワールドの長さ)
    constexpr float ARENA_WALL_HEIGHT = 120.0f;

    //! 壁1枚の幅 (ワールドの長さ)。SetArenaRadius で闘技場の半径から計算される
    float ARENA_WALL_WIDTH = 0.0f;

    //! 壁の厚み (ワールドの長さ)。壁の当たり面は、この厚みの半分だけ内側の面に合わせる
    constexpr float ARENA_WALL_DEPTH = 8.0f;

    //! カメラの壁の判定に使う円の半径。16枚の壁を、少し内側の円で近似したもの
    //! 壁でカメラの距離を縮める判定 (UpdateArenaCameraCollision) と、ロックオン中に横へ回り込む判定 (ThirdPersonCamera::SetWallSafeRadius) で同じ円を使う
    float CAMERA_WALL_SAFE_RADIUS = 0.0f;

    //!@}

    //----------------------------------------------------------------------------
    //! 闘技場の半径を設定し、半径から求まる壁の幅とカメラの壁の判定の円を計算し直す
    //! @param  [in] radius 闘技場の中心から壁パネルの厚みの中央までの距離 (ワールドの長さ)
    //----------------------------------------------------------------------------
    void SetArenaRadius(float radius)
    {
        ARENA_RADIUS = radius;
        ARENA_WALL_WIDTH =
            2.0f * ARENA_RADIUS * std::sinf(PI / static_cast<float>(ARENA_WALL_SEGMENTS)) + 8.0f;
        CAMERA_WALL_SAFE_RADIUS = ARENA_RADIUS - 20.0f;
    }

    //! 壁の色 (RGBA、0〜1)
    const Color ARENA_WALL_COLOR(0.38f, 0.27f, 0.19f, 1.0f);

    //----------------------------------------------------------------------------
    //! プレイヤーの壁の判定に使う半径を返す
    //! @param  [in] sphereRadius モデルの頂点から求めた境界球の半径 (ワールドの長さ)
    //! @return 体の太さ PLAYER_BODY_RADIUS を下限にして、壁の厚みの半分を足した半径
    //! @detail モデルの頂点から求めた境界球 (m_localbsplayer) は、騎士のモデルでは半径が約0.1しかありません。
    //!         壁の判定は動いた先が壁から半径以内かで行うため、半径がほぼ0だと1歩で壁の面を越え、闘技場の外へ出られます。
    //!         壁の平面は壁パネルの厚みの中央を通るため、厚みの半分を足して、見た目の壁の内側の面で体が止まるようにします。
    //----------------------------------------------------------------------------
    float PlayerWallRadius(float sphereRadius)
    {
        return std::max(sphereRadius, PLAYER_BODY_RADIUS) + ARENA_WALL_DEPTH * 0.5f;
    }

    //----------------------------------------------------------------------------
    //! 球を闘技場の内側へ戻すための移動量を返す
    //! @param  [in] center 球の中心 (ワールド座標)
    //! @param  [in] radius 球の半径 (ワールドの長さ)
    //! @return 水平方向の移動量。闘技場の内側にいれば 0
    //! @detail 壁の処理 (calcWallSlideMove) は動いた先が壁に触れているかだけを判定するため、次の2つの場合に壁の外へ出られます。
    //!         1つ目は、プレイヤーと敵の体の押し合い (resolvePlayerEnemyCollisions) で、壁を考えずに位置をずらす場合です。壁際で大きな敵に押されると、壁の向こうへ押し出されます。
    //!         2つ目は、処理落ちしたフレームの回避のように1フレームの移動が大きく、動いた先がすでに壁の向こうにある場合です。
    //!         闘技場は凸の多角形なので、16枚の壁の平面すべての内側にいれば闘技場の中にいます。
    //!         はみ出した分だけ、中心から外向きの壁の向きと逆へ戻します。角では2枚の壁にはみ出すため、2回繰り返します。
    //----------------------------------------------------------------------------
    Vector3 arenaContainmentPush(const Vector3& center, float radius)
    {
        Vector3 push(0.0f, 0.0f, 0.0f);
        // 壁の処理と同じく、壁パネルの厚みの中央を通る平面から半径だけ内側までを動ける範囲にする
        const float limit = ARENA_RADIUS - radius;
        for (int iteration = 0; iteration < 2; ++iteration)
        {
            for (int i = 0; i < ARENA_WALL_SEGMENTS; ++i)
            {
                const float angle = (2.0f * PI * static_cast<float>(i)) /
                    static_cast<float>(ARENA_WALL_SEGMENTS);
                const float outwardX = std::sinf(angle);
                const float outwardZ = std::cosf(angle);
                const float distance = outwardX * (center.x + push.x) + outwardZ * (center.z + push.z);
                if (distance > limit)
                {
                    push.x -= outwardX * (distance - limit);
                    push.z -= outwardZ * (distance - limit);
                }
            }
        }
        return push;
    }

    //----------------------------------------------------------------------------
    //! AABB の8つの角を返す
    //! @param  [in] box 角を求める AABB (ワールド座標)
    //! @return z の小さい面の4点、z の大きい面の4点の順。DrawBoxEdges の辺の並びに対応する
    //----------------------------------------------------------------------------
    std::array<Vector3, 8> GetAabbCorners(
        const GM31::GE::Collision::BoundingBoxAABB& box)
    {
        return {
            Vector3(box.min.x, box.min.y, box.min.z),
            Vector3(box.max.x, box.min.y, box.min.z),
            Vector3(box.max.x, box.max.y, box.min.z),
            Vector3(box.min.x, box.max.y, box.min.z),
            Vector3(box.min.x, box.min.y, box.max.z),
            Vector3(box.max.x, box.min.y, box.max.z),
            Vector3(box.max.x, box.max.y, box.max.z),
            Vector3(box.min.x, box.max.y, box.max.z)
        };
    }

    //----------------------------------------------------------------------------
    //! OBB の8つの角を返す
    //! @param  [in] box 角を求める OBB (ワールド座標)
    //! @return axisZ の負側の面の4点、正側の面の4点の順。DrawBoxEdges の辺の並びに対応する
    //----------------------------------------------------------------------------
    std::array<Vector3, 8> GetObbCorners(
        const GM31::GE::Collision::BoundingBoxOBB& box)
    {
        const Vector3 x = box.axisX * (box.lengthx * 0.5f);
        const Vector3 y = box.axisY * (box.lengthy * 0.5f);
        const Vector3 z = box.axisZ * (box.lengthz * 0.5f);
        return {
            box.worldcenter - x - y - z,
            box.worldcenter + x - y - z,
            box.worldcenter + x + y - z,
            box.worldcenter - x + y - z,
            box.worldcenter - x - y + z,
            box.worldcenter + x - y + z,
            box.worldcenter + x + y + z,
            box.worldcenter - x + y + z
        };
    }

    //----------------------------------------------------------------------------
    //! 箱の12本の辺を線で描く
    //! @param  [in] corners GetAabbCorners または GetObbCorners と同じ並びの8つの角
    //! @param  [in] color   線の色
    //----------------------------------------------------------------------------
    void DrawBoxEdges(const std::array<Vector3, 8>& corners, const Color& color)
    {
        static constexpr int edges[12][2] = {
            {0,1}, {1,2}, {2,3}, {3,0},
            {4,5}, {5,6}, {6,7}, {7,4},
            {0,4}, {1,5}, {2,6}, {3,7}
        };
        // ジオメトリシェーダーでの透視補正の後、720p の画面で約3ピクセルになる太さ
        SetLineWidth(0.0045f);
        for (const auto& edge : edges)
        {
            const Vector3 direction = corners[edge[1]] - corners[edge[0]];
            const float length = direction.Length();
            if (length > 0.0001f)
                LineDrawerDraw(length, corners[edge[0]], direction, color);
        }
    }

    //----------------------------------------------------------------------------
    //! 部位ごとの当たり判定のカプセルを線で描く
    //! @param  [in] capsule   描くカプセル (ワールド座標)
    //! @param  [in] color     線の色
    //! @param  [in] lineWidth SetLineWidth に渡す線の太さ。0.0045 で 720p の画面の約3ピクセル
    //! @detail 両端の輪、側面の4本の線、両端の半球の弧 (side 方向と up 方向の2面) で形が分かるようにします。
    //----------------------------------------------------------------------------
    void DrawCapsuleWire(const Combat::HitCapsule& capsule, const Color& color, float lineWidth = 0.0030f)
    {
        constexpr int SEGMENTS = 16;
        constexpr float TWO_PI = 6.28318530718f;
        Vector3 axis = capsule.b - capsule.a;
        const float axisLength = axis.Length();
        axis = axisLength > 0.0001f ? axis / axisLength : Vector3(0.0f, 1.0f, 0.0f);
        const Vector3 helper = std::abs(axis.y) < 0.95f ? Vector3(0.0f, 1.0f, 0.0f) : Vector3(1.0f, 0.0f, 0.0f);
        Vector3 side = helper.Cross(axis);
        side.Normalize();
        const Vector3 up = axis.Cross(side);
        const float r = capsule.radius;
        SetLineWidth(lineWidth);
        const auto line = [&color](const Vector3& from, const Vector3& to)
        {
            const Vector3 direction = to - from;
            const float length = direction.Length();
            if (length > 0.0001f)
                LineDrawerDraw(length, from, direction, color);
        };
        for (const Vector3& center : { capsule.a, capsule.b })
        {
            for (int i = 0; i < SEGMENTS; ++i)
            {
                const float t0 = TWO_PI * static_cast<float>(i) / SEGMENTS;
                const float t1 = TWO_PI * static_cast<float>(i + 1) / SEGMENTS;
                line(center + (side * std::cos(t0) + up * std::sin(t0)) * r,
                    center + (side * std::cos(t1) + up * std::sin(t1)) * r);
            }
        }
        for (const Vector3& offset : { side * r, -side * r, up * r, -up * r })
            line(capsule.a + offset, capsule.b + offset);
        constexpr int HALF = SEGMENTS / 2;
        for (const Vector3& across : { side, up })
        {
            for (int end = 0; end < 2; ++end)
            {
                const Vector3 center = end == 0 ? capsule.a : capsule.b;
                const Vector3 outward = end == 0 ? -axis : axis;
                for (int i = 0; i < HALF; ++i)
                {
                    const float t0 = 3.14159265f * static_cast<float>(i) / HALF;
                    const float t1 = 3.14159265f * static_cast<float>(i + 1) / HALF;
                    line(center + (across * std::cos(t0) + outward * std::sin(t0)) * r,
                        center + (across * std::cos(t1) + outward * std::sin(t1)) * r);
                }
            }
        }
    }

    //----------------------------------------------------------------------------
    //! 当たり判定のカプセルの一覧を線で描き、1つだけ太い線と別の色で強調する
    //! @param  [in] shapes         描くカプセルの一覧
    //! @param  [in] color          強調しないカプセルの線の色
    //! @param  [in] highlightIndex 強調するカプセルの添字。範囲外なら強調しない
    //! @param  [in] highlightColor 強調するカプセルの線の色
    //----------------------------------------------------------------------------
    void DrawCapsuleList(const Combat::HitShapeList& shapes, const Color& color, int highlightIndex, const Color& highlightColor)
    {
        for (int i = 0; i < static_cast<int>(shapes.size()); ++i)
        {
            const bool highlighted = i == highlightIndex;
            DrawCapsuleWire(shapes[static_cast<size_t>(i)], highlighted ? highlightColor : color,
                highlighted ? 0.0050f : 0.0030f);
        }
    }

    //----------------------------------------------------------------------------
    //! AABB の中心を返す
    //! @param  [in] box 中心を求める AABB
    //! @return 最小の角と最大の角の中点
    //----------------------------------------------------------------------------
    Vector3 GetAabbCenter(const GM31::GE::Collision::BoundingBoxAABB& box)
    {
        return (box.min + box.max) * 0.5f;
    }

    //----------------------------------------------------------------------------
    //! ワールド座標を ImGui の画面上の位置へ変換する
    //! @param  [in]  view           カメラのビュー行列
    //! @param  [in]  projection     カメラの射影行列
    //! @param  [in]  worldPosition  変換する位置 (ワールド座標)
    //! @param  [out] screenPosition メインビューポートの原点を足した画面上の位置 (ピクセル)
    //! @retval true  視錐台の奥行きの範囲内にあり、screenPosition に書き込んだ
    //! @retval false カメラの後ろか遠すぎるため、screenPosition は変えていない
    //----------------------------------------------------------------------------
    bool ProjectWorldToScreen(
        const Matrix4x4& view,
        const Matrix4x4& projection,
        const Vector3& worldPosition,
        ImVec2& screenPosition)
    {
        const float width = static_cast<float>(Application::GetWidth());
        const float height = static_cast<float>(Application::GetHeight());
        const DirectX::XMVECTOR projected = DirectX::XMVector3Project(
            DirectX::XMVectorSet(worldPosition.x, worldPosition.y, worldPosition.z, 1.0f),
            0.0f, 0.0f, width, height, 0.0f, 1.0f,
            projection, view, Matrix4x4::Identity);
        const float depth = DirectX::XMVectorGetZ(projected);
        if (depth < 0.0f || depth > 1.0f)
            return false;

        const ImGuiViewport* viewport = ImGui::GetMainViewport();
        screenPosition = ImVec2(
            viewport->Pos.x + DirectX::XMVectorGetX(projected),
            viewport->Pos.y + DirectX::XMVectorGetY(projected));
        return true;
    }

    //----------------------------------------------------------------------------
    //! ワールドの位置に印を付け、そこから引き出し線でつないだ文字の札を画面の手前に描く
    //! @param  [in] view          カメラのビュー行列
    //! @param  [in] projection    カメラの射影行列
    //! @param  [in] worldPosition 印を付ける位置 (ワールド座標)
    //! @param  [in] screenOffset  印から札までのずれ (ピクセル)
    //! @param  [in] text          札に書く文字列
    //! @param  [in] color         印・引き出し線・札の枠の色
    //! @detail 札は画面の端からはみ出さないように位置を制限します。カメラの後ろにある位置には何も描きません。
    //----------------------------------------------------------------------------
    void DrawWorldCollisionLabel(
        const Matrix4x4& view,
        const Matrix4x4& projection,
        const Vector3& worldPosition,
        const ImVec2& screenOffset,
        const char* text,
        ImU32 color)
    {
        const float width = static_cast<float>(Application::GetWidth());
        const float height = static_cast<float>(Application::GetHeight());
        ImGuiViewport* viewport = ImGui::GetMainViewport();
        const ImVec2 viewportOrigin = viewport->Pos;
        const DirectX::XMVECTOR projected = DirectX::XMVector3Project(
            DirectX::XMVectorSet(worldPosition.x, worldPosition.y, worldPosition.z, 1.0f),
            0.0f, 0.0f, width, height, 0.0f, 1.0f,
            projection, view, Matrix4x4::Identity);
        const float depth = DirectX::XMVectorGetZ(projected);
        if (depth < 0.0f || depth > 1.0f)
            return;

        const ImVec2 anchor(
            viewportOrigin.x + DirectX::XMVectorGetX(projected),
            viewportOrigin.y + DirectX::XMVectorGetY(projected));
        const ImVec2 textSize = ImGui::CalcTextSize(text);
        ImVec2 labelPosition(anchor.x + screenOffset.x, anchor.y + screenOffset.y);
        labelPosition.x = std::clamp(
            labelPosition.x,
            viewportOrigin.x + 8.0f,
            viewportOrigin.x + width - textSize.x - 20.0f);
        labelPosition.y = std::clamp(
            labelPosition.y,
            viewportOrigin.y + 8.0f,
            viewportOrigin.y + height - textSize.y - 16.0f);
        const ImVec2 padding(7.0f, 4.0f);
        const ImVec2 boxMin(labelPosition.x - padding.x, labelPosition.y - padding.y);
        const ImVec2 boxMax(labelPosition.x + textSize.x + padding.x, labelPosition.y + textSize.y + padding.y);

        ImDrawList* drawList = ImGui::GetForegroundDrawList(viewport);
        const ImVec2 connector(
            std::clamp(anchor.x, boxMin.x, boxMax.x),
            std::clamp(anchor.y, boxMin.y, boxMax.y));
        drawList->AddLine(anchor, connector, IM_COL32(0, 0, 0, 230), 5.0f);
        drawList->AddLine(anchor, connector, color, 2.0f);
        drawList->AddCircleFilled(anchor, 5.0f, IM_COL32(0, 0, 0, 255));
        drawList->AddCircleFilled(anchor, 3.0f, color);
        drawList->AddRectFilled(boxMin, boxMax, IM_COL32(5, 8, 12, 225), 4.0f);
        drawList->AddRect(boxMin, boxMax, color, 4.0f, 0, 2.0f);
        drawList->AddText(labelPosition, IM_COL32(255, 255, 255, 255), text);
    }

    //--------------------------------------------------------------
    //! 壁1枚の当たり判定に使う形と、元の壁オブジェクトの組
    //--------------------------------------------------------------
    struct WallData {
        Vector3 pos{0,0,0};             //!< 壁パネルの中心 (ワールド座標)
        Vector3 rot{0,0,0};             //!< 壁パネルの回転 (SRT の rot)
        float height{0};                //!< 壁パネルの高さ
        float width{0};                 //!< 壁パネルの幅
        CPlane plane{};                 //!< 壁の平面。法線は正規化済み
        wall* pwallobj{nullptr};        //!< 当たった壁として呼び出し側へ返す
        bool hitflag{ false };          //!< 直近の判定で当たったか
    };

    //--------------------------------------------------------------
    //! 球が当たった壁1枚の判定結果
    //--------------------------------------------------------------
    struct WallCollision {
        WallData walldata;          //!< 判定した時点の壁の写し
        Vector3 penetration;        //!< めり込みの量。求めずに 0 のまま
        Vector3 sliding;            //!< 壁に沿う移動量。求めずに 0 のまま
        Vector3 intersectionPoint;  //!< 球の中心に最も近い OBB 上の点
    };

    //----------------------------------------------------------------------------
    //! 動いた先で球が当たる壁を集める
    //! @param  [in,out] walldatas 判定する壁。各要素の hitflag を判定の結果で書き換える
    //! @param  [in]     radius    球の半径 (ワールドの長さ)
    //! @param  [in]     pos       移動前の球の中心 (ワールド座標)
    //! @param  [in]     velocity  このフレームの移動量
    //! @return 当たった壁ごとの判定結果。penetration と sliding は 0 のまま
    //----------------------------------------------------------------------------
    std::vector<WallCollision> checkWallCollision(
        std::vector<WallData>& walldatas,
        float radius,
        Vector3 pos,
        Vector3 velocity)
    {
        std::vector<WallCollision> hitwalls{};

        Vector3 nextpos = pos + velocity;

        // 平面との距離が半径未満の壁だけを、厚みを持たせた OBB と球で詳しく判定する
        for (auto& wall : walldatas)
        {
            wall.hitflag = false;

            PLANEINFO pi = wall.plane.GetPlaneInfo();
            // 法線は正規化されているため、平面の式の値がそのまま球の中心から平面までの符号付き距離になる
            float lng = pi.plane.a * nextpos.x + pi.plane.b * nextpos.y + pi.plane.c * nextpos.z + pi.plane.d;

            if (fabs(lng) < radius)
            {
                // 平面は厚みを持たないため、奥行き 2.0 の OBB にして球と判定する
                GM31::GE::Collision::BoundingBoxOBB obb;
                obb = GM31::GE::Collision::SetOBB(wall.rot, wall.pos, wall.width, wall.height, 2.0f);

                GM31::GE::Collision::BoundingSphere sphere(nextpos, radius);

                bool sts = GM31::GE::Collision::CollisionSphereOBB(
                    sphere,
                    obb);

                if (sts) {
                    wall.hitflag = true;

                    WallCollision wallcollision;

                    wallcollision.walldata = wall;                  // hitflag を立てた後の写し
                    wallcollision.penetration = Vector3(0, 0, 0);   // 呼び出し側で使わないため求めない
                    wallcollision.sliding = Vector3(0, 0, 0);       // 呼び出し側で使わないため求めない

                    ClosestPtPointOBB(sphere.center, obb, wallcollision.intersectionPoint);
                    hitwalls.push_back(wallcollision);
                }
            }
        }

        return hitwalls;
    }

    //----------------------------------------------------------------------------
    //! モデル空間の境界球を、配置の変換でワールドの境界球にする
    //! @param  [in] localSphere モデル空間の境界球
    //! @param  [in] transform   モデルの配置
    //! @return ワールドの境界球
    //! @detail 拡大率が軸ごとに違う場合も形が球からはみ出さないように、半径には XYZ のうち最も大きい拡大率を掛けます。
    //----------------------------------------------------------------------------
    GM31::GE::Collision::BoundingSphere transformBSphere(
        const GM31::GE::Collision::BoundingSphere& localSphere, const SRT& transform)
    {
        GM31::GE::Collision::BoundingSphere worldSphere;

        worldSphere.center = Vector3::Transform(localSphere.center, transform.GetMatrix());

        float maxScale = std::max({ transform.scale.x, transform.scale.y, transform.scale.z });
        worldSphere.radius = localSphere.radius * maxScale;

        return worldSphere;
    }

    //----------------------------------------------------------------------------
    //! 壁オブジェクトの一覧から、当たり判定に使う壁の形の一覧を作る
    //! @param  [in] walls 闘技場の壁オブジェクト
    //! @return 壁オブジェクトと同じ順の判定用の形。hitflag は false
    //----------------------------------------------------------------------------
    std::vector<WallData> createWallData(
        const std::vector<std::unique_ptr<wall>>& walls)
    {
        std::vector<WallData> walldatas{};
        walldatas.reserve(walls.size());

        for (const auto& wallobj : walls) {
            WallData wd;
            wd.height = wallobj->getheight();
            wd.width = wallobj->getwidth();
            wd.plane = wallobj->getEquation();
            wd.pos = wallobj->getSRT().pos;
            wd.rot = wallobj->getSRT().rot;
            wd.pwallobj = wallobj.get();
            walldatas.push_back(wd);
        }

        return walldatas;
    }

    //----------------------------------------------------------------------------
    //! 壁に当たる移動を、止めるか壁に沿う向きへ変えた移動量を返す
    //! @param  [in,out] walldatas     判定する壁。各要素の hitflag を判定の結果で書き換える
    //! @param  [in]     radius        球の半径 (ワールドの長さ)
    //! @param  [in]     currentCenter 移動前の球の中心 (ワールド座標)
    //! @param  [in]     velocity      このフレームの移動量
    //! @param  [in]     stopOnHit     true なら壁に当たる移動を 0 にし、false なら壁の法線方向の成分を除く
    //! @return 壁に当たらない移動量。沿わせた移動でも当たる場合は 0
    //----------------------------------------------------------------------------
    Vector3 calcWallAdjustedMove(
        std::vector<WallData>& walldatas,
        float radius,
        Vector3 currentCenter,
        Vector3 velocity,
        bool stopOnHit)
    {
        std::vector<WallCollision> hits = checkWallCollision(
            walldatas,
            radius,
            currentCenter,
            velocity);

        if (hits.empty()) {
            return velocity;
        }

        if (stopOnHit) {
            return Vector3(0, 0, 0);
        }

        Vector3 slideVelocity = velocity;
        for (const auto& hit : hits) {
            PLANEINFO pi = hit.walldata.plane.GetPlaneInfo();
            Vector3 normal(pi.plane.a, pi.plane.b, pi.plane.c);
            if (normal.Length() > 0.0001f) {
                normal.Normalize();
                slideVelocity -= normal * slideVelocity.Dot(normal);
            }
        }

        if (slideVelocity.Length() < 0.0001f) {
            return Vector3(0, 0, 0);
        }

        std::vector<WallCollision> slideHits = checkWallCollision(
            walldatas,
            radius,
            currentCenter,
            slideVelocity);

        if (!slideHits.empty()) {
            return Vector3(0, 0, 0);
        }

        return slideVelocity;
    }

    //----------------------------------------------------------------------------
    //! 壁に当たっても止まらず、壁に沿って滑らせた移動量を返す
    //! @param  [in,out] walldatas     判定する壁。各要素の hitflag を判定の結果で書き換える
    //! @param  [in]     radius        球の半径 (ワールドの長さ)
    //! @param  [in]     currentCenter 移動前の球の中心 (ワールド座標)
    //! @param  [in]     velocity      このフレームの移動量
    //! @return 壁から押し戻した後の移動量。押し戻しても壁から抜けられなければ 0
    //! @detail いったん全部動かしてから、めり込んだ壁ごとに法線方向へ押し戻します。
    //!         多角形の闘技場の角では、押し戻した後の位置で別の壁にめり込むことがあるため、数回繰り返します。
    //!         calcWallAdjustedMove は動いた先が壁に重なると止める処理のため、角に来るたびに止まり、壁へ斜めに歩くと進めなくなります。
    //----------------------------------------------------------------------------
    Vector3 calcWallSlideMove(
        std::vector<WallData>& walldatas,
        float radius,
        Vector3 currentCenter,
        Vector3 velocity)
    {
        constexpr int MAX_ITERATIONS = 4;
        // 押し戻しをちょうど半径にすると次のフレームでまた接触と判定されるため、わずかに離す距離
        constexpr float SKIN = 0.01f;
        Vector3 move = velocity;
        for (int iteration = 0; iteration < MAX_ITERATIONS; ++iteration)
        {
            const std::vector<WallCollision> hits = checkWallCollision(
                walldatas, radius, currentCenter, move);
            if (hits.empty())
                break;
            for (const auto& hit : hits)
            {
                const PLANEINFO pi = hit.walldata.plane.GetPlaneInfo();
                Vector3 normal(pi.plane.a, pi.plane.b, pi.plane.c);
                const float normalLength = normal.Length();
                if (normalLength <= 0.0001f)
                    continue;
                normal /= normalLength;
                const float planeD = pi.plane.d / normalLength;
                // 壁の法線の正負に頼らずに判定するため、移動前にいた側を内側とする
                float side = normal.Dot(currentCenter) + planeD >= 0.0f ? 1.0f : -1.0f;
                const Vector3 next = currentCenter + move;
                const float distance = (normal.Dot(next) + planeD) * side;
                const float penetration = radius + SKIN - distance;
                if (penetration > 0.0f)
                    move += normal * (side * penetration);
            }
        }
        // 壁と壁の間に挟まれたように押し戻しても抜けられない場合は、元の位置に留める
        if (!checkWallCollision(walldatas, radius, currentCenter, move).empty() &&
            move.LengthSquared() > 0.0f &&
            checkWallCollision(walldatas, radius, currentCenter, Vector3(0, 0, 0)).empty())
        {
            return Vector3(0, 0, 0);
        }
        return move;
    }

    //----------------------------------------------------------------------------
    //! 壁に当たる移動を、目標の側へ壁に沿って回り込む移動量に変えて返す
    //! @param  [in,out] walldatas     判定する壁。各要素の hitflag を判定の結果で書き換える
    //! @param  [in]     radius        球の半径 (ワールドの長さ)
    //! @param  [in]     currentCenter 移動前の球の中心 (ワールド座標)
    //! @param  [in]     velocity      このフレームの移動量
    //! @param  [in]     targetCenter  回り込む向きを選ぶための目標の位置 (ワールド座標)
    //! @return 壁に当たらない移動量
    //! @detail 壁の接線方向の2つの向きのうち目標に近い側を先に試し、壁から離れる押し出しを足します。
    //!         どちらの向きでも当たる場合は calcWallAdjustedMove で壁に沿わせます。
    //----------------------------------------------------------------------------
    Vector3 calcWallAvoidMove(
        std::vector<WallData>& walldatas,
        float radius,
        Vector3 currentCenter,
        Vector3 velocity,
        Vector3 targetCenter)
    {
        std::vector<WallCollision> hits = checkWallCollision(
            walldatas,
            radius,
            currentCenter,
            velocity);

        if (hits.empty()) {
            return velocity;
        }

        for (const auto& hit : hits) {
            PLANEINFO pi = hit.walldata.plane.GetPlaneInfo();
            Vector3 normal(pi.plane.a, pi.plane.b, pi.plane.c);
            normal.y = 0.0f;
            if (normal.Length() <= 0.0001f) {
                continue;
            }
            normal.Normalize();

            Vector3 tangent(normal.z, 0.0f, -normal.x);
            Vector3 toTarget = targetCenter - currentCenter;
            toTarget.y = 0.0f;
            if (tangent.Dot(toTarget) < 0.0f) {
                tangent = -tangent;
            }

            float speed = velocity.Length();
            if (speed < 0.0001f) {
                speed = 0.5f;
            }

            float signedDistance =
                pi.plane.a * currentCenter.x +
                pi.plane.b * currentCenter.y +
                pi.plane.c * currentCenter.z +
                pi.plane.d;

            Vector3 awayNormal = normal;
            if (signedDistance < 0.0f) {
                awayNormal = -awayNormal;
            }
            else if (std::fabs(signedDistance) <= 0.0001f && velocity.Dot(normal) > 0.0f) {
                awayNormal = -awayNormal;
            }

            float pushOutLength = std::max(0.0f, radius - std::fabs(signedDistance) + 0.5f);
            Vector3 pushOut = awayNormal * pushOutLength;

            Vector3 candidates[2] = {
                tangent * speed + pushOut,
                -tangent * speed + pushOut
            };

            for (const auto& candidate : candidates) {
                std::vector<WallCollision> avoidHits = checkWallCollision(
                    walldatas,
                    radius,
                    currentCenter,
                    candidate);
                if (avoidHits.empty()) {
                    return candidate;
                }
            }
        }

        return calcWallAdjustedMove(walldatas, radius, currentCenter, velocity, false);
    }

    //----------------------------------------------------------------------------
    //! 動かずにその場で球が当たっている壁オブジェクトを集める
    //! @param  [out] hitWallObjects 当たっている壁を末尾へ足す一覧
    //! @param  [in]  walls          闘技場の壁オブジェクト
    //! @param  [in]  radius         球の半径 (ワールドの長さ)
    //! @param  [in]  center         球の中心 (ワールド座標)
    //----------------------------------------------------------------------------
    void collectHitWalls(
        std::vector<wall*>& hitWallObjects,
        const std::vector<std::unique_ptr<wall>>& walls,
        float radius,
        Vector3 center)
    {
        auto walldatas = createWallData(walls);
        auto hits = checkWallCollision(walldatas, radius, center, Vector3(0, 0, 0));
        for (const auto& hit : hits) {
            hitWallObjects.push_back(hit.walldata.pwallobj);
        }
    }

    //----------------------------------------------------------------------------
    //! 壁の一覧に、指定した壁が入っているかを返す
    //! @param  [in] walls  探す壁の一覧
    //! @param  [in] target 探す壁
    //! @retval true  入っている
    //! @retval false 入っていない
    //----------------------------------------------------------------------------
    bool containsWall(const std::vector<wall*>& walls, const wall* target)
    {
        return std::find(walls.begin(), walls.end(), target) != walls.end();
    }

    //----------------------------------------------------------------------------
    //! 判定結果の壁を、まだ入っていなければ壁の一覧へ足す
    //! @param  [in,out] hitWallObjects 当たった壁の一覧。同じ壁を重ねて入れない
    //! @param  [in]     collisions     checkWallCollision の判定結果
    //----------------------------------------------------------------------------
    void appendHitWalls(
        std::vector<wall*>& hitWallObjects,
        std::vector<WallCollision>& collisions)
    {
        for (const auto& hit : collisions) {
            if (!containsWall(hitWallObjects, hit.walldata.pwallobj)) {
                hitWallObjects.push_back(hit.walldata.pwallobj);
            }
        }
    }

    //----------------------------------------------------------------------------
    //! 敵を作って初期化し、狙う相手と配置を設定する
    //! @param  [in] scene  敵を置くシーン
    //! @param  [in] target 敵が狙うプレイヤー
    //! @param  [in] pos    置く位置 (ワールド座標)
    //! @param  [in] rotY   Y 軸回りの向き (ラジアン)
    //! @param  [in] scale  3軸に同じ値を使う拡大率
    //! @return 作った敵
    //----------------------------------------------------------------------------
    std::unique_ptr<enemy> createEnemyObject(
        IScene* scene,
        player* target,
        const Vector3& pos,
        float rotY,
        float scale)
    {
        std::unique_ptr<enemy> newEnemy = std::make_unique<enemy>(scene);
        newEnemy->init();
        newEnemy->setTarget(target);

        SRT srt{};
        srt.pos = pos;
        srt.rot.y = rotY;
        srt.scale = Vector3(scale, scale, scale);
        newEnemy->setSRT(srt);

        return newEnemy;
    }

    //----------------------------------------------------------------------------
    //! 敵同士の体の重なりを水平方向に半分ずつ押し戻す
    //! @param  [in,out] enemies     押し戻す敵の一覧。重なった敵は位置を変えて速度を 0 にする
    //! @param  [in]     localSphere 敵のモデル空間の境界球
    //----------------------------------------------------------------------------
    void resolveEnemyCollisions(
        std::vector<std::unique_ptr<enemy>>& enemies,
        const GM31::GE::Collision::BoundingSphere& localSphere)
    {
        for (size_t i = 0; i < enemies.size(); i++) {
            for (size_t j = i + 1; j < enemies.size(); j++) {
                SRT srtA = enemies[i]->getSRT();
                SRT srtB = enemies[j]->getSRT();
                // 描画するモデルは意図して大きくしているが、押し合いの半径は胴体の大きさに抑え、敵が相手のかなり手前で止まらないようにする
                srtA.scale = Vector3::Min(srtA.scale, Vector3(8.0f, 8.0f, 8.0f));
                srtB.scale = Vector3::Min(srtB.scale, Vector3(8.0f, 8.0f, 8.0f));
                GM31::GE::Collision::BoundingSphere sphereA = transformBSphere(localSphere, srtA);
                GM31::GE::Collision::BoundingSphere sphereB = transformBSphere(localSphere, srtB);

                Vector3 diff = sphereB.center - sphereA.center;
                diff.y = 0.0f;

                float distance = diff.Length();
                float hitDistance = sphereA.radius + sphereB.radius;
                if (distance >= hitDistance) {
                    continue;
                }

                Vector3 pushDir(1, 0, 0);
                if (distance > 0.0001f) {
                    pushDir = diff / distance;
                }

                float pushLength = (hitDistance - distance) * 0.5f;
                srtA.pos -= pushDir * pushLength;
                srtB.pos += pushDir * pushLength;

                enemies[i]->setSRT(srtA);
                enemies[j]->setSRT(srtB);
                enemies[i]->setVel(Vector3(0, 0, 0));
                enemies[j]->setVel(Vector3(0, 0, 0));
            }
        }
    }

    //----------------------------------------------------------------------------
    //! プレイヤーと敵の体の重なりを水平方向に押し戻す
    //! @param  [in,out] playerObj          押し戻すプレイヤー。nullptr なら何もしない
    //! @param  [in,out] enemies            押し戻す敵の一覧
    //! @param  [in]     localPlayerSphere  プレイヤーのモデル空間の境界球
    //! @param  [in]     localEnemySphere   敵のモデル空間の境界球
    //! @param  [in]     lockPlayerPosition true ならプレイヤーを動かさず、重なりの分だけ敵を押し戻す
    //! @detail 壁は考えずに位置をずらすため、壁の外へ出た分は arenaContainmentPush で戻します。
    //----------------------------------------------------------------------------
    void resolvePlayerEnemyCollisions(
        player* playerObj,
        std::vector<std::unique_ptr<enemy>>& enemies,
        const GM31::GE::Collision::BoundingSphere& localPlayerSphere,
        const GM31::GE::Collision::BoundingSphere& localEnemySphere,
        bool lockPlayerPosition)
    {
        if (playerObj == nullptr) {
            return;
        }

        SRT playerSrt = playerObj->getSRT();
        GM31::GE::Collision::BoundingSphere playerSphere = transformBSphere(localPlayerSphere, playerSrt);

        for (auto& enemyObj : enemies) {
            SRT enemySrt = enemyObj->getSRT();
            SRT enemyCollisionSrt = enemySrt;
            enemyCollisionSrt.scale = Vector3::Min(enemyCollisionSrt.scale, Vector3(8.0f, 8.0f, 8.0f));
            GM31::GE::Collision::BoundingSphere enemySphere = transformBSphere(localEnemySphere, enemyCollisionSrt);

            Vector3 diff = enemySphere.center - playerSphere.center;
            diff.y = 0.0f;

            float distance = diff.Length();
            float hitDistance = playerSphere.radius + enemySphere.radius;
            if (distance >= hitDistance) {
                continue;
            }

            Vector3 pushDir(1, 0, 0);
            if (distance > 0.0001f) {
                pushDir = diff / distance;
            }

            const float overlap = hitDistance - distance;
            if (enemyObj->isTailSpinning())
            {
                // 尾回転の間は敵を押し戻さず、プレイヤーだけを押し出す
                // 押し合いの球は敵の位置より前寄りにあるため、体ごと回すと球の中心が円を描いてプレイヤーへ振られる
                // 敵も押し戻すと半回転で約25押し流され、地面に留めた足が追いつかずに足が滑って見える
                playerSrt.pos -= pushDir * overlap;
            }
            else if (lockPlayerPosition)
            {
                // 攻撃中はプレイヤーの位置をアニメーションの根の動きのまま固定する
                // めり込みの補正を敵側へまとめ、プレイヤーが滑って見えないようにする
                enemySrt.pos += pushDir * overlap;
            }
            else
            {
                const float pushLength = overlap * 0.5f;
                playerSrt.pos -= pushDir * pushLength;
                enemySrt.pos += pushDir * pushLength;
            }

            playerObj->setSRT(playerSrt);
            playerObj->setVel(Vector3(0, 0, 0));
            enemyObj->setSRT(enemySrt);
            enemyObj->setVel(Vector3(0, 0, 0));

            playerSphere = transformBSphere(localPlayerSphere, playerSrt);
        }
    }
}    // namespace

//----------------------------------------------------------------------------
//! 線と球の描画に使う共有のリソースを準備する
//----------------------------------------------------------------------------
GameScene::GameScene()
{
    PlaneDrawerInit();
    SphereDrawerInit();
}

//----------------------------------------------------------------------------
//! 竜が闘技場へ降りてくる登場演出を最初から始める
//----------------------------------------------------------------------------
void GameScene::StartEnemyIntro()
{
    // タイトル曲を登場演出へ持ち越さない
    // R キーで再戦するときも、戦闘開始までは無音になるようにする
    SoundManager::StopBgm();
    m_enemyIntroActive = true;
    m_enemyRoarPlayed = false;
    m_enemyIntroRoarTail = false;
    m_enemyIntroTime = 0.0f;
    m_enemyIntroBattleBlendActive = false;
    m_enemyIntroBattleBlendTime = 0.0f;
    // 再戦のときも、前回の攻撃でのカメラの寄りを登場演出の後へ持ち越さない
    m_cameraDistanceCurrent = m_cameraBaseDistance;
    m_enemyAnimationFrame = 0;
    m_enemyAnimationTick = 0.0f;
    m_previousEnemyMotionState = enemy::MotionState::Approach;

    if (m_enemies.empty())
        return;

    SRT enemySrt = m_enemies.front()->getSRT();
    enemySrt.pos = m_enemyIntroLandingPosition +
        Vector3(0.0f, m_enemyProfile->introFallHeight, -m_enemyProfile->introFallBack);
    // 竜は -Z 側へ降り、プレイヤーは原点 (竜から見て +Z 側) にいる
    // 降下中も竜の正面がプレイヤーを向くようにする
    enemySrt.rot = Vector3(0.0f, PI, 0.0f);
    m_enemies.front()->setSRT(enemySrt);
    m_enemies.front()->setVel(Vector3(0.0f, 0.0f, 0.0f));
    m_enemies.front()->resetEncounter();
}

//----------------------------------------------------------------------------
//! 登場演出の降下・着地・咆哮とカメラを進め、終わったら戦闘を始める
//----------------------------------------------------------------------------
void GameScene::UpdateEnemyIntro(float deltaSeconds)
{
    if (m_enemies.empty())
    {
        // 敵がいない素振りの練習では登場演出を飛ばし、すぐ操作を返す
        // 演出の途中で敵を消した場合も登場演出の構図のまま止まらないよう、戦闘のカメラへ戻す
        m_enemyIntroActive = false;
        SoundManager::PlayGameBgm();
        m_camera.BeginBattleTransition(
            m_player->getSRT().pos,
            m_player->getSRT().rot.y);
        return;
    }

    // 降りてくる時間と、着地から吠えるまでの間はモデルごとに違い、大型の Wyvern では長い
    const float fallDuration = m_enemyProfile->introFallSeconds;
    const float roarDelay = m_enemyProfile->introRoarDelay;
    // 吠え始めたところでカットシーンを終えてプレイヤーへ操作を返す。竜は残りの咆哮を戦闘の画面で続け、吠え終わってから動き出す
    const float battleStartTime = fallDuration + roarDelay + ENEMY_INTRO_CONTROL_AFTER_ROAR;
    bool skipped = false;
    // 羽ばたくクリップがあるモデル (Wyvern) は、奥の空から滑るように降りてきて、羽ばたきで速さを落としながら着地する
    // 羽ばたくクリップが無ければ、真上から落ちてくる降り方にする
    const bool flyingDescent = m_enemyFlyAnimation != nullptr;
    const float reach = Combat::EnemyReachScale();
    const float previousIntroTime = m_enemyIntroTime;
    m_enemyIntroTime += deltaSeconds;
    // 再戦のたびに飛来 (約3秒以上) と咆哮 (約4.5秒) を待たずに済むよう、決定ボタンで登場演出を飛ばせるようにする
    // 前の演出を飛ばした押下で続けて飛ばさないよう、始まってから少し待つ。押下は1フレームだけ立つ
    if (m_enemyIntroTime >= ENEMY_INTRO_SKIP_ALLOWED_AFTER &&
        m_enemyIntroTime < battleStartTime &&
        GameInput::Get().IsTriggered(GameAction::Confirm))
    {
        // 鳴っている声と吠える演出の衝撃波を止め、まだ鳴らしていなければ以後も鳴らさない
        SoundManager::StopEnemyRoar();
        m_enemyRoarPlayed = true;
        m_enemyRoarFxSeconds = 0.0f;
        m_roarDistortion.Clear();
        m_enemyIntroTime = battleStartTime;
        skipped = true;
    }
    m_flightWhiteFade = std::max(0.0f, m_flightWhiteFade - deltaSeconds);
    // 着地の瞬間。巨体が落ちてきた重さを、土煙と地面を走る衝撃の輪で見せる
    if (previousIntroTime < fallDuration && m_enemyIntroTime >= fallDuration)
    {
        Vector3 ground = m_enemyIntroLandingPosition;
        ground.y = ARENA_FLOOR_TOP_Y;
        m_enemyMotionFx.SpawnGroundRing(ground, 110.0f * reach, 0.60f, 0.55f);
        // 濃くしすぎると体の下半分が隠れる(撮影で確認)ので、輪で重さを見せ、土煙は薄めにする
        m_enemyMotionFx.SpawnDust(ground, Vector3(0.0f, 0.0f, 0.0f), 26, 90.0f * reach, 14.0f * reach, 1.4f, 0.30f);
        // 大型の敵は着地の重さを揺れでも見せる
        if (flyingDescent)
            m_camera.TriggerShake(3.5f, 0.55f);
        // 足の高さの記録は着地してから取り直す(落ちている間の高さを接地とみなさないように)
        for (EnemyFootTracker& foot : m_enemyFeet)
            foot = EnemyFootTracker{};
    }

    SRT enemySrt = m_enemies.front()->getSRT();
    if (flyingDescent && m_enemyIntroTime < fallDuration)
    {
        const float progress = std::clamp(m_enemyIntroTime / fallDuration, 0.0f, 1.0f);
        const auto smooth = [](float value)
        {
            const float t = std::clamp(value, 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        };
        const float remaining = 1.0f - progress;
        // 前へは早めに進み切り(前半で着地点の上へ来る)、高さはゆっくり下ろす(後半は羽ばたいて浮きながら降りる)
        const float forwardLeft = remaining * remaining * remaining;
        const float heightLeft = std::pow(remaining, 1.7f);
        enemySrt.pos = m_enemyIntroLandingPosition + Vector3(
            0.0f,
            m_enemyProfile->introFallHeight * heightLeft,
            -m_enemyProfile->introFallBack * forwardLeft);
        // 前のめりに滑空してきて (頭が下)、着地点の上で胸を起こして速さを落とし (頭が上)、水平に戻して着地する姿勢の傾き (ラジアン)
        constexpr float GLIDE_PITCH = -0.30f;
        constexpr float FLARE_PITCH = 0.32f;
        constexpr float FLARE_AT = 0.55f;
        if (progress < FLARE_AT)
            enemySrt.rot.x = GLIDE_PITCH + (FLARE_PITCH - GLIDE_PITCH) * smooth(progress / FLARE_AT);
        else
            enemySrt.rot.x = FLARE_PITCH * (1.0f - smooth((progress - FLARE_AT) / (1.0f - FLARE_AT)));
        m_enemyFallWingOpen = 1.0f;
        // 地面が近づくと、羽ばたきの風で足元の土が舞う
        const float heightAboveGround = m_enemyProfile->introFallHeight * heightLeft;
        constexpr float DOWNWASH_INTERVAL = 0.09f;
        if (heightAboveGround < 110.0f &&
            std::floor(m_enemyIntroTime / DOWNWASH_INTERVAL) != std::floor(previousIntroTime / DOWNWASH_INTERVAL))
        {
            Vector3 ground = enemySrt.pos;
            ground.y = ARENA_FLOOR_TOP_Y;
            const float strength = 1.0f - heightAboveGround / 110.0f;
            m_enemyMotionFx.SpawnDust(ground, Vector3(0.0f, 0.0f, 0.0f),
                6 + static_cast<int>(10.0f * strength), 60.0f * reach, 10.0f * reach, 0.9f, 0.10f + 0.16f * strength);
        }
    }
    else if (m_enemyIntroTime < fallDuration)
    {
        const float progress = std::clamp(m_enemyIntroTime / fallDuration, 0.0f, 1.0f);
        // 短いイーズアウトで着地を見せ、瞬間移動に見えないようにする
        // 初期高度を大きくして落下演出として分かりやすくする
        const float remaining = 1.0f - progress;
        enemySrt.pos = m_enemyIntroLandingPosition +
            Vector3(0.0f, 150.0f * remaining * remaining * remaining, 0.0f);
        // 翼を広げて降りてきて、地面が近づいたら一度大きく煽ってたたむ
        // 待機の立ち姿のまま落ちると、上から落とされただけの物に見える
        constexpr float FOLD_START = 0.72f;
        const float fold = std::clamp((progress - FOLD_START) / (1.0f - FOLD_START), 0.0f, 1.0f);
        m_enemyFallWingOpen = 1.0f - fold * fold * (3.0f - 2.0f * fold);
        m_flightFlapPhase += deltaSeconds * 2.0f * PI * 2.2f;
        // 頭から突っ込んできた流れで、前傾から起き上がりながら降りる
        enemySrt.rot.x = -0.55f * remaining * remaining;
    }
    else
    {
        enemySrt.pos = m_enemyIntroLandingPosition;
        enemySrt.rot.x = 0.0f;
        m_enemyFallWingOpen = 0.0f;
    }
    enemySrt.rot.y = PI;
    m_enemies.front()->setSRT(enemySrt);
    m_enemies.front()->setVel(Vector3(0.0f, 0.0f, 0.0f));

    // 降下中は通常のプレイヤー追従カメラから切り替え、
    // ドラゴンを少し近い斜め前方の構図に収める
    // ゲーム原点ではなくモデルの高さを基準にして、空中から着地まで
    // カメラが安定してドラゴンを映すようにする
    const SRT dragonRenderSrt = m_enemies.front()->getRenderSRT();
    const float dragonHeight = std::max(
        (m_localEnemyMeshBounds.max.y - m_localEnemyMeshBounds.min.y) *
        dragonRenderSrt.scale.y,
        40.0f);
    // ゲーム上の原点ではなく、描画後のモデル境界の中心を注視する
    // ドラゴンのモデルは回転補正と原点のずれがあるため、SRT位置だけを見ると
    // 画面内で上下にずれてしまう
    const Vector3 localDragonCenter =
        (m_localEnemyMeshBounds.min + m_localEnemyMeshBounds.max) * 0.5f;
    Vector3 dragonFocus = Vector3::Transform(
        localDragonCenter, dragonRenderSrt.GetMatrix());
    Vector3 cinematicCameraPosition = dragonFocus +
        Vector3(0.0f, std::max(30.0f, dragonHeight * 0.42f),
            // 画面いっぱいにせず、ドラゴン全体が読める距離を保つ
            std::clamp(dragonHeight * 1.45f, 120.0f, 180.0f));
    if (flyingDescent)
    {
        // 大型の敵は、胴を低い位置から見上げて大きさを見せる(上から見下ろすと小さく見える)
        // 見る点はモデルの境界の中心(長い尾の分だけ後ろへずれる)ではなく胴の骨
        Vector3 body{};
        if (GetEnemyBoneWorld(EnemyBone::Body, body))
            dragonFocus = body + Vector3(0.0f, 6.0f * reach, 0.0f);
        cinematicCameraPosition = dragonFocus + Vector3(0.0f, -4.0f * reach, 95.0f * reach);
        cinematicCameraPosition.y = std::max(cinematicCameraPosition.y, 12.0f);
    }
    m_camera.SetCinematicView(cinematicCameraPosition, dragonFocus);

    if (!m_enemyRoarPlayed && m_enemyIntroTime >= fallDuration + roarDelay)
    {
        SoundManager::PlayEnemyRoar();
        // 衝撃波は、声が大きい間(音の0.15〜2.3秒)だけ出す
        StartEnemyRoarEffect(Combat::PoseTuning::INTRO_ROAR_HOLD_END - 0.1f);
        m_enemyRoarPlayed = true;
    }
    // 首を上げ、口を開けたまま吠え、口を閉じる咆哮の動きを、声と合わせるために音を鳴らしてからの秒を渡す
    m_enemies.front()->setIntroRoarTime(
        m_enemyRoarPlayed ? m_enemyIntroTime - (fallDuration + roarDelay) : -1.0f);

    UpdateEnemyAnimation(deltaSeconds);
    UpdateEnemyMotionEffects(deltaSeconds);
    if (m_enemyIntroTime >= battleStartTime)
    {
        m_flightWhiteFade = 0.0f;
        m_enemyFallWingOpen = 0.0f;
        // 飛ばさずに吠え始めまで見た場合は、竜は残りの咆哮を続ける (UpdateEnemyIntroRoarTail)
        // 曲は咆哮の声と重ならないよう、吠え終わってから流す
        m_enemyIntroRoarTail = !skipped && m_enemyRoarPlayed;
        if (!m_enemyIntroRoarTail)
        {
            m_enemies.front()->setIntroRoarTime(-1.0f);
            SoundManager::PlayGameBgm();
            BeginEnemyBattleAnimation();
        }
        m_enemyIntroActive = false;
        m_enemyIntroTime = battleStartTime;
        m_enemies.front()->setSRT(enemySrt);
        m_enemies.front()->resetEncounter();
        LogCombatEvent("battle_start");
        m_camera.BeginBattleTransition(
            m_player->getSRT().pos,
            m_player->getSRT().rot.y);
        // 調整用: dev_settings.ini の auto_lockon=1 で戦闘開始と同時にロックオンする
        // ロックオン中の移動(横歩き・後ろ歩き)やカメラを、毎回Tabを押さずに確かめるため
        if (GetDevSetting("auto_lockon", "0") == "1")
            m_lockOnTarget = true;
        // 難易度の調整用の自動のプレイヤーは、ロックオンして戦う。試合ごとに乱数を変える
        if (m_autoPlayLevel >= 0)
        {
            m_lockOnTarget = true;
            uint32_t seedBase = 1;
            try { seedBase = static_cast<uint32_t>(std::stoul(GetDevSetting("auto_play_seed", "1"))); }
            catch (...) {}
            m_autoPlayer.Reset(m_autoPlayLevel, seedBase * 1000u + static_cast<uint32_t>(g_autoPlayFightIndex));
            m_autoPlayPreviousHp = m_combat.GetPlayerHp();
            m_autoPlayLowestHp = m_autoPlayPreviousHp;
            m_autoPlayHitsTaken = 0;
            for (int& count : m_autoPlayLandedByKind)
                count = 0;
            for (int& count : m_autoPlayHitsByKind)
                count = 0;
            m_autoPlayResultWritten = false;
            m_autoPlayRageCount = 0;
            m_autoPlayWasEnraged = false;
        }
        // 調整・撮影用: player_start_z で戦闘開始時のプレイヤーの位置を奥(+Z、壁の方)へずらす
        // 突進が壁にぶつかる様子を撮るには、プレイヤーの後ろに壁が来ている必要があるため
        // player_start_x は横の壁の方へずらす(壁際でロックオンしたときのカメラを確かめるため)
        const std::string playerStartZ = GetDevSetting("player_start_z", "");
        const std::string playerStartX = GetDevSetting("player_start_x", "");
        if ((!playerStartZ.empty() || !playerStartX.empty()) && m_player)
        {
            SRT start = m_player->getSRT();
            start.pos = Vector3(
                playerStartX.empty() ? 0.0f : std::stof(playerStartX),
                start.pos.y,
                playerStartZ.empty() ? 0.0f : std::stof(playerStartZ));
            m_player->setSRT(start);
        }
        // 調整・撮影用: enemy_start_x / enemy_start_z で敵の位置を決める(壁際で攻撃させたときの動きを確かめるため)
        const std::string enemyStartZ = GetDevSetting("enemy_start_z", "");
        const std::string enemyStartX = GetDevSetting("enemy_start_x", "");
        if ((!enemyStartZ.empty() || !enemyStartX.empty()) && !m_enemies.empty() && m_enemies.front())
        {
            SRT start = m_enemies.front()->getSRT();
            start.pos.x = enemyStartX.empty() ? start.pos.x : std::stof(enemyStartX);
            start.pos.z = enemyStartZ.empty() ? start.pos.z : std::stof(enemyStartZ);
            m_enemies.front()->setSRT(start);
        }
        // 調整用: enemy_passive=1 で敵を攻撃させない(プレイヤーの攻撃モーションを落ち着いて見るため)
        m_enemies.front()->setPassive(GetDevSetting("enemy_passive", "0") == "1");
        // 敵の攻撃の選び方の乱数。既定では実行のたびに変わる
        // 調整・撮影用: enemy_ai_seed で固定する。自動のプレイヤーの試合は、比べられるよう auto_play_seed と試合の番号から決める
        {
            const std::string aiSeed = GetDevSetting("enemy_ai_seed", "");
            if (!aiSeed.empty())
            {
                try { m_enemies.front()->reseedAttackRandom(std::stoull(aiSeed)); }
                catch (...) {}
            }
            else if (m_autoPlayLevel >= 0)
            {
                uint64_t seedBase = 1;
                try { seedBase = std::stoull(GetDevSetting("auto_play_seed", "1")); }
                catch (...) {}
                m_enemies.front()->reseedAttackRandom(seedBase * 7919u + static_cast<uint64_t>(g_autoPlayFightIndex));
            }
        }
        // 調整・撮影用: rage_at_start=1 で戦闘開始と同時に怒らせる
        // 実際に怒らせるには260ダメージ分殴る必要があり、咆哮や怒り中の動きを見るのに時間がかかるため
        // 怒ったときと同じく、声と咆哮の演出(衝撃波・画面の歪み)も出す
        // 登場の咆哮の続きは先に終える。続けたままだと、怒って状態が変わったのを「吠えている間に止められた」とみなし、怒りの咆哮の声と演出まで止める
        if (GetDevSetting("rage_at_start", "0") == "1")
        {
            FinishEnemyIntroRoarTail(true);
            m_enemies.front()->forceRage();
            SoundManager::PlayEnemyRoar();
            StartEnemyRoarEffect(Combat::Tuning::ENEMY_RAGE_ROAR_SECONDS * 0.8f);
        }
        // 撮影・比較用: enemy_attack_pose=0 で構えの演出を切り、構えの演出が無い見た目と比べられるようにする
        enemy::setAttackPoseEnabled(GetDevSetting("enemy_attack_pose", "1") != "0");
    }
}

//----------------------------------------------------------------------------
//! デバッグ画面に音量の調整のタブを表示する
//----------------------------------------------------------------------------
void GameScene::DebugAudio()
{
    if (!ImGui::BeginTabItem("音量"))
        return;

    float bgmVolume = SoundManager::GetBgmVolume();
    if (ImGui::SliderFloat("戦闘BGM", &bgmVolume, 0.0f, 1.0f, "%.2f"))
        SoundManager::SetBgmVolume(bgmVolume);

    float sfxVolume = SoundManager::GetSfxVolume();
    if (ImGui::SliderFloat("効果音", &sfxVolume, 0.0f, 1.0f, "%.2f"))
        SoundManager::SetSfxVolume(sfxVolume);

    ImGui::Text("次回の起動へ自動で保存されます");
    ImGui::Text("保存先: audio_settings.ini");
    if (ImGui::Button("音量を初期値へ戻す"))
        SoundManager::ResetVolumes();
    ImGui::EndTabItem();
}

//----------------------------------------------------------------------------
//! 竜の動きを、登場の立ち姿から戦闘の歩きへつなぎ始める
//----------------------------------------------------------------------------
void GameScene::BeginEnemyBattleAnimation()
{
    // 戦闘開始時のWalk先頭へ、直前に表示したIdle姿勢からつなぐ
    // 位置は補間せず、回転だけを短時間ブレンドする
    m_enemyIntroBattleBlendActive = true;
    m_enemyIntroBattleBlendTime = 0.0f;
    m_enemyIntroBlendFromFrame = m_enemyLastSampledFrame;
    m_enemyIntroBlendFromFraction = m_enemyLastSampledFraction;
    // カットシーン中のIdle姿勢を戦闘開始後のWalkへ持ち越さない
    // ここで先頭へ戻すことで、遷移直後に後ろ足だけ前フレームの姿勢へ
    // 残るスナップを防ぐ
    m_enemyAnimationFrame = 0;
    m_enemyAnimationTick = 0.0f;
}

//----------------------------------------------------------------------------
//! カットシーンが終わった後も続く登場の咆哮を進める
//! @return 竜がまだ吠えていて、敵の AI を止めておく場合は true
//----------------------------------------------------------------------------
bool GameScene::UpdateEnemyIntroRoarTail(float deltaSeconds)
{
    if (!m_enemyIntroRoarTail)
        return false;
    if (m_enemies.empty() || !m_enemies.front())
    {
        m_enemyIntroRoarTail = false;
        return false;
    }
    enemy& foe = *m_enemies.front();
    // 咆哮の姿勢とクリップの位置は、登場の始まりからの時刻で決めているため、カットシーンの後も同じ時計を進める
    m_enemyIntroTime += deltaSeconds;
    const float sinceSound =
        m_enemyIntroTime - (m_enemyProfile->introFallSeconds + m_enemyProfile->introRoarDelay);
    // 吠えている間に殴られて怯んだ・怒った・倒れた場合は、吠えるのをやめてすぐ戦闘の動きへ移る
    // 吠えている間の竜は AI を止めているため、状態が近づく (resetEncounter の初期値) から変わったら外から変えられたと分かる
    const bool interrupted =
        foe.getMotionState() != enemy::MotionState::Approach || m_combat.IsEnemyDefeated();
    if (interrupted || sinceSound >= ENEMY_INTRO_ROAR_SOUND_SECONDS)
    {
        FinishEnemyIntroRoarTail(interrupted);
        return false;
    }
    foe.setIntroRoarTime(sinceSound);
    return true;
}

//----------------------------------------------------------------------------
//! 登場の咆哮を終え、竜を戦闘の動きへ移す
//----------------------------------------------------------------------------
void GameScene::FinishEnemyIntroRoarTail(bool interrupted)
{
    if (!m_enemyIntroRoarTail)
        return;
    m_enemyIntroRoarTail = false;
    if (interrupted)
    {
        SoundManager::StopEnemyRoar();
        m_enemyRoarFxSeconds = 0.0f;
        m_roarDistortion.Clear();
    }
    if (!m_enemies.empty() && m_enemies.front())
        m_enemies.front()->setIntroRoarTime(-1.0f);
    SoundManager::PlayGameBgm();
    BeginEnemyBattleAnimation();
}

//----------------------------------------------------------------------------
//! 1フレーム分の入力・プレイヤー・敵・当たり判定・カメラ・演出を更新する
//----------------------------------------------------------------------------
void GameScene::update(uint64_t deltatime)
{
    auto& input = CInputManager::GetInstance();
    const float realDeltaSeconds = std::clamp(static_cast<float>(deltatime) * 0.000001f, 0.0f, 0.1f);
    // 決着の演出の間は時間を遅くする。この先のアニメーション・エフェクト・敵の更新はすべて遅い時間で進む
    // 演出の進行とカメラだけは realDeltaSeconds で進める
    if (m_battleFinish != BattleFinish::None)
    {
        m_battleFinishTime += realDeltaSeconds;
        deltatime = static_cast<uint64_t>(static_cast<double>(deltatime) * BattleFinishTimeScale());
    }
    const bool battleFinishing = m_battleFinish != BattleFinish::None;
    // 調整用のスローを掛けても視点は普通の速さで回せるよう、カメラはスローを掛ける前の時間で動かす
    const float cameraDeltaSeconds = std::clamp(static_cast<float>(deltatime) * 0.000001f, 0.0f, 0.1f);
    // 調整用に動きをゆっくりにするか止めて見る。devmode のときだけ有効で、通常の起動では押しても何も起きない
    bool debugTimeStepping = false;
    if (DebugUI::IsGameplayDefaultVisible() && !ImGui::GetIO().WantTextInput)
    {
        if (input.IsKeyTriggered(DIK_F7))
        {
            static constexpr float SCALES[] = { 1.0f, 0.5f, 0.25f, 0.1f };
            int next = 0;
            for (int i = 0; i < 4; ++i)
                if (m_debugTimeScale >= SCALES[i] - 0.001f) { next = (i + 1) % 4; break; }
            m_debugTimeScale = SCALES[next];
        }
        if (input.IsKeyTriggered(DIK_F8))
            m_debugTimeFrozen = !m_debugTimeFrozen;
        if (input.IsKeyTriggered(DIK_F9))
        {
            m_debugTimeFrozen = true;
            m_debugStepRequested = true;
        }
    }
    if (m_debugTimeFrozen && m_debugStepRequested)
    {
        // 1コマ = 1/60秒ぶん進める(遅くする倍率はかけない。コマ送りは1コマずつ見るためのもの)
        debugTimeStepping = true;
        m_debugStepRequested = false;
        deltatime = 16667;
    }
    else if (m_debugTimeScale < 0.999f)
    {
        deltatime = static_cast<uint64_t>(static_cast<double>(deltatime) * m_debugTimeScale);
    }
    const bool debugTimeHeld = m_debugTimeFrozen && !debugTimeStepping;
    const float deltaSeconds = std::clamp(static_cast<float>(deltatime) * 0.000001f, 0.0f, 0.1f);
    // マウスを動かすだけでカメラが回る操作のため、カーソルをゲーム画面に閉じ込めて隠す
    // デバッグ表示を触るときは左 Alt でカーソルを出す
    if (input.IsKeyTriggered(DIK_LMENU))
        m_mouseLookCaptured = !m_mouseLookCaptured;
    // 一時停止(Esc・パッドのSTART)。戦闘中だけ。止めている間は戦闘の時間も進めない
    // 飛来・登場の演出・決着の演出・タイムラインエディターの間は、それぞれの進行を優先する
    if (!m_flightActive && !m_enemyIntroActive && !battleFinishing && !m_resultRequested &&
        !m_timelineEditor.IsOpen() && GameInput::Get().IsTriggered(GameAction::Pause))
    {
        m_paused = !m_paused;
    }
    if (m_paused)
    {
        // 止めている間はカーソルを返す(ほかのウィンドウを触れるように)。再開すると下の処理でまた閉じ込める
        DebugUI::SetCursorLocked(false);
        DebugUI::SetCursorVisible(true);
        return;
    }
    if (!m_enemyIntroActive && !debugTimeHeld)
        m_battleSeconds += realDeltaSeconds;
    // 調整・撮影用: lockon_at で、戦闘開始から指定の秒数でロックオンする
    // auto_lockon は開始と同時なので、カメラが敵を向いたまま回らない。回り込む動きを確かめるときに使う
    {
        static const std::string lockOnAt = GetDevSetting("lockon_at", "");
        if (!lockOnAt.empty() && !m_debugLockOnAtDone && !m_enemyIntroActive && !m_enemies.empty() &&
            m_battleSeconds >= std::stof(lockOnAt))
        {
            m_lockOnTarget = true;
            m_debugLockOnAtDone = true;
        }
    }
    // 調整用: dev_settings.ini の auto_walk で自動的に歩かせる(1=前へ、2=右へ、3=左へ、4=後ろへ)
    // 撮影で動きを確認するとき、外からキー入力を送らずに済ませるため
    if (m_player)
    {
        static const std::string autoWalk = GetDevSetting("auto_walk", "0");
        // auto_walk_tap=押す秒数,離す秒数 で、移動を小刻みに入れたり切ったりする
        // (連打したときに歩きが途切れず続くかを、キー入力を送らずに確かめるため)
        static const std::string autoWalkTap = GetDevSetting("auto_walk_tap", "");
        static float tapOnSeconds = 0.0f;
        static float tapOffSeconds = 0.0f;
        static bool tapParsed = false;
        if (!tapParsed)
        {
            tapParsed = true;
            const size_t comma = autoWalkTap.find(',');
            if (comma != std::string::npos)
            {
                tapOnSeconds = std::stof(autoWalkTap.substr(0, comma));
                tapOffSeconds = std::stof(autoWalkTap.substr(comma + 1));
            }
        }
        bool tapHeld = true;
        if (tapOnSeconds > 0.0f && tapOffSeconds > 0.0f)
        {
            const float cycle = tapOnSeconds + tapOffSeconds;
            tapHeld = std::fmod(m_battleSeconds, cycle) < tapOnSeconds;
        }
        const float tap = tapHeld ? 1.0f : 0.0f;
        m_player->setDebugForcedMove(
            tap * (autoWalk == "1" ? 1.0f : (autoWalk == "4" ? -1.0f : 0.0f)),
            tap * (autoWalk == "2" ? 1.0f : (autoWalk == "3" ? -1.0f : 0.0f)));
    }
    // 飛来の場面(ローディング画面)の間は、ほかの更新を通さない
    // 終わったフレームは下へ進み、そのまま登場演出の最初のコマを作る(白の下で姿勢が切り替わる)
    if (m_flightActive)
    {
        DebugUI::SetCursorLocked(false);
        DebugUI::SetCursorVisible(false);
        UpdateDragonFlight(realDeltaSeconds);
        if (m_flightActive)
            return;
    }
    // F6: 攻撃のタイムラインエディターを開く・閉じる。開いている間はゲームを止める
    if (GameFlow::developerKeysEnabled && input.IsKeyTriggered(DIK_F6) && !ImGui::GetIO().WantTextInput && m_player && !battleFinishing)
    {
        if (m_timelineEditor.IsOpen())
            CloseTimelineEditor();
        else
            OpenTimelineEditor();
    }
    // 起動引数 --timeline(VSの構成「攻撃タイムライン」)なら、最初からエディターを開いておく
    if (GameFlow::openAttackTimelineOnStart && m_player && !m_timelineEditor.IsOpen())
    {
        GameFlow::openAttackTimelineOnStart = false;
        OpenTimelineEditor();
    }
    // エディターをウィンドウの×で閉じた場合も、閉じたときの後片付けをする
    if (m_timelineEditorWasOpen && !m_timelineEditor.IsOpen())
        CloseTimelineEditor();
    // エディターでは、タイムラインを触るためにカーソルを出しておく
    const bool lockCursor = m_mouseLookCaptured && !m_resultRequested && !m_timelineEditor.IsOpen();
    DebugUI::SetCursorLocked(lockCursor);
    DebugUI::SetCursorVisible(!lockCursor);
    if (m_timelineEditor.IsOpen())
    {
        UpdateTimelineEditor(deltaSeconds);
        return;
    }
    // 調整用の停止中は、カメラだけ動かして残りの更新を通さない(止めた姿勢を回り込んで見る)
    // 時間を0で進めると、移動量を時間で割る処理があちこちにあるため、更新そのものを止める
    if (debugTimeHeld)
    {
        if (!battleFinishing)
            UpdateGameplayCamera(cameraDeltaSeconds);
        return;
    }
    // ゲームの操作はGameInput(仮想コントローラー)から「行動」として受け取る
    // キーボード・マウスとゲームパッドのどちらで押したかは、ここでは区別しない
    const GameInput& gameInput = GameInput::Get();
    if (!m_enemyIntroActive && !battleFinishing && gameInput.IsTriggered(GameAction::LockOn))
    {
        if (m_lockOnTarget)
        {
            m_lockOnTarget = false;
        }
        else if (!m_enemies.empty() && !m_combat.IsEnemyDefeated())
        {
            m_lockOnTarget = true;
        }
        else if (m_player)
        {
            // ロックオンできる相手がいないときは、カメラをプレイヤーの背後へ回す
            m_camera.RequestRecenter(m_player->getSRT().rot.y);
        }
    }

    if (input.IsKeyTriggered(DIK_R))
    {
        // 決着の演出の途中で仕切り直しても、演出と倒れた姿勢を持ち越さない
        m_battleFinish = BattleFinish::None;
        m_battleFinishTime = 0.0f;
        m_playerAnimator.StopDeathMotion();
        m_combat.Reset();
        ApplyDebugEnemyStartHp();
        m_playerWeaponTrail.Clear();
        m_hitEffect.Clear();
        m_enemyFireball.Clear();
        ClearEnemyMotionEffects();
        m_lockOnTarget = false;
        m_lastPlayerComboStep = 0;
        m_lastPlayerHeavyAttack = false;
        m_playerStamina = PLAYER_MAX_STAMINA;
        StartEnemyIntro();
        SRT playerReset = m_player->getSRT();
        playerReset.pos = Vector3(0, 0, 0);
        playerReset.rot = Vector3(0, 0, 0);
        m_player->setSRT(playerReset);
        m_player->resetMotion();
    }
    if (m_enemyIntroActive)
    {
        UpdateEnemyIntro(deltaSeconds);
        return;
    }
    if (m_enemies.empty() || m_combat.IsEnemyDefeated())
        m_lockOnTarget = false;
    // 難易度の調整用: auto_play で、腕前を決めた自動のプレイヤーが操作する
    // 押した操作は、人が押した操作と同じ道 (先行入力・回避の可否・スタミナ) を通す
    AutoPlay::Action autoAction{};
    if (m_autoPlayLevel >= 0 && !battleFinishing && m_player && !m_enemies.empty())
    {
        autoAction = UpdateAutoPlay(deltaSeconds);
        // 進みたい向き (ワールド) を、カメラから見た前・右の入力へ直す。移動の入力はカメラの向きを基準にするため
        const float cameraYaw = m_camera.GetYaw();
        const float forward = -std::sinf(cameraYaw) * autoAction.move.x + std::cosf(cameraYaw) * autoAction.move.z;
        const float right = std::cosf(cameraYaw) * autoAction.move.x + std::sinf(cameraYaw) * autoAction.move.z;
        m_player->setDebugForcedMove(forward, right);
    }
    // 調整・撮影用: auto_attack=1 で弱攻撃を押し続ける(最後の一撃の演出を、実際に当てて撮るため)
    // auto_attack_delay は押し始めるまでの戦闘の秒数(走り出してから押してダッシュ攻撃を撮るため)
    static const bool autoAttackSetting = GetDevSetting("auto_attack", "0") == "1";
    static const float autoAttackDelay = std::stof(GetDevSetting("auto_attack_delay", "0"));
    // auto_attack_until は押すのをやめる戦闘の秒数 (auto_heavy にも効く)。コンボを出し切った後の立ち姿を撮るため。0 ならやめない
    static const float autoAttackUntil = std::stof(GetDevSetting("auto_attack_until", "0"));
    const bool autoAttackTime = autoAttackUntil <= 0.0f || m_battleSeconds < autoAttackUntil;
    const bool autoAttack = autoAttackSetting && m_battleSeconds >= autoAttackDelay && autoAttackTime;
    // 調整用: input_probe で、回避と攻撃を決まった時刻に押したことにする(戦闘記録で結果を見る)
    bool probeAttack = false;
    bool probeDodge = false;
    if (!battleFinishing)
        UpdateInputProbe(realDeltaSeconds, probeAttack, probeDodge);
    // 決着の後は操作を受け付けない(倒れるところを見せる時間)
    const bool attackPressed = gameInput.IsTriggered(GameAction::Attack) || probeAttack;
    // 撮影用: auto_heavy=1 で強攻撃を押し続ける。auto_dodge=1 で1.5秒ごとに回避する(どちらも動きの確認用)
    static const bool autoHeavy = GetDevSetting("auto_heavy", "0") == "1";
    static const bool autoDodge = GetDevSetting("auto_dodge", "0") == "1";
    static float autoDodgeTimer = 0.0f;
    bool autoDodgeNow = false;
    if (autoDodge)
    {
        autoDodgeTimer += deltaSeconds;
        if (autoDodgeTimer >= 1.5f)
        {
            autoDodgeTimer = 0.0f;
            autoDodgeNow = true;
        }
    }
    // 調整用: auto_dodge_on_attack=-0.10,0.00,0.10 で、敵の攻撃の判定が始まる時刻から決まった秒数ずれた時に回避する
    // 攻撃ごとに次の値へ進み、最後まで行ったら最初へ戻る。ジャスト回避の受付の広さを戦闘記録で確かめるため
    static const std::vector<float> autoDodgeOffsets = [] {
        std::vector<float> offsets;
        std::stringstream list(GetDevSetting("auto_dodge_on_attack", ""));
        std::string item;
        while (std::getline(list, item, ','))
        {
            try { offsets.push_back(std::stof(item)); }
            catch (...) {}
        }
        return offsets;
    }();
    // 調整用: auto_counter_after_dodge=0.3,0.8 で、上の自動回避から決まった秒数後に弱攻撃を1回押す
    // 回避ごとに次の値へ進む。反撃の受付の長さを戦闘記録で確かめるため
    static const std::vector<float> autoCounterDelays = [] {
        std::vector<float> delays;
        std::stringstream list(GetDevSetting("auto_counter_after_dodge", ""));
        std::string item;
        while (std::getline(list, item, ','))
        {
            try { delays.push_back(std::stof(item)); }
            catch (...) {}
        }
        return delays;
    }();
    static float autoCounterTimer = -1.0f;
    static size_t autoCounterIndex = 0;
    bool autoCounterNow = false;
    if (autoCounterTimer >= 0.0f && !autoCounterDelays.empty())
    {
        autoCounterTimer += deltaSeconds;
        const float delay = autoCounterDelays[autoCounterIndex % autoCounterDelays.size()];
        if (autoCounterTimer >= delay)
        {
            autoCounterTimer = -1.0f;
            ++autoCounterIndex;
            autoCounterNow = true;
            LogCombatEvent("auto_counter_after_dodge", "", delay);
        }
    }
    static float autoDodgeWindupTime = 0.0f;
    static size_t autoDodgeIndex = 0;
    static bool autoDodgeSent = false;
    if (!autoDodgeOffsets.empty() && !m_enemies.empty())
    {
        const enemy::MotionState enemyState = m_enemies.front()->getMotionState();
        if (enemyState == enemy::MotionState::Windup || enemyState == enemy::MotionState::Active)
        {
            autoDodgeWindupTime += deltaSeconds;
            const float anticipation =
                Combat::EnemyAttackOf(m_enemies.front()->getAttackKind()).frames.anticipationSeconds;
            const float offset = autoDodgeOffsets[autoDodgeIndex % autoDodgeOffsets.size()];
            if (!autoDodgeSent && autoDodgeWindupTime - anticipation >= offset)
            {
                autoDodgeSent = true;
                autoDodgeNow = true;
                autoCounterTimer = 0.0f;
                LogCombatEvent("auto_dodge_on_attack", "", offset);
            }
        }
        else if (autoDodgeWindupTime > 0.0f)
        {
            // 回避は1回の攻撃に1度だけにするため、攻撃が終わるまで次の値へ進めない
            autoDodgeWindupTime = 0.0f;
            autoDodgeSent = false;
            ++autoDodgeIndex;
        }
    }
    const bool rawAttackTriggered = !battleFinishing && (attackPressed || autoAttack || autoCounterNow || autoAction.attack);
    const bool rawHeavyAttackTriggered = !battleFinishing &&
        (gameInput.IsTriggered(GameAction::HeavyAttack) || (autoHeavy && autoAttackTime) || autoAction.heavy);
    const bool rawDodgeTriggered = !battleFinishing &&
        (gameInput.IsTriggered(GameAction::Dodge) || probeDodge || autoDodgeNow || autoAction.dodge);
    const bool playerDodgeActive = m_player->isDodging();

    // 戦闘記録: 押した瞬間に、そのときプレイヤーが何をしていたかを書く
    // auto_attack は毎フレーム押したことになるので記録しない
    const auto bufferedName = [](BufferedAction action) {
        switch (action)
        {
        case BufferedAction::Attack: return "attack";
        case BufferedAction::HeavyAttack: return "heavy";
        case BufferedAction::Dodge: return "dodge";
        default: return "none";
        }
    };
    if (m_combatLog && !battleFinishing)
    {
        const char* context = m_player->isKnockedBack() ? "knocked_back"
            : playerDodgeActive ? "dodging"
            : m_combat.IsPlayerAttacking() ? "attacking"
            : "free";
        if (attackPressed)
            LogCombatEvent("press_attack", context);
        if (rawHeavyAttackTriggered)
            LogCombatEvent("press_heavy", context);
        if (rawDodgeTriggered)
            LogCombatEvent("press_dodge", context);
    }

    // 先行入力。押した瞬間に出せなかった攻撃・回避を覚えておく
    // 回避中のクリックや、回避で切れない攻撃の振り始めのスペースを捨てると、押したのに出ないと感じる場面が生まれる
    if (m_bufferedAction != BufferedAction::None)
    {
        // 回避中に押した攻撃は、回避が終わるまで期限を減らさない
        // 回避 (0.50秒) の最中も 0.30秒の期限を減らすと、回避を押して 0.22秒以内に押した攻撃は回避の終わりまでに消えて出ない
        // 回避の途中で敵の空振りを見て押したのに出ないと、竜の隙を突けないと誤って学んでしまう
        // 待つのは回避の長さまでなので、忘れた頃に勝手に攻撃が出ることはない
        // 比較用に、デバッグ表示の「戦闘」タブか dev_settings.ini の dodge_attack_buffer_hold=0 で、回避中も期限を減らす扱いにできる
        const bool holdDuringDodge = m_holdAttackBufferDuringDodge && playerDodgeActive &&
            (m_bufferedAction == BufferedAction::Attack || m_bufferedAction == BufferedAction::HeavyAttack);
        if (!holdDuringDodge)
            m_bufferedActionTime -= deltaSeconds;
        if (m_bufferedActionTime <= 0.0f)
        {
            LogCombatEvent("buffer_expired", bufferedName(m_bufferedAction));
            m_bufferedAction = BufferedAction::None;
        }
    }
    // 吹き飛ばされている間の入力は覚えない(飛ばされ終わった瞬間に勝手に動くと、被弾の代償が薄れる)
    if (m_player->isKnockedBack())
    {
        if (m_bufferedAction != BufferedAction::None)
            LogCombatEvent("buffer_cleared", bufferedName(m_bufferedAction), 0.0f, "knocked_back");
        m_bufferedAction = BufferedAction::None;
    }
    else
    {
        // 攻撃中の攻撃は戦闘側がコンボの予約として受け付けるので、ここで覚えるのは回避中だけ
        const auto remember = [this, &bufferedName](BufferedAction action) {
            if (m_bufferedAction != BufferedAction::None && m_bufferedAction != action)
                LogCombatEvent("buffer_replaced", bufferedName(m_bufferedAction), 0.0f, bufferedName(action));
            m_bufferedAction = action;
            m_bufferedActionTime = INPUT_BUFFER_SECONDS;
            LogCombatEvent("buffer_set", bufferedName(action), m_bufferedActionTime);
        };
        if (playerDodgeActive && rawHeavyAttackTriggered)
            remember(BufferedAction::HeavyAttack);
        else if (playerDodgeActive && rawAttackTriggered)
            remember(BufferedAction::Attack);
        // 回避は、今すぐ出せないときだけ覚える(出せるときはそのまま出る)
        const bool dodgeBlockedNow = playerDodgeActive || !m_player->isDodgeReady() ||
            (m_combat.IsPlayerAttacking() && !m_combat.CanCancelPlayerAttack(m_attackCancelEndFrame));
        if (rawDodgeTriggered && dodgeBlockedNow)
            remember(BufferedAction::Dodge);
        // 回避を覚えた後に攻撃を押し直したら、後から押した方(攻撃=コンボの予約)を優先する
        else if (!playerDodgeActive && (rawAttackTriggered || rawHeavyAttackTriggered) &&
            m_bufferedAction == BufferedAction::Dodge)
        {
            LogCombatEvent("buffer_cleared", "dodge", 0.0f, "attack_pressed_later");
            m_bufferedAction = BufferedAction::None;
        }
    }
    // 覚えていた入力を、出せる状態になったら今押したものとして扱う
    const bool bufferedAttack = !playerDodgeActive && m_bufferedAction == BufferedAction::Attack;
    const bool bufferedHeavyAttack = !playerDodgeActive && m_bufferedAction == BufferedAction::HeavyAttack;
    const bool attackTriggered = rawAttackTriggered || bufferedAttack;
    const bool heavyAttackTriggered = rawHeavyAttackTriggered || bufferedHeavyAttack;
    if (bufferedAttack || bufferedHeavyAttack)
        m_bufferedAction = BufferedAction::None;
    // コンボ入力はボタンを押した瞬間だけ受け付ける
    // ボタンを押し続けても次の攻撃を予約せず、追加段数には再クリックを必要とする
    // 回避中のクリックは戦闘システムへ渡さない。回避中に攻撃を開始すると、
    // player::update()が回避移動を優先してreturnするため、回避の移動量を
    // 持ったまま攻撃モーションだけが始まる状態になる
    // 吹き飛ばされている間も攻撃を受け付けない。飛ばされながら剣を振れると、
    // 被弾が「読み違えた代償」にならない
    const bool playerKnockedBack = m_player->isKnockedBack();
    // 走っている最中に弱攻撃を押すとダッシュ攻撃(突進斬り)になる
    // 判定は前フレームの移動状態で行い、戦闘側とアニメーション側で同じ値を使う
    const bool playerWasRunning = m_player->getMotionState() == player::MotionState::Run;
    const bool attackInput = attackTriggered && !playerDodgeActive && !playerKnockedBack;
    const bool heavyAttackInput = heavyAttackTriggered && !playerDodgeActive && !playerKnockedBack;
    const bool attackStarted = (attackInput || heavyAttackInput) &&
        m_combat.CanStartPlayerAttack();
    if (bufferedAttack || bufferedHeavyAttack)
        LogCombatEvent("buffer_used", bufferedHeavyAttack ? "heavy" : "attack", attackStarted ? 1.0f : 0.0f,
            attackStarted ? "attack_started" : "passed_to_combo");
    // ジャスト回避の後の反撃の受付は、前転の最中は減らさず、転がり終わってから数える
    // 前転の長さは攻撃が届いた時刻によって残りが変わるため、転がっている間に数えると受付の長さが毎回変わる
    // 回避中に押した攻撃は先行入力で転がり終わりに出るので、それも反撃になる
    if (m_justDodgeCounterTimer > 0.0f && !playerDodgeActive)
        m_justDodgeCounterTimer = std::max(0.0f, m_justDodgeCounterTimer - deltaSeconds);
    if (attackStarted && m_justDodgeCounterTimer > 0.0f)
    {
        // この攻撃(コンボの続きを含む)が終わるまでに当たれば、反撃として敵を怯ませる
        m_counterAttackActive = true;
        m_justDodgeCounterTimer = 0.0f;
        LogCombatEvent("counter_attack_start");
    }
    if (attackStarted)
        LogCombatEvent("player_attack_start",
            heavyAttackInput ? "heavy" : (playerWasRunning ? "dash" : "weak"),
            (bufferedAttack || bufferedHeavyAttack) ? 1.0f : 0.0f,
            (bufferedAttack || bufferedHeavyAttack) ? "from_buffer" : "direct");
    if (attackStarted)
    {
        AimPlayerAttack();
        if (heavyAttackInput)
            m_playerAnimator.PlayHeavyAttackMotion(1);
        else if (playerWasRunning)
            m_playerAnimator.PlayDashAttackMotion();
        else
            m_playerAnimator.PlayAttackMotion(1);
        BeginAttackTimeline(Combat::PlayerAttackSlotOf(
            heavyAttackInput, 1, !heavyAttackInput && playerWasRunning));
        m_lastPlayerComboStep = 1;
        m_lastPlayerHeavyAttack = heavyAttackInput;
    }
    const bool dodgeTriggered = rawDodgeTriggered ||
        (m_bufferedAction == BufferedAction::Dodge && !attackStarted);
    // 調整・撮影用: auto_sprint=1 で走り続ける(auto_walk と組み合わせて「逃げる」動きを撮る)
    static const bool autoSprint = GetDevSetting("auto_sprint", "0") == "1";
    const bool sprinting = (gameInput.IsPressed(GameAction::Sprint) || autoSprint || autoAction.sprint) &&
        !battleFinishing && !m_combat.IsPlayerAttacking() && !m_player->isDodging();
    if (sprinting)
        m_playerStamina = std::max(0.0f, m_playerStamina - 28.0f * deltaSeconds);
    else if (!m_player->isDodging())
        m_playerStamina = std::min(PLAYER_MAX_STAMINA, m_playerStamina + 20.0f * deltaSeconds);
    const bool canCancelAttack =
        m_combat.CanCancelPlayerAttack(m_attackCancelEndFrame);
    const bool canDodge = dodgeTriggered && m_playerStamina >= 25.0f &&
        !attackStarted && !m_player->isDodging() && m_player->isDodgeReady() && !playerKnockedBack &&
        (!m_combat.IsPlayerAttacking() || canCancelAttack);
    if (rawDodgeTriggered && !canDodge && m_combatLog)
    {
        // 押した回避が今は出なかった理由。回避中・攻撃の振り始めなら上で予約されている
        const char* reason = playerKnockedBack ? "knocked_back"
            : m_player->isDodging() ? "dodging_buffered"
            : !m_player->isDodgeReady() ? "dodge_interval_buffered"
            : m_playerStamina < 25.0f ? "stamina"
            : attackStarted ? "attack_started"
            : "attack_not_cancelable_buffered";
        LogCombatEvent("dodge_not_started", reason, m_playerStamina);
    }
    if (canDodge)
    {
        LogCombatEvent("dodge_start",
            m_bufferedAction == BufferedAction::Dodge && !rawDodgeTriggered ? "from_buffer" : "direct",
            m_playerStamina,
            m_combat.IsPlayerAttacking() ? "cancel_attack" : "");
        if (m_bufferedAction == BufferedAction::Dodge)
            m_bufferedAction = BufferedAction::None;
        m_playerStamina -= 25.0f;
        SoundManager::PlayDodge();
        // 攻撃中は足を固定するが、設定したキャンセル時間内の回避だけは
        // 攻撃を中断して逃げられるようにする
        if (m_combat.IsPlayerAttacking())
            m_combat.CancelPlayerAttack();
        m_playerAnimator.PlayDodgeMotion();
        // 同じフレームに押した攻撃は、前転の最中に押した攻撃と同じく覚えておき、前転の後に出す
        if (attackInput || heavyAttackInput)
        {
            m_bufferedAction = heavyAttackInput ? BufferedAction::HeavyAttack : BufferedAction::Attack;
            m_bufferedActionTime = INPUT_BUFFER_SECONDS;
            LogCombatEvent("buffer_set", bufferedName(m_bufferedAction), m_bufferedActionTime, "same_frame_as_dodge");
        }
    }
    // 回避を始めたフレームの攻撃の入力は戦闘側へ渡さない。渡すと、回避で取り消したばかりの攻撃が始まり直し、攻撃の姿のまま前転の距離を滑る
    const bool combatAttackInput = attackInput && !canDodge;
    const bool combatHeavyAttackInput = heavyAttackInput && !canDodge;
    // 攻撃中は移動キーを押していても移動させない。攻撃中の下半身へ歩きのモーションを重ねる処理は残すが、プレイヤーのワールドでの移動は許可しない
    // 歩きのアニメーションを攻撃へ重ねることと、歩きながら攻撃することを分け、攻撃はその場で行う仕様にする
    // 前転の移動が終わった後の起き上がりの間に移動を押したら、起き上がりを切り上げてすぐ歩き出せるようにする
    // 起き上がりの間も足を止めると、回避1回ごとに操作の利かない時間ができ、動きが重く感じられるため
    bool dodgeRecoveryCancelled = false;
    if (!canDodge && !m_player->isDodging() && !battleFinishing &&
        !m_combat.IsPlayerAttacking() && m_playerAnimator.IsDodgeMotionPlaying())
    {
        if (m_player->hasMoveInput())
        {
            m_playerAnimator.EndDodgeMotionEarly();
            dodgeRecoveryCancelled = true;
        }
    }
    const bool attackAnimationPlaying = m_playerAnimator.IsMotionPlaying() &&
        !m_player->isDodging() && !canDodge && !dodgeRecoveryCancelled;
    const bool lockPlayerMovement =
        battleFinishing ||
        m_combat.IsPlayerAttacking() ||
        (attackStarted && !canDodge) ||
        attackAnimationPlaying;

    auto walldatas = createWallData(m_walls);
    m_hitWallObjects.clear();

    SRT prevPlayerSrt = m_player->getSRT();
    GM31::GE::Collision::BoundingSphere prevPlayerSphere = transformBSphere(m_localbsplayer, prevPlayerSrt);

    // ロックオンしてもカメラだけが敵を追い、体は入力した方向を向いて動く。体まで敵へ向けるとき、この定数を true にする
    // true の場合は、移動のブレンドツリーの横歩きと後ろ歩きが使われる
    constexpr bool LOCK_ON_FACES_TARGET = false;
    if (LOCK_ON_FACES_TARGET && m_lockOnTarget && !m_enemies.empty() && !m_enemyIntroActive)
        m_player->setLockOnTarget(true, m_enemies.front()->getSRT().pos);
    else
        m_player->setLockOnTarget(false, Vector3(0.0f, 0.0f, 0.0f));
    { PROFILE_CPU("プレイヤーの更新"); m_player->update(deltatime, m_camera.GetYaw(), lockPlayerMovement, sprinting, canDodge); }

    SRT playerSrt = m_player->getSRT();
    GM31::GE::Collision::BoundingSphere nextPlayerSphere = transformBSphere(m_localbsplayer, playerSrt);
    Vector3 playerMove = nextPlayerSphere.center - prevPlayerSphere.center;
    // 壁に当たったら止めずに、壁に沿って滑らせる
    // 歩き・回避・吹き飛ばし・攻撃の踏み込みのどれも、ここを通る
    // モデルの境界球のままでは細すぎて壁を素通りするため、壁の判定には PlayerWallRadius の太さを使う
    const float playerWallRadius = PlayerWallRadius(prevPlayerSphere.radius);
    Vector3 adjustedPlayerMove = calcWallSlideMove(
        walldatas,
        playerWallRadius,
        prevPlayerSphere.center,
        playerMove);

    if (adjustedPlayerMove.Length() < playerMove.Length()) {
        auto playerHitWalls = checkWallCollision(
            walldatas,
            playerWallRadius,
            prevPlayerSphere.center,
            playerMove);
        appendHitWalls(m_hitWallObjects, playerHitWalls);
    }

    playerSrt.pos = prevPlayerSrt.pos + adjustedPlayerMove;
    m_player->setSRT(playerSrt);
    // カメラの自動追従に使う実際の移動速度。吹き飛ばされている間は自分で動いていないので0にする
    // (飛ばされた向きへカメラが回ると、何に飛ばされたのかが画面から外れる)
    m_playerWorldVelocity = (deltaSeconds > 0.0001f && !m_player->isKnockedBack())
        ? adjustedPlayerMove / deltaSeconds
        : Vector3(0.0f, 0.0f, 0.0f);
    if (adjustedPlayerMove.Length() < playerMove.Length()) {
        m_player->setVel(Vector3(0, 0, 0));
    }
    if (m_playerAnimationMesh && m_player)
    {
        PROFILE_CPU("プレイヤーのアニメ");
        // 移動のブレンドツリーへ渡す、キャラクターから見た速度(単位/秒)
        // 壁に押し戻された分を含めるため、入力ではなく実際に動いた量から求める
        // (壁に向かって歩き続けても、その場で足踏みしないように)
        // 吹き飛ばし・回避の移動はブレンドツリーへ入れない(それぞれ専用の見た目がある)
        float velocityRight = 0.0f;
        float velocityForward = 0.0f;
        if (deltaSeconds > 0.0001f &&
            !m_player->isKnockedBack() && !m_player->isDodging())
        {
            const SRT currentPlayerSrt = m_player->getSRT();
            const float moveX = (currentPlayerSrt.pos.x - prevPlayerSrt.pos.x) / deltaSeconds;
            const float moveZ = (currentPlayerSrt.pos.z - prevPlayerSrt.pos.z) / deltaSeconds;
            // プレイヤーの正面は(-sin, -cos)。右は(正面.z, -正面.x)
            // カメラの右方向(cos, sin)と同じ規約になるように決めている
            // (カメラと同じ向きを向いたとき、キャラクターの右 = 画面の右)
            const float yaw = currentPlayerSrt.rot.y;
            const float forwardX = -std::sinf(yaw);
            const float forwardZ = -std::cosf(yaw);
            const float rightX = forwardZ;
            const float rightZ = -forwardX;
            velocityForward = moveX * forwardX + moveZ * forwardZ;
            velocityRight = moveX * rightX + moveZ * rightZ;
        }
        m_playerAnimator.Update(
            *m_playerAnimationMesh,
            m_playerBoneComb,
            {
                // 吹き飛ばし中は歩行扱いにしない。飛ばされる速さで脚が歩行を刻むと、
                // 自分で後ろへ走っているように見えるため
                m_player->getMotionState() != player::MotionState::Knockback &&
                (m_player->getMotionState() == player::MotionState::Walk ||
                m_player->getMotionState() == player::MotionState::Run ||
                m_player->getMotionState() == player::MotionState::Dodge ||
                m_player->getVel().Length() > 0.01f),
                m_player->getMotionState() == player::MotionState::Run,
                m_player->getMotionState() == player::MotionState::Jump,
                m_player->getMotionTime(),
                deltaSeconds,
                velocityRight,
                velocityForward,
                true,
                // 移動を押しているか。離したあとの減速中は「止まろうとしている」として、
                // 一歩を踏み切って足を揃えにいく(CCharacterAnimator::UpdateLocomotionBlendSpace)
                m_player->getMotionState() == player::MotionState::Walk ||
                m_player->getMotionState() == player::MotionState::Run
            });


        // 接地している足のつま先をワールドへ固定し、脚をIKで合わせる(足の滑りを消す)
        UpdateFootLock(deltaSeconds);

        //---- 接地。変形後の体の一番低い点を毎フレーム測り、地面の高さに合わせる ----
        // 足の IK より後で行う。先に行うと IK で脚を動かした分だけ高さがずれる (実測で待機中に平均1.37単位)
        // IK で使う高さは1フレーム前の値になるが、IK の目標は水平だけを固定し高さを含まないため問題にならない
        // 骨の初期姿勢 (棒立ち) の高さで固定すると、クリップの脚の高さが初期姿勢と違うために体が浮く
        // 実測では、腰が沈む前提で作られた歩きのクリップで0.3〜2.0単位、攻撃中は最大4.6単位浮き、歩きをやめた瞬間に足の固定がその高さで掛かる
        // 足元の高さは足の骨から求める。剣がメッシュに入っているため、全頂点の最下点を使うと剣を振り下ろしたときに剣の先が最下点になり、足が浮く
        // 最初のフレームで頂点の最下点と足の骨の差 (靴底までの距離) を測り、以後はそれを足す。頂点を CPU で変形しなくて済むため軽い
        // 前転だけは体を丸めて背中から接地するため、頂点の最下点を使う
        float lowestFootY = 0.0f;
        bool haveFootBones = false;
        {
            const std::string* footBones[] = {
                &m_leftLegChain.foot, &m_leftLegChain.toe,
                &m_rightLegChain.foot, &m_rightLegChain.toe };
            for (const std::string* bone : footBones)
            {
                Vector3 position{};
                if (bone->empty() ||
                    !m_playerAnimationMesh->GetBoneModelPosition(*bone, position))
                    continue;
                if (!haveFootBones || position.y < lowestFootY)
                    lowestFootY = position.y;
                haveFootBones = true;
            }
        }
        Vector3 hipPosition{};
        const bool haveHip = !m_leftLegChain.upperLeg.empty() &&
            m_playerAnimationMesh->GetBoneModelPosition(m_leftLegChain.upperLeg, hipPosition);
        if (haveFootBones && !m_playerSoleOffsetReady)
        {
            m_playerSoleOffsetY = m_playerAnimationMesh->GetAnimatedLocalMinY() - lowestFootY;
            if (haveHip)
                m_playerStandingHipHeight = hipPosition.y - lowestFootY;
            m_playerSoleOffsetReady = true;
        }
        // 力尽きて倒れる間も前転と同じく体が地面に着くので、頂点の最下点で合わせる
        const bool useFootBones =
            haveFootBones && m_playerSoleOffsetReady && !m_player->isDodging() &&
            !m_playerAnimator.IsDeathMotionPlaying();
        // 前転の移動が終わった直後は、まだ背中が床に付いていて足が宙にある。そこで足の高さへ合わせると、背中が床へめり込む (実測で最大1.8単位)
        // 脚の付け根が足より高くなるにつれて、頂点の最下点から足の骨へ移し、立ち姿の高さの半分で足だけに任せる
        constexpr float FOOT_SUPPORT_HIP_RATIO = 0.5f;
        float footSupport = useFootBones ? 1.0f : 0.0f;
        if (useFootBones && haveHip && m_playerStandingHipHeight > 0.0f &&
            (m_playerAnimator.IsDodgeMotionPlaying() || m_playerAnimator.IsReturningToLocomotion()))
        {
            footSupport = std::clamp(
                (hipPosition.y - lowestFootY) / (m_playerStandingHipHeight * FOOT_SUPPORT_HIP_RATIO), 0.0f, 1.0f);
        }
        float lowestLocalY = lowestFootY + m_playerSoleOffsetY;
        if (footSupport < 1.0f)
        {
            const float lowestVertexY = m_playerAnimationMesh->GetAnimatedLocalMinY();
            lowestLocalY = lowestVertexY + (lowestLocalY - lowestVertexY) * footSupport;
        }
        const float groundedOffset =
            m_playerGroundY - lowestLocalY * m_player->getSRT().scale.y;
        if (!m_playerGroundOffsetReady)
        {
            m_playerGroundOffsetY = groundedOffset;
            m_playerGroundOffsetReady = true;
        }
        // 技の間は、クリップで本当に体を持ち上げた分だけ浮かせる
        // 一番低い足を地面へ合わせる処理を技にも当てると、ダッシュ攻撃で脚を抱えた分だけ体が引き下ろされ、膝が地面に着いたまま飛ぶ
        // 技の間は体を下げないだけにすると、跳んでいない弱1・弱3・強攻撃でも足が初期姿勢より高い分だけ浮く
        // 腰が上がったかでは、膝を伸ばしただけでも腰が上がるため区別できない
        // そのため技ごとに地面を離れる技かを決め (ダッシュ攻撃・前転・強3。CombatAttackTable の leavesGround)、離れる技の間だけ体を下げず、ほかの技は足を地面に着ける
        const bool clipDecidesHeight =
            m_combat.IsPlayerAttacking() || m_playerAnimator.IsMotionPlaying() ||
            m_player->isKnockedBack();
        // 前転の移動が終わった後の起き上がりでは、体はもう地面に着いている。離れる技のまま扱うと、足を引き寄せた分だけ浮く
        const bool risingFromDodge =
            m_playerAnimator.IsDodgeMotionPlaying() && !m_player->isDodging();
        const bool leavingGround =
            clipDecidesHeight && m_playerAnimator.AttackLeavesGround() && !risingFromDodge;
        const float targetGroundOffset = leavingGround
            ? std::max(groundedOffset, m_playerStandingGroundOffsetY)
            : groundedOffset;
        // 体の高さは一番低い足ではなく、踏んでいる足の高さに合わせる
        // 走りには両足とも地面を離れる瞬間があり、毎フレーム一番低い足を地面へ下ろすと体が沈む
        // 実測では走りで体が2.34単位 (身長の13%) 上下し、がくがくして見える。歩きでは0.87単位で、人の歩きとほぼ同じ
        // 足が地面へめり込む分はすぐに持ち上げ、足が地面から離れている分はゆっくり追うと、跳ぶ動きを残したまま踏んでいる足の高さに落ち着く
        const float difference = targetGroundOffset - m_playerGroundOffsetY;
        if (difference > 0.0f)
        {
            // めり込みを直す持ち上げ。体が跳ね上がらないように速さだけ制限する
            m_playerGroundOffsetY += std::min(difference, 240.0f * deltaSeconds);
        }
        else
        {
            // 下げる速さは場面で変える。ゆっくり下げる (4/秒) のは走っているときだけ
            // 走りには両足とも地面を離れる瞬間があり、そこで素早く下げると体が沈んで見える
            // それ以外は素早く (60/秒) 下げる。技の間はクリップで足が体へ引き上げられるため、ゆっくりでは追いつけずに浮いたままになる (実測で弱1は平均1.52単位)
            // 技が終わった直後も、脚は前の技の姿勢から戻る途中で足がまだ高く、ゆっくり下げると技の後しばらく浮いたままになる
            // 立ち止まっているときは両足が地面を離れることはないため、素早く下げてよい
            const bool movingNow =
                m_player->getMotionState() == player::MotionState::Run ||
                m_player->getMotionState() == player::MotionState::Walk;
            // 技や前転の直後に歩き・走りへ移ったときは、姿勢が戻り切るまで中間の速さ (25/秒) で下げる
            // 4/秒では、戻る途中で持ち上げた分が残って歩きながら床から浮く。60/秒では、戻る途中の足の上げ下げに体が付いて動き、腰が約0.9単位沈んでから上がる (25/秒では約0.4単位)
            float lowerPerSecond = 60.0f;
            if (movingNow && !clipDecidesHeight)
                lowerPerSecond = m_playerAnimator.IsReturningToLocomotion() ? 25.0f : 4.0f;
            m_playerGroundOffsetY +=
                difference * (1.0f - std::exp(-deltaSeconds * lowerPerSecond));
        }
        m_player->setVisualGroundOffsetY(m_playerGroundOffsetY);

        // 攻撃の踏み込み。アニメーターが溜めた「キャラクターから見た移動量」を
        // ワールドの向きへ直し、次の更新でプレイヤーの位置へ足す(壁の衝突補正を通る)
        float rootRight = 0.0f;
        float rootForward = 0.0f;
        if (m_playerAnimator.ConsumeRootMotion(rootRight, rootForward) &&
            !m_player->isKnockedBack())
        {
            const float yaw = m_player->getSRT().rot.y;
            const float forwardX = -std::sinf(yaw);
            const float forwardZ = -std::cosf(yaw);
            const float rightX = forwardZ;
            const float rightZ = -forwardX;
            m_player->applyRootMotion(Vector3(
                forwardX * rootForward + rightX * rootRight,
                0.0f,
                forwardZ * rootForward + rightZ * rootRight));
        }
        UpdatePlantedFootAnchor();
    }

    // 調整用の攻撃の固定を敵へ渡す。デバッグ表示の「戦闘」タブを開いていないときも dev_settings.ini の force_enemy_attack を有効にするため、毎フレームここで渡す
    if (!m_enemies.empty())
    {
        const Combat::EnemyAttackKind forced =
            m_forcedEnemyAttackIndex == 1 ? Combat::EnemyAttackKind::Bite :
            m_forcedEnemyAttackIndex == 2 ? Combat::EnemyAttackKind::Sweep :
            m_forcedEnemyAttackIndex == 3 ? Combat::EnemyAttackKind::TailSpin :
            m_forcedEnemyAttackIndex == 4 ? Combat::EnemyAttackKind::Fireball :
            m_forcedEnemyAttackIndex == 5 ? Combat::EnemyAttackKind::Charge :
            Combat::EnemyAttackKind::Slam;
        m_enemies.front()->setForcedAttackKind(m_forceEnemyAttack ? &forced : nullptr);
    }
    // カットシーンの後も登場の咆哮を続けている間は、竜の AI を止めて吠え終わるまで動かさない
    const bool enemyHeldForIntroRoar = UpdateEnemyIntroRoarTail(deltaSeconds);
    for (auto& e : m_enemies) {
        SRT prevEnemySrt = e->getSRT();
        const enemy::MotionState previousEnemyMotionState = e->getMotionState();
        SRT prevEnemyCollisionSrt = prevEnemySrt;
        prevEnemyCollisionSrt.scale = Vector3::Min(
            prevEnemyCollisionSrt.scale, Vector3(8.0f, 8.0f, 8.0f));
        GM31::GE::Collision::BoundingSphere prevEnemySphere =
            transformBSphere(m_localbsenemy, prevEnemyCollisionSrt);

        if (!(enemyHeldForIntroRoar && e == m_enemies.front()))
            e->update(deltatime);

        SRT enemySrt = e->getSRT();
        if (previousEnemyMotionState != enemy::MotionState::Active &&
            e->getMotionState() == enemy::MotionState::Active)
        {
            SoundManager::PlayDragonAttack();
            if (e->getAttackKind() == Combat::EnemyAttackKind::Fireball)
                LaunchEnemyFireball(*e);
        }
        SRT nextEnemyCollisionSrt = enemySrt;
        nextEnemyCollisionSrt.scale = Vector3::Min(
            nextEnemyCollisionSrt.scale, Vector3(8.0f, 8.0f, 8.0f));
        GM31::GE::Collision::BoundingSphere nextEnemySphere =
            transformBSphere(m_localbsenemy, nextEnemyCollisionSrt);
        // 動いた量は位置の差で求める。当たりの球は敵の位置より前寄りにあるため、球の中心の差で求めると、その場で向きを変えただけで球の中心が円を描いた分まで動いたことになる
        // その場合、向き直りと尾回転のたびに敵が円を描いて流れ (尾回転の半回転で約25)、地面に留めた足が追いつかずに滑って見える
        // 壁を避ける計算は、向きを変えた後の球を元の位置に置いたものから、位置の差だけ動かして行う
        const Vector3 enemyMove = enemySrt.pos - prevEnemySrt.pos;
        const Vector3 turnedEnemyCenter = nextEnemySphere.center - enemyMove;
        Vector3 adjustedEnemyMove = calcWallAvoidMove(
            walldatas,
            prevEnemySphere.radius,
            turnedEnemyCenter,
            enemyMove,
            playerSrt.pos);

        if (adjustedEnemyMove.Length() < enemyMove.Length()) {
            auto enemyHitWalls = checkWallCollision(
                walldatas,
                prevEnemySphere.radius,
                turnedEnemyCenter,
                enemyMove);
            appendHitWalls(m_hitWallObjects, enemyHitWalls);
        }

        // 突進が壁で止められたかを判定する。壁に浅く当たって沿って滑る分は止まったとみなさず、走る向きへ進めた量が6割未満 (壁へ約37度より正面寄りにぶつかった) のときだけよろめかせる
        // 壁際へ誘って突進を空振りさせると竜が大きな隙を見せる、という立ち回りを作るため
        // 壁の処理ではぶつかった分を壁に沿う向きへ同じ速さで振り替えるため、正面からぶつかっても動けた量の長さは減らず、長さでは判定できない
        const float intendedMove = enemyMove.Length();
        const float chargeYaw = prevEnemySrt.rot.y;
        const Vector3 chargeForward(-std::sinf(chargeYaw), 0.0f, -std::cosf(chargeYaw));
        if (e->isChargeRunning() && intendedMove > 0.01f &&
            adjustedEnemyMove.Dot(chargeForward) < intendedMove * 0.6f)
        {
            OnEnemyChargeHitWall(*e, prevEnemySrt.pos + chargeForward * (26.0f * Combat::EnemyReachScale()), chargeForward);
        }

        enemySrt.pos = prevEnemySrt.pos + adjustedEnemyMove;
        e->setSRT(enemySrt);
        e->setVel(adjustedEnemyMove);
    }
    { PROFILE_CPU("敵のアニメ更新"); UpdateEnemyAnimation(deltaSeconds); }
    // 頭・首・胴・尾・脚が壁にめり込んでいたら、体ごと内側へ押し戻す
    // 上の壁の処理は敵の位置の球1つだけで判定するため、長い体の頭や尾は壁を突き抜ける
    PushEnemyBodyOutOfWalls(deltaSeconds);
    // 敵の動きの演出は、骨の姿勢が決まった後で骨の位置から出す
    { PROFILE_CPU("敵のエフェクト更新"); UpdateEnemyMotionEffects(deltaSeconds); }

    resolveEnemyCollisions(m_enemies, m_localbsenemy);
    resolvePlayerEnemyCollisions(
        m_player.get(),
        m_enemies,
        m_localbsplayer,
        m_localbsenemy,
        lockPlayerMovement);
    // 動きと押し合いがすべて終わった後で、プレイヤーと敵を闘技場の内側へ戻す(壁の外へ出られないように)
    {
        SRT playerSrtAfterPush = m_player->getSRT();
        const GM31::GE::Collision::BoundingSphere playerSphere =
            transformBSphere(m_localbsplayer, playerSrtAfterPush);
        const Vector3 playerPush = arenaContainmentPush(
            playerSphere.center, PlayerWallRadius(playerSphere.radius));
        if (playerPush.LengthSquared() > 0.0f)
        {
            playerSrtAfterPush.pos += playerPush;
            m_player->setSRT(playerSrtAfterPush);
        }
        for (auto& e : m_enemies)
        {
            if (!e)
                continue;
            SRT enemySrtAfterPush = e->getSRT();
            const GM31::GE::Collision::BoundingSphere enemySphere =
                transformBSphere(m_localbsenemy, enemySrtAfterPush);
            const Vector3 enemyPush = arenaContainmentPush(enemySphere.center, enemySphere.radius);
            if (enemyPush.LengthSquared() > 0.0f)
            {
                enemySrtAfterPush.pos += enemyPush;
                e->setSRT(enemySrtAfterPush);
            }
        }
    }
    m_enemyHitFlashTime = std::max(0.0f, m_enemyHitFlashTime - deltaSeconds);
    m_playerDamageFlashTime = std::max(0.0f, m_playerDamageFlashTime - deltaSeconds);
    m_justDodgeFlashTime = std::max(0.0f, m_justDodgeFlashTime - deltaSeconds);
    // 剣の光は受付が開いたら0.06秒で付け、閉じたら0.12秒で消す
    // 反撃が当たった瞬間に受付が閉じるので、消えるのが遅いと崩した後まで光って見える
    {
        const bool glowOn = m_justDodgeCueEnabled && IsCounterReady();
        const float speed = glowOn ? (1.0f / 0.06f) : (1.0f / 0.12f);
        const float target = glowOn ? 1.0f : 0.0f;
        const float step = speed * deltaSeconds;
        m_counterSwordGlow = m_counterSwordGlow < target
            ? std::min(target, m_counterSwordGlow + step)
            : std::max(target, m_counterSwordGlow - step);
        // 脈打ちときらめきの回転に使う時刻。光っていない間は進めない
        m_counterSwordGlowPhase = m_counterSwordGlow > 0.0f ? m_counterSwordGlowPhase + deltaSeconds : 0.0f;
    }

    // 壁への寄せ(衝突)より先に攻撃中の寄せを決める
    // SetCollisionDistanceは基準距離を上限としてクランプするため、
    // 先に基準距離を確定させておかないと壁際で挙動がちぐはぐになる
    // 決着の演出の間はカメラを演出側(UpdateBattleFinishCamera)が動かす
    if (!battleFinishing)
    {
        UpdateCombatCameraDistance(deltaSeconds);
        UpdateArenaCameraCollision();
        UpdateGameplayCamera(cameraDeltaSeconds);
    }
    if (m_playerAnimationMesh && m_player)
    {
        // 移動と衝突補正が終わった後に剣の位置を一度だけ確定する
        // 描画と攻撃判定が同じワールド行列を使うようにする
        const Matrix4x4 playerWorld = m_player->getRenderSRT().GetMatrix();
        m_playerAnimationMesh->UpdateSwordWorldTransform(playerWorld);

        // 剣の軌跡とタイムラインのイベント(効果音・カメラの揺れ・火花)
        // どちらも、再生している技のクリップの時刻で決める(タイムラインエディターで調整した区間・瞬間)
        // 軌跡は既定では攻撃判定と同じ区間に出る。「刃が危険な時間」がそのまま光って見えるので、
        // 予兆と判定を読ませたいこのゲームの方針とも噛み合う
        UpdateAttackTimelineEvents();
    }
    { PROFILE_CPU("剣の軌跡の更新"); m_playerWeaponTrail.Update(deltaSeconds); }
    { PROFILE_CPU("火花の更新"); m_hitEffect.Update(deltaSeconds); }
    if (battleFinishing)
    {
        // 決着の後は戦闘判定を動かさない(倒れた後に当たらないように)
        // 飛んでいる火球はそのまま飛ばす(消えると不自然)が、もう当たらない
        UpdateEnemyFireballs(deltaSeconds, true);
        WriteCaptureLog();
        UpdateBattleFinish(realDeltaSeconds);
    }
    else if (!m_enemies.empty())
    {
        PROFILE_CPU("戦闘判定");
        const Vector3 enemyPosition = m_enemies.front()->getSRT().pos;
        Vector3 swordBase{};
        Vector3 swordTip{};
        Vector3 previousSwordTip{};
        const bool swordTransformValid = m_playerAnimationMesh &&
            m_playerAnimationMesh->GetSwordWorldSweep(swordBase, swordTip, previousSwordTip);
        // 敵とプレイヤーの受け判定はモデル描画と同じSRTを使う
        // 読み込んだ頂点から寸法を作るため、モデルの倍率や回転を変えても
        // 表示モデルとOBBの位置がずれない
        const auto playerObb = GM31::GE::Collision::BuildWorldOBBFromLocalAABB(
            m_localPlayerMeshBounds,
            m_player->getRenderSRT());
        const auto enemyObb = GM31::GE::Collision::BuildWorldOBBFromLocalAABB(
            m_localEnemyMeshBounds,
            m_enemies.front()->getRenderSRT());
        // 敵AIが選んだ攻撃を戦闘システムへ渡す
        // 予兆として見えているモーションと、実際のダメージ・射程・タイミングを一致させるため
        m_combat.SetEnemyAttackKind(m_enemies.front()->getAttackKind());
        // 攻撃判定を正面からの角度で絞るため、敵の向きも渡す
        // 描画用SRTには演出のひねりが入っているので、必ず物理SRTの向きを使う
        m_combat.SetEnemyFacingYaw(m_enemies.front()->getSRT().rot.y);
        // 尾回転は半回転の回数で判定の長さと「一拍で止まっている時間」が変わる
        // 敵AIが決めた回数をそのまま渡し、判定側も同じ計算をする
        m_combat.SetEnemySpinHalfTurns(m_enemies.front()->getSpinHalfTurns());
        // 叩き付けの2連も、判定の長さと当たる回数を敵AIで攻撃を選んだときの値にそろえる
        m_combat.SetEnemySlamCombo(m_enemies.front()->isSlamCombo());
        m_combat.SetPlayerSprinting(playerWasRunning);
        // 吹き飛ばされている間は無敵にする。飛ばされた先で次の攻撃に拾われ続けると、
        // 1回の読み違えで何もできないまま体力を削り切られてしまう
        // 火球の爆発も同じ無敵を見る(前転で爆発をくぐり抜けられる)
        const bool playerInvincible =
            m_player->isKnockedBack() ||
            (m_player->isDodging() &&
            m_player->getDodgeFrame() >= m_dodgeInvincibleStartFrame &&
            m_player->getDodgeFrame() <= m_dodgeInvincibleEndFrame);
        // 部位ごとの当たり判定の形。骨の位置から作るため、描画と同じ姿勢で当たる
        //  - 剣 → 敵: 敵の頭・首・胴・尾・脚・翼のどれかに剣が触れたら当たり
        //  - 敵 → プレイヤー: 振っている部位 (爪・頭・尾、突進なら体) がプレイヤーの頭・胴・腕・脚に触れたら当たり
        // 敵の全体を包む箱や、距離と角度 (扇形) だけの判定では、爪の内側 (懐) にいても当たる
        m_combat.SetEnemyHurtShapes(BuildEnemyHurtShapes());
        m_combat.SetEnemyAttackShapes(BuildEnemyAttackShapes());
        m_combat.SetPlayerHurtShapes(BuildPlayerHurtShapes(playerObb));
        m_combat.Update(
            deltatime,
            m_player->getSRT().pos,
            enemyPosition,
            combatAttackInput,
            combatHeavyAttackInput,
            m_enemies.front()->getMotionState() == enemy::MotionState::Windup,
            playerInvincible,
            swordBase,
            swordTip,
            previousSwordTip,
            swordTransformValid,
            playerObb,
            enemyObb);
        // 体力バーの赤い部分(回復できる体力)を時間で緑へ戻す。決着の後・一時停止中はここを通らない
        m_combat.UpdatePlayerRecovery(deltaSeconds);
        // 命中の演出は体力が減ったかではなく当たったかで出す
        // 体力が減ったかで判定すると、撮影・調整用の無敵で体力を減らさないときに、火花や手応えまで消える
        if (m_combat.DidPlayerHitLand())
        {
            // この音は剣が接触した音として聞こえるため、攻撃入力時ではなく
            // 戦闘システムがダメージを確定したフレームだけ再生する
            SoundManager::PlaySwordSwing();

            // 命中の手応え。ヒットストップ・カメラの揺れ・敵の発光を同じ瞬間に重ねる
            // 強攻撃と、竜が見せた硬直 (隙) へ入れた一撃は手応えを強くして、
            // 「読みが当たった」ことが体で分かるようにする
            const bool heavyHit = m_combat.IsPlayerHeavyAttack();
            const bool punishHit = m_enemies.front()->isInRecovery();
            const float hitScale = (heavyHit ? 1.5f : 1.0f) * (punishHit ? 1.4f : 1.0f);
            LogCombatEvent("player_hit", heavyHit ? "heavy" : "weak", punishHit ? 1.0f : 0.0f,
                punishHit ? "enemy_recovery" : "");

            m_playerAnimator.TriggerHitStop(std::min(0.05f * hitScale, 0.12f));
            m_camera.TriggerShake(1.1f * hitScale, 0.22f);
            m_enemyHitFlashTime = 0.12f;

            // 怯み値を溜める。隙へ入れた攻撃は多く溜まる
            // しきい値を超えたら敵が怯み、構えていた攻撃は取り消される
            const Combat::AttackData& playerAttack = heavyHit
                ? Combat::PlayerHeavyAttack()
                : Combat::PlayerWeakAttack();
            const float postureDamage = static_cast<float>(playerAttack.postureDamage) *
                (punishHit ? Combat::Tuning::PUNISH_POSTURE_MULTIPLIER : 1.0f);
            // 反撃で怯ませるのは1回の攻撃につき1度だけにする。コンボの2段目以降まで必ず怯むと、怯みが途切れず続く
            const bool counterHit = m_counterAttackActive;
            m_counterAttackActive = false;
            // 与えたダメージは怒りにも溜まる。しきい値を超えると敵が咆哮して怒り状態へ入る
            // 怯みより優先する(吠えている最中にのけぞらせると、どちらの動きか分からなくなる)
            // 倒した一撃では怒りも怯みも出さない(このすぐ後で倒れる演出へ入る)
            if (m_combat.IsEnemyDefeated())
            {
            }
            else if (m_enemies.front()->addRageDamage(static_cast<float>(playerAttack.damage)))
            {
                // 咆哮の間は攻撃が来ない。戦闘側の攻撃も取り消して、構えかけを捨てさせる
                m_combat.CancelEnemyAttack();
                SoundManager::PlayEnemyRoar();
                StartEnemyRoarEffect(Combat::Tuning::ENEMY_RAGE_ROAR_SECONDS * 0.8f);
                // 怯みより強く長く揺らす。「相手の圧が一段上がった」ことを体で伝える
                m_camera.TriggerShake(3.0f, 0.55f);
                m_playerAnimator.TriggerHitStop(0.10f);
            }
            else if (counterHit && m_enemies.front()->flinchFromCounter(m_player->getSRT().pos))
            {
                // ジャスト回避からの反撃は、怯み値に関係なく怯ませる。怯み値は溜めず、攻撃で怯ませるときのしきい値を変えない
                // 手応えは怯み値で怯ませたときと同じにして、どちらも「竜の体勢を崩した」と伝える
                m_combat.CancelEnemyAttack();
                m_playerAnimator.TriggerHitStop(0.12f);
                m_camera.TriggerShake(2.2f, 0.30f);
                LogCombatEvent("counter_hit", "enemy_flinch");
            }
            else if (m_enemies.front()->addPostureDamage(postureDamage, m_player->getSRT().pos))
            {
                // 敵AIだけ怯ませて戦闘側の攻撃を残すと、のけぞっている敵から
                // ダメージが飛んでくるので、戦闘側の攻撃も取り消す
                m_combat.CancelEnemyAttack();
                // 怯ませた瞬間は通常の命中より一段強く揺らし、止める
                m_playerAnimator.TriggerHitStop(0.12f);
                m_camera.TriggerShake(2.2f, 0.30f);
            }

            // 火花とダメージ数値。命中点は剣先のワールド座標を使う
            // 剣先は武器ボーンから求めているので、武器やモデルを差し替えても成立する
            // 部位の形で当たったときは、剣が触れた点(刃と部位が重なった所)から出す
            Vector3 hitPoint = swordTransformValid ? swordTip : enemyPosition;
            m_combat.GetPlayerHitContact(hitPoint);
            if (swordTransformValid)
            {
                // 刃の進行方向へ弾く。前フレームの剣先との差から求める
                Vector3 bladeDirection = swordTip - previousSwordTip;
                if (bladeDirection.LengthSquared() < 0.0001f)
                    bladeDirection = swordTip - swordBase;
                m_hitEffect.Spawn(
                    hitPoint,
                    bladeDirection,
                    heavyHit ? 20 : 14,
                    hitScale);
            }
        }
        // 反撃が空振りか回避の取り消しで終わったら、反撃の扱いを解く。残すと、後で始めた別の攻撃まで反撃になる
        if (m_counterAttackActive && !m_combat.IsPlayerAttacking())
        {
            m_counterAttackActive = false;
            LogCombatEvent("counter_missed");
        }

        // 被弾側の手応え。与ダメージより強く揺らし、画面端を赤くする
        // 「今食らった」ことが分からないと、読み合いに失敗した実感が出ない
        // 敵の弱り具合を残り体力から更新する。体力ゲージは出さず、体の変化で伝える
        // 段階が悪くなった瞬間は敵がよろめくので、構えていた攻撃は取り消す
        if (m_enemies.front()->setHealthRatio(
            m_combat.GetEnemyHp() / m_combat.GetEnemyMaxHp()))
        {
            m_combat.CancelEnemyAttack();
            m_camera.TriggerShake(1.8f, 0.30f);
            // 瀕死に入った瞬間だけ苦しげに咆哮させ、もう少しで倒せることを音でも伝える
            // 一撃で倒したときは、断末魔(決着の演出)と声が重なるので鳴らさない
            if (m_enemies.front()->getCondition() == Combat::EnemyCondition::Dying &&
                !m_combat.IsEnemyDefeated())
            {
                SoundManager::PlayEnemyRoar();
                // 苦しげな短い咆哮。怒りの咆哮より短くする
                StartEnemyRoarEffect(0.7f);
            }
        }

        // 戦闘記録: 敵の攻撃判定の結果。どの理由で当たらなかったかを分けて書く
        // 当たらなかった理由は、判定の瞬間の位置で決まる。前転で動いて射程外へ出た場合は
        // 「無敵で受けた」ではなく「射程外」になる。被弾の吹き飛ばしより前に書き、行の状態を判定時にそろえる
        if (m_combatLog)
        {
            const OneVsOneCombat::EnemyHitCheck& check = m_combat.GetEnemyHitCheck();
            if (check.checked)
            {
                const char* result = "avoided_out_of_arc";
                if (check.inRange && check.inArc)
                {
                    if (!check.playerInvincible)
                        result = check.playerDebugInvincible ? "hit_debug_invincible" : "hit";
                    else
                        result = m_player->isKnockedBack() ? "avoided_knockback_invincible" : "avoided_dodge_invincible";
                }
                else if (!check.inRange)
                {
                    result = check.distance > check.maxRange ? "avoided_out_of_range" : "avoided_inside_min_range";
                }
                char note[128];
                std::snprintf(note, sizeof(note), "angle %.1f/%.1f range %.1f-%.1f",
                    check.angleDegrees, check.halfAngleDegrees, check.minRange, check.maxRange);
                LogCombatEvent("enemy_hit_check", result, check.distance, note);
            }
        }

        // ジャスト回避: 当たるはずだった一撃を、転がり始めてすぐの無敵でくぐり抜けたら、反撃の受付を開く
        // 受付の間に攻撃を始めて当てると敵が怯む(命中の処理を参照)。回避しただけでは何も起きない
        // 時間をゆっくりにする演出は入れない。見返りは「反撃で竜の体勢を崩せる」ことだけにする
        // 吹き飛ばしの無敵で抜けた場合と、予兆を見て早めに転がっただけの場合は開かない
        if (m_combat.DidEnemyAttackGetDodged() && m_player->isDodging() && !m_player->isKnockedBack())
        {
            const int dodgeFrame = m_player->getDodgeFrame();
            const bool justDodge = dodgeFrame <= m_justDodgeWindowFrames;
            m_lastDodgeThroughFrame = dodgeFrame;
            m_lastDodgeThroughJust = justDodge;
            if (justDodge && m_justDodgeCounterEnabled)
            {
                m_justDodgeCounterTimer = m_justDodgeCounterSeconds;
                // 見切ったことを伝える軽い揺れ。被弾の揺れより弱くし、食らったと誤解させない
                m_camera.TriggerShake(0.8f, 0.15f);
                // 見切った瞬間に体を一瞬青く光らせる。同じ色が剣に残り、受付の間は剣が光り続ける
                if (m_justDodgeCueEnabled)
                    m_justDodgeFlashTime = m_justDodgeFlashSeconds;
            }
            LogCombatEvent("dodge_through", justDodge ? "just" : "early",
                static_cast<float>(dodgeFrame), justDodge && m_justDodgeCounterEnabled ? "counter_open" : "");
        }

        if (m_combat.DidEnemyHitLand())
        {
            // 被弾したら反撃の受付も、始めていた反撃も取り消す。読み合いに負けた後まで見返りを残さないため
            m_justDodgeCounterTimer = 0.0f;
            m_counterAttackActive = false;
            if (m_autoPlayLevel >= 0)
                ++m_autoPlayLandedByKind[std::clamp(static_cast<int>(m_enemies.front()->getAttackKind()), 0, 5)];
            // 部位の形の判定では enemy_hit_check が書かれないため、当たったこと自体を記録する
            LogCombatEvent("enemy_hit_landed", m_player->isDodging() ? "during_dodge" : "",
                m_player->isDodging() ? static_cast<float>(m_player->getDodgeFrame()) : -1.0f);
            m_camera.TriggerShake(2.6f, 0.35f);
            m_playerDamageFlashTime = 0.45f;

            // 食らった攻撃の重さに応じて吹き飛ばす。向きは敵から離れる方向
            // 攻撃中なら攻撃は取り消す(飛ばされながら剣を振り続けないように)
            const Combat::KnockbackData knockback =
                Combat::EnemyKnockbackOf(m_enemies.front()->getAttackKind());
            Vector3 awayFromEnemy = m_player->getSRT().pos - enemyPosition;
            // 突進は走る向きの横へはね飛ばす。敵から離れる向き(=走る向き)へ飛ばすと、
            // 走り続けている敵がすぐ追いつき、飛ばされた後も体で押して運んでしまう(撮影で確認)
            // 横へ飛ばせば、敵はそのまま通り過ぎる
            if (m_enemies.front()->getAttackKind() == Combat::EnemyAttackKind::Charge)
            {
                const float yaw = m_enemies.front()->getSRT().rot.y;
                const Vector3 forward(-std::sinf(yaw), 0.0f, -std::cosf(yaw));
                const Vector3 right(-forward.z, 0.0f, forward.x);
                const float side = awayFromEnemy.x * right.x + awayFromEnemy.z * right.z;
                awayFromEnemy = right * (side >= 0.0f ? 1.0f : -1.0f) + forward * 0.5f;
            }
            if (m_combat.IsPlayerAttacking())
                m_combat.CancelPlayerAttack();
            m_player->applyKnockback(awayFromEnemy, knockback.speed, knockback.seconds);
            m_playerAnimator.PlayImpactMotion();
        }

        // 戦闘記録: 敵の攻撃の始まり・出し切り・立て直し、前転の終わり
        LogEnemyAttackProgress();

        // 火球。吐いた後も敵の攻撃の段階とは関係なく飛び続けるので、ここで別に進める
        UpdateEnemyFireballs(deltaSeconds, playerInvincible);
        WriteCaptureLog();

        // 調整・撮影用: dev_settings.ini の debug_finish=victory|defeat で、
        // debug_finish_seconds 秒後に決着させる(演出を見るのに毎回戦い切らなくて済むように)
        static const std::string debugFinish = GetDevSetting("debug_finish", "");
        if (!debugFinish.empty() && !m_debugFinishDone &&
            m_battleSeconds >= std::stof(GetDevSetting("debug_finish_seconds", "3")))
        {
            m_debugFinishDone = true;
            m_combat.ForceDefeatForDebug(debugFinish == "victory");
        }

        // どちらかのHPが0になったら決着の演出へ入る(リザルトへは演出の最後に移る)
        if (m_combat.IsEnemyDefeated() || m_combat.IsPlayerDefeated())
            BeginBattleFinish(m_combat.IsEnemyDefeated());
    }
    else
    {
        // 敵がいなくても剣を振れるようにする(素振り)。攻撃の段・判定・硬直は
        // 敵がいるときと同じ表で進めるので、モーションの見た目とつなぎをそのまま確かめられる
        m_combat.SetPlayerSprinting(playerWasRunning);
        m_combat.UpdateWithoutEnemy(deltatime, combatAttackInput, combatHeavyAttackInput);
        // 攻撃対象がいなくても、調整用にプレイヤーと攻撃判定は
        // 描画中の剣へ追従し続ける
        Vector3 swordBase{};
        Vector3 swordTip{};
        Vector3 previousSwordTip{};
        const bool swordTransformValid = m_playerAnimationMesh &&
            m_playerAnimationMesh->GetSwordWorldSweep(
                swordBase, swordTip, previousSwordTip);
        const auto playerObb = GM31::GE::Collision::BuildWorldOBBFromLocalAABB(
            m_localPlayerMeshBounds,
            m_player->getRenderSRT());
        m_combat.SetPlayerHurtShapes(BuildPlayerHurtShapes(playerObb));
        m_combat.UpdatePlayerCollisionDebug(
            swordBase,
            swordTip,
            previousSwordTip,
            swordTransformValid,
            playerObb);
    }

    // 戦闘側でコンボが次の段へ進んだら、その段のモーションを再生する
    // 敵の有無に関係なく通す(敵がいないときもコンボを出せるように)
    const int comboStep = m_combat.GetPlayerComboStep();
    if (m_combat.IsPlayerAttacking() &&
        (comboStep != m_lastPlayerComboStep ||
         m_combat.IsPlayerHeavyAttack() != m_lastPlayerHeavyAttack))
    {
        // コンボの2段目以降も、段の出だしで入力方向へ向き直れるようにする
        AimPlayerAttack();
        if (m_combat.IsPlayerHeavyAttack())
            m_playerAnimator.PlayHeavyAttackMotion(comboStep);
        else
            m_playerAnimator.PlayAttackMotion(comboStep);
        BeginAttackTimeline(Combat::PlayerAttackSlotOf(m_combat.IsPlayerHeavyAttack(), comboStep));
        m_lastPlayerComboStep = comboStep;
        m_lastPlayerHeavyAttack = m_combat.IsPlayerHeavyAttack();
    }
    if (!m_combat.IsPlayerAttacking())
    {
        m_lastPlayerComboStep = 0;
        m_lastPlayerHeavyAttack = false;
    }
}

//----------------------------------------------------------------------------
//! 勝敗が決まった瞬間に、決着の演出 (スローモーション・カメラ・音) を始める
//----------------------------------------------------------------------------
void GameScene::BeginBattleFinish(bool victory)
{
    if (m_autoPlayLevel >= 0)
        WriteAutoPlayResult(victory ? "win" : "lose");
    m_battleFinish = victory ? BattleFinish::Victory : BattleFinish::Defeat;
    m_battleFinishTime = 0.0f;
    m_battleFinishImpactDone = false;
    m_battleFinishRoarPlayed = false;
    m_lockOnTarget = false;
    m_bufferedAction = BufferedAction::None;
    m_justDodgeCounterTimer = 0.0f;
    m_counterAttackActive = false;
    m_lastDodgeThroughFrame = -1;
    m_justDodgeFlashTime = 0.0f;
    m_combat.CancelPlayerAttack();
    m_combat.CancelEnemyAttack();
    GameFlow::SetResult(victory ? GameFlow::Result::Victory : GameFlow::Result::Defeat);
    // 決着の演出のスローモーションの時間を含めないよう、決着の瞬間の戦闘の経過時間を記録する
    GameFlow::SetHuntSeconds(m_battleSeconds);
    // BGMを切る。決着の瞬間の静けさで「終わった」と伝える(咆哮だけが響く)
    SoundManager::StopBgm();
    // 時間の遅れはスローモーションだけで表す。ヒットストップが残っていると、その分だけモーションが遅れて動き出す
    m_playerAnimator.ClearHitStop();

    enemy* foe = m_enemies.empty() ? nullptr : m_enemies.front().get();
    if (victory)
    {
        if (foe)
        {
            foe->beginDeath();
            // 注視点は体の中心。倒れても注視点が上下しないよう、最初に1度だけ測って足元からのずれで持つ
            const SRT render = foe->getRenderSRT();
            const Vector3 localCenter =
                (m_localEnemyMeshBounds.min + m_localEnemyMeshBounds.max) * 0.5f;
            m_finishFocusOffset = Vector3::Transform(localCenter, render.GetMatrix()) - foe->getSRT().pos;
            // 低めを見る。手前に立っているプレイヤーの足元が画面の下で切れないように
            // ただし大きな敵は、体の高さの4割ほどを見る(足元を見ると、立ち上がった頭と翼が画面の上で切れる)
            m_finishFocusOffset.y = std::max(std::clamp(m_finishFocusOffset.y, 6.0f, 14.0f),
                0.4f * MeasureEnemyFinishExtents(*foe).y);
        }
        m_camera.TriggerShake(3.4f, 0.90f);
        // 発光の残り時間は遅い時間で減るため短めにする。0.2では約1秒も金色のままで、倒れる動きが読めない
        m_enemyHitFlashTime = 0.06f;
        // 最後の一撃の火花は大きく。止まった時間の中で火花が開く
        Vector3 swordBase{}, swordTip{}, previousSwordTip{};
        if (m_combat.DidPlayerHitLand() && m_playerAnimationMesh &&
            m_playerAnimationMesh->GetSwordWorldSweep(swordBase, swordTip, previousSwordTip))
        {
            Vector3 bladeDirection = swordTip - previousSwordTip;
            if (bladeDirection.LengthSquared() < 0.0001f)
                bladeDirection = swordTip - swordBase;
            m_hitEffect.Spawn(swordTip, bladeDirection, 34, 2.4f);
        }
    }
    else
    {
        m_playerAnimator.PlayDeathMotion();
        if (foe)
        {
            foe->notifyPlayerFallen();
            // 怒りの咆哮の最中に倒した場合は、もう声が出ているので鳴らし直さない
            m_battleFinishRoarPlayed = foe->isRoaring();
        }
        m_camera.TriggerShake(3.0f, 0.70f);
        m_playerDamageFlashTime = 0.90f;
    }

    // カメラは今いる方角のまま回り込み始める(いきなり反対側へ回ると、何が起きたか見失う)
    m_finishCameraStartPosition = m_camera.GetPosition();
    m_finishCameraStartLookat = m_camera.GetLookat();
    const Vector3 pivot = (victory && foe) ? foe->getSRT().pos : m_player->getSRT().pos;
    m_finishCameraYaw = std::atan2(
        m_finishCameraStartPosition.x - pivot.x,
        m_finishCameraStartPosition.z - pivot.z);
    m_finishCameraOrbitDelta = 0.0f;
    const auto wrapAngle = [](float angle) { return std::atan2(std::sinf(angle), std::cosf(angle)); };
    // その向きへカメラを置いたときに闘技場の内側へ収まるか
    const auto fitsInArena = [&pivot](float yaw, float distance)
    {
        const float x = pivot.x + std::sinf(yaw) * distance;
        const float z = pivot.z + std::cosf(yaw) * distance;
        return x * x + z * z <= FINISH_CAMERA_SAFE_RADIUS * FINISH_CAMERA_SAFE_RADIUS;
    };
    m_finishVictoryDistance = FINISH_VICTORY_CAMERA_DISTANCE;
    m_finishVictoryHeight = 26.0f;
    if (victory && foe)
    {
        // 討伐では、倒れていく敵の全身 (頭から尾の先、立ち上がった頭と翼まで) が入るように、斜め前の高い所へ引いて映す
        // 大きな敵 (Wyvern は頭から尾まで約130、断末魔で立ち上がると頭が約55まで上がる) は、一定の距離から足元を映すと頭・尾・翼が画面の外へ切れるため、大きさから距離を求める
        // 候補は体の斜め前 (左右)・真横 (左右)・斜め後ろ (左右)。闘技場の内側に収まるもののうち、今のカメラに近い方角を使う
        const float foeYaw = foe->getSRT().rot.y;
        const float frontYaw = foeYaw + PI; // 敵の正面にカメラを置く向き
        const Vector3 size = MeasureEnemyFinishExtents(*foe);
        constexpr float HALF_FOV_Y = DirectX::XMConvertToRadians(45.0f) * 0.5f;
        const float tanHalfY = std::tan(HALF_FOV_Y);
        const float aspect = static_cast<float>(Application::GetWidth()) /
            static_cast<float>(std::max(1u, static_cast<unsigned>(Application::GetHeight())));
        const auto distanceFor = [&](float viewFromFront)
        {
            // 横から見える幅と、奥行き(手前へ出る分だけカメラを離す)
            const float s = std::abs(std::sinf(viewFromFront));
            const float c = std::abs(std::cosf(viewFromFront));
            const float seenWidth = size.x * s + size.z * c;
            const float seenDepth = size.x * c + size.z * s;
            const float fitWidth = 0.5f * seenWidth * 1.15f / (tanHalfY * aspect);
            // 断末魔で立ち上がる分を見込んで、高さには余裕を多めに取る
            const float fitHeight = 0.5f * size.y * 1.6f / tanHalfY;
            // 手前へ出る部分(斜めから見た頭や尾)が近すぎないよう、奥行きの4分の1だけ離す
            return std::max(FINISH_VICTORY_CAMERA_DISTANCE, std::max(fitWidth, fitHeight) + 0.25f * seenDepth);
        };
        constexpr float THREE_QUARTER = 0.96f; // 正面から約55度
        const float candidates[] = {
            THREE_QUARTER, -THREE_QUARTER, PI * 0.5f, -PI * 0.5f, PI - THREE_QUARTER, -(PI - THREE_QUARTER) };
        float bestDelta = 0.0f;
        float bestScore = (std::numeric_limits<float>::max)();
        for (const float fromFront : candidates)
        {
            const float yaw = frontYaw + fromFront;
            const float distance = distanceFor(fromFront);
            const float delta = wrapAngle(yaw - m_finishCameraYaw);
            // 壁の外へ出る候補は、出る量に応じて大きく減点する(全部出るときは一番出ないもの)
            const float x = pivot.x + std::sinf(yaw) * distance;
            const float z = pivot.z + std::cosf(yaw) * distance;
            const float overflow = std::max(0.0f, std::sqrt(x * x + z * z) - FINISH_CAMERA_SAFE_RADIUS);
            const float score = overflow * 100.0f + std::abs(delta);
            if (score < bestScore)
            {
                bestScore = score;
                bestDelta = delta;
                m_finishVictoryDistance = distance;
            }
        }
        m_finishCameraOrbitDelta = bestDelta;
        // 少し見下ろす(約17度)。体の重なりがほどけ、倒れた体の全体の形が読める
        m_finishVictoryHeight = m_finishVictoryDistance * 0.3f;
        LogStartup(("game: finish camera size " + std::to_string(size.x) + " x " + std::to_string(size.y) +
            " x " + std::to_string(size.z) + " distance " + std::to_string(m_finishVictoryDistance)).c_str());
    }
    else
    {
        // 力尽きたときは、倒れたハンターを画面の中央に映したまま、渦を巻くようにゆっくり回り込みながら上へ引いていく
        // 回る向きはふだん反時計回りで、引き終わりのカメラが闘技場の壁の外へ出るときだけ時計回りにする
        const auto endOutside = [&](float sign)
        {
            const float yaw = m_finishCameraYaw + sign * FINISH_DEFEAT_SPIN_SPEED * FINISH_DEFEAT_FADE_START;
            return !fitsInArena(yaw, FINISH_DEFEAT_CAMERA_DISTANCE_END);
        };
        m_finishDefeatSpinSign = (endOutside(-1.0f) && !endOutside(1.0f)) ? 1.0f : -1.0f;
        m_finishCameraOrbitDelta = 0.0f;
    }
}

//----------------------------------------------------------------------------
//! 決着の演出の経過時間に応じた、ゲームの時間の進む速さの倍率を返す
//----------------------------------------------------------------------------
float GameScene::BattleFinishTimeScale() const
{
    const bool victory = m_battleFinish == BattleFinish::Victory;
    const float freezeEnd = victory ? FINISH_VICTORY_FREEZE_END : FINISH_DEFEAT_FREEZE_END;
    const float slowEnd = victory ? FINISH_VICTORY_SLOW_END : FINISH_DEFEAT_SLOW_END;
    const float recoverEnd = victory ? FINISH_VICTORY_RECOVER_END : FINISH_DEFEAT_RECOVER_END;
    const float freezeScale = victory ? 0.03f : 0.05f;
    const float slowScale = victory ? 0.22f : 0.35f;
    const float t = m_battleFinishTime;
    if (t < freezeEnd)
        return freezeScale;
    if (t < slowEnd)
        return slowScale;
    if (t >= recoverEnd)
        return 1.0f;
    const float rate = (t - slowEnd) / (recoverEnd - slowEnd);
    return slowScale + (1.0f - slowScale) * rate * rate * (3.0f - 2.0f * rate);
}

//----------------------------------------------------------------------------
//! 決着の演出の音・地響き・カメラを進め、終わったらリザルトかやり直しへ移る
//----------------------------------------------------------------------------
void GameScene::UpdateBattleFinish(float realDeltaSeconds)
{
    if (m_resultRequested || !m_player)
        return;
    const bool victory = m_battleFinish == BattleFinish::Victory;
    enemy* foe = m_enemies.empty() ? nullptr : m_enemies.front().get();
    if (victory)
    {
        // 断末魔。止まった時間が動き出すのと同時に鳴らす
        if (!m_battleFinishRoarPlayed && m_battleFinishTime >= FINISH_VICTORY_FREEZE_END)
        {
            SoundManager::PlayEnemyRoar();
            m_battleFinishRoarPlayed = true;
        }
        // 体が地面に着いた瞬間の地響き。専用の音が無いため、土煙と揺れで見せる
        if (foe && !m_battleFinishImpactDone &&
            foe->getMotionState() == enemy::MotionState::Dead &&
            foe->getStateTime() >= ENEMY_DEATH_BODY_IMPACT_SECONDS)
        {
            m_battleFinishImpactDone = true;
            Vector3 body = foe->getSRT().pos;
            GetEnemyBoneWorld(EnemyBone::Body, body);
            body.y = ARENA_FLOOR_TOP_Y;
            m_enemyMotionFx.SpawnGroundRing(body, 120.0f, 0.65f, 0.55f);
            m_enemyMotionFx.SpawnDust(body, Vector3(0.0f, 0.0f, 0.0f), 30, 95.0f, 15.0f, 1.5f, 0.32f);
            m_camera.TriggerShake(3.0f, 0.60f);
        }
    }
    else if (foe && !m_battleFinishRoarPlayed && foe->isRoaring())
    {
        // 出していた攻撃が終わったら、勝ち誇って吠える
        SoundManager::PlayEnemyRoar();
        StartEnemyRoarEffect(Combat::Tuning::ENEMY_RAGE_ROAR_SECONDS * 0.8f);
        m_battleFinishRoarPlayed = true;
    }

    UpdateBattleFinishCamera(realDeltaSeconds);

    // 見終わった人は決定ボタンで先へ進める(何度も遊ぶと毎回最後まで見るのは長い)
    const float fadeStart = victory ? FINISH_VICTORY_FADE_START : FINISH_DEFEAT_FADE_START;
    if (m_battleFinishTime >= FINISH_SKIP_ALLOWED_AFTER && m_battleFinishTime < fadeStart &&
        GameInput::Get().IsTriggered(GameAction::Confirm))
    {
        m_battleFinishTime = fadeStart;
    }
    if (m_battleFinishTime < fadeStart + FINISH_FADE_SECONDS)
        return;
    m_resultRequested = true;
    // ゲームループを使うならリザルトへ。本編だけなら同じ戦いをやり直す
    if (GameFlow::useGameLoop)
        GameFlow::RequestScene("ResultScene");
    else
        GameFlow::RequestRestart();
}

//----------------------------------------------------------------------------
//! 決着の演出のカメラを、決着の瞬間の構図から演出の構図へつなぎながら動かす
//----------------------------------------------------------------------------
void GameScene::UpdateBattleFinishCamera(float realDeltaSeconds)
{
    const auto smooth = [](float value)
    {
        const float t = std::clamp(value, 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    };
    const bool victory = m_battleFinish == BattleFinish::Victory;
    const enemy* foe = m_enemies.empty() ? nullptr : m_enemies.front().get();
    Vector3 focus{};
    float distance = 0.0f;
    float height = 0.0f;
    float orbit = 0.0f;
    if (victory && foe)
    {
        // 倒れていく敵を、低い位置からゆっくり回り込んで映す
        // 回り込みながら、ゆっくり少しだけ引いていく(倒れ切って静まる間も画が止まらないように)
        focus = foe->getSRT().pos + m_finishFocusOffset;
        const float drift = 1.0f + 0.08f * smooth(m_battleFinishTime / FINISH_VICTORY_FADE_START);
        distance = m_finishVictoryDistance * drift;
        height = m_finishVictoryHeight * drift;
        orbit = m_finishCameraOrbitDelta * smooth(m_battleFinishTime / 2.0f) + 0.04f * m_battleFinishTime;
    }
    else
    {
        // 倒れたハンターを中央に置いたまま、回り込みながら上へ引いていく(引き始めは速く、だんだんゆっくり)
        const float t = std::clamp(m_battleFinishTime / (FINISH_DEFEAT_FADE_START + FINISH_FADE_SECONDS), 0.0f, 1.0f);
        const float pull = 1.0f - (1.0f - t) * (1.0f - t);
        focus = m_player->getSRT().pos;
        focus.y = ARENA_FLOOR_TOP_Y + 6.0f - 3.0f * pull;
        distance = FINISH_DEFEAT_CAMERA_DISTANCE_START +
            (FINISH_DEFEAT_CAMERA_DISTANCE_END - FINISH_DEFEAT_CAMERA_DISTANCE_START) * pull;
        height = FINISH_DEFEAT_CAMERA_HEIGHT_START +
            (FINISH_DEFEAT_CAMERA_HEIGHT_END - FINISH_DEFEAT_CAMERA_HEIGHT_START) * pull;
        orbit = m_finishDefeatSpinSign * FINISH_DEFEAT_SPIN_SPEED * m_battleFinishTime;
    }
    const float yaw = m_finishCameraYaw + orbit;
    Vector3 position = focus + Vector3(std::sinf(yaw) * distance, height, std::cosf(yaw) * distance);
    // 闘技場の外へ出さない(壁の裏から映さない)
    const float radius = std::sqrt(position.x * position.x + position.z * position.z);
    if (radius > FINISH_CAMERA_SAFE_RADIUS)
    {
        position.x *= FINISH_CAMERA_SAFE_RADIUS / radius;
        position.z *= FINISH_CAMERA_SAFE_RADIUS / radius;
    }
    // 決着の瞬間のカメラから、演出の構図へつなぐ
    const float blend = smooth(m_battleFinishTime / 1.2f);
    const Vector3 cameraPosition = Vector3::Lerp(m_finishCameraStartPosition, position, blend);
    const Vector3 cameraLookat = Vector3::Lerp(m_finishCameraStartLookat, focus, blend);
    m_camera.SetCinematicViewWithShake(cameraPosition, cameraLookat, realDeltaSeconds);
}

//----------------------------------------------------------------------------
//! 敵の体の前後・上下・左右の幅をワールドの長さで測る
//----------------------------------------------------------------------------
Vector3 GameScene::MeasureEnemyFinishExtents(const enemy& foe) const
{
    // 休止姿勢のメッシュの箱(ローカル)の8つの角を、描画の行列でワールドへ移し、体の前後・左右・上下の幅を測る
    const Vector3& lo = m_localEnemyMeshBounds.min;
    const Vector3& hi = m_localEnemyMeshBounds.max;
    if (lo == hi)
        return Vector3(0.0f, 0.0f, 0.0f);
    const Matrix4x4 world = foe.getRenderSRT().GetMatrix();
    const float yaw = foe.getSRT().rot.y;
    // 敵の正面の向き(enemy::angleToTarget と同じ取り方)と、右の向き
    const Vector3 forward(-std::sinf(yaw), 0.0f, -std::cosf(yaw));
    const Vector3 right(std::cosf(yaw), 0.0f, -std::sinf(yaw));
    float minF = (std::numeric_limits<float>::max)(), maxF = -minF;
    float minR = minF, maxR = -minF, minY = minF, maxY = -minF;
    for (int corner = 0; corner < 8; ++corner)
    {
        const Vector3 local(
            (corner & 1) ? hi.x : lo.x,
            (corner & 2) ? hi.y : lo.y,
            (corner & 4) ? hi.z : lo.z);
        const Vector3 p = Vector3::Transform(local, world);
        minF = std::min(minF, p.Dot(forward)); maxF = std::max(maxF, p.Dot(forward));
        minR = std::min(minR, p.Dot(right)); maxR = std::max(maxR, p.Dot(right));
        minY = std::min(minY, p.y); maxY = std::max(maxY, p.y);
    }
    return Vector3(maxF - minF, maxY - minY, maxR - minR);
}

//----------------------------------------------------------------------------
//! 決着の演出の上下の黒帯と、リザルトへ移る前の暗転を画面の手前に描く
//----------------------------------------------------------------------------
void GameScene::DrawBattleFinishOverlay()
{
    if (m_battleFinish == BattleFinish::None)
        return;
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImDrawList* drawList = ImGui::GetForegroundDrawList(viewport);
    const ImVec2 min = viewport->Pos;
    const ImVec2 max(min.x + viewport->Size.x, min.y + viewport->Size.y);
    // 上下の黒帯。登場演出と同じく「ここは操作する場面ではない」と伝える
    const float barRate = std::clamp(m_battleFinishTime / 0.6f, 0.0f, 1.0f);
    const float barHeight = viewport->Size.y * 0.10f * barRate * (2.0f - barRate);
    drawList->AddRectFilled(min, ImVec2(max.x, min.y + barHeight), IM_COL32(4, 6, 10, 255));
    drawList->AddRectFilled(ImVec2(min.x, max.y - barHeight), max, IM_COL32(4, 6, 10, 255));
    // 最後に暗くしてリザルトへ移る
    const float fadeStart = m_battleFinish == BattleFinish::Victory
        ? FINISH_VICTORY_FADE_START
        : FINISH_DEFEAT_FADE_START;
    const float fade = std::clamp((m_battleFinishTime - fadeStart) / FINISH_FADE_SECONDS, 0.0f, 1.0f);
    if (fade > 0.0f)
        drawList->AddRectFilled(min, max, IM_COL32(0, 0, 0, static_cast<int>(255.0f * fade)));
}

//----------------------------------------------------------------------------
//! 始めた技のタイムラインのイベントを、技の使い始めから追い始める
//----------------------------------------------------------------------------
void GameScene::BeginAttackTimeline(Combat::PlayerAttackSlot slot)
{
    m_playingAttackSlot = slot;
    m_attackTimelineActive = true;
    // 技の使い始めより前から数え始める(使い始めちょうどに置いたイベントも起こすため)
    m_lastAttackEventClipTime = Combat::EditablePlayerAttack(slot).clipStart - 0.0001f;
}

//----------------------------------------------------------------------------
//! 反撃の受付の間、剣の刃に沿って光を描く
//----------------------------------------------------------------------------
void GameScene::DrawCounterSwordGlow()
{
    if (m_counterSwordGlow <= 0.0f || !m_playerAnimationMesh)
        return;
    Vector3 base{};
    Vector3 tip{};
    Vector3 previousTip{};
    if (!m_playerAnimationMesh->GetSwordWorldSweep(base, tip, previousTip))
        return;
    const Vector3 blade = tip - base;
    const float bladeLength = blade.Length();
    if (bladeLength < 0.0001f)
        return;
    // 太さは刃の長さに対する割合にする。剣のモデルを差し替えて大きさが変わっても、見え方が変わらないようにするため
    const float halfWidth = bladeLength * m_counterSwordGlowWidth;
    const Color cue(m_justDodgeCueColor[0], m_justDodgeCueColor[1], m_justDodgeCueColor[2], 1.0f);
    // 光り続けているだけだと飾りに見えるので、わずかに脈打たせて「今だけ」の状態だと分かるようにする
    const float pulse = 0.85f + 0.15f * std::sin(m_counterSwordGlowPhase * 14.0f);
    const float alpha = m_counterSwordGlow * m_counterSwordGlowStrength * pulse;
    const Vector3 axis = blade / bladeLength;

    m_counterSwordGlowBatch.Begin(m_camera.GetViewMatrix());
    // 刃を包むぼんやりした光。柄の側と剣先の外まで少しはみ出させ、刃の形が光の中に浮かぶようにする
    // 加算だけだと明るい床の上では白く飛んで色が残らないため、半分ほどは半透明で青を乗せる
    m_counterSwordGlowBatch.Stretched(
        base - axis * (bladeLength * 0.08f), tip + axis * (bladeLength * 0.15f), halfWidth,
        Fx::WithAlpha(cue, alpha * 0.60f), { Fx::Glow, 0.35f, 0.0f, 1.0f });
    // 刃に沿った細い芯。白へ寄せて、光っているのが刃だと分かるようにする
    m_counterSwordGlowBatch.Stretched(
        base, tip, halfWidth * 0.35f,
        Fx::WithAlpha(cue, alpha * 0.90f), { Fx::Streak, 1.0f, 0.6f, 1.0f });
    // 剣先のきらめき。ゆっくり回し、止まっていても光っていると分かるようにする
    m_counterSwordGlowBatch.Sprite(
        tip, halfWidth * 1.4f, m_counterSwordGlowPhase * 1.5f,
        Fx::WithAlpha(cue, alpha * 0.70f), { Fx::Glint, 1.0f, 0.8f, 1.0f });
    // 体より奥にある光は隠す。体の向こうで剣が光って見えると、どこが光っているのか分からなくなる
    m_counterSwordGlowBatch.Flush(true, false);
}

//----------------------------------------------------------------------------
//! 再生中の技のクリップの時刻に合わせて、剣の軌跡とタイムラインのイベントを起こす
//----------------------------------------------------------------------------
void GameScene::UpdateAttackTimelineEvents()
{
    if (!m_playerAnimationMesh)
        return;
    const float clipTime = m_playerAnimator.GetPlayingAttackClipSeconds();
    // 技が終わったか回避で取り消されて、技のクリップの再生が止まったら追うのをやめる
    // 戦闘側の攻撃中かどうかでは判断しない。技を始めたフレームでは戦闘側の更新がまだ後にあり、そこで追うのをやめると、その技の間ずっと軌跡もイベントも出なくなる
    if (clipTime < 0.0f)
    {
        m_attackTimelineActive = false;
        return;
    }
    if (!m_attackTimelineActive)
        return;
    const Combat::PlayerComboStep& step = Combat::EditablePlayerAttack(m_playingAttackSlot);

    // 前のフレームから今のフレームまでに通り過ぎたイベントを起こす
    // ヒットストップ中はクリップが止まるので、同じイベントが2回起きることはない
    if (clipTime > m_lastAttackEventClipTime)
    {
        for (const Combat::TimelineEvent& event : step.events)
            if (event.time > m_lastAttackEventClipTime && event.time <= clipTime)
                FireTimelineEvent(event);
        m_lastAttackEventClipTime = clipTime;
    }

    // 剣の軌跡。渡すのは武器ボーンから求めた刃のワールド座標だけなので、
    // 剣やプレイヤーのモデルを差し替えても、この処理は変更しなくてよい
    Vector3 trailBase{};
    Vector3 trailTip{};
    Vector3 trailPreviousTip{};
    if (clipTime >= step.TrailStart() && clipTime <= step.TrailEnd() &&
        m_playerAnimationMesh->GetSwordWorldSweep(trailBase, trailTip, trailPreviousTip))
    {
        m_playerWeaponTrail.Push(trailBase, trailTip);
    }
}

//----------------------------------------------------------------------------
//! タイムラインのイベント (効果音・カメラの揺れ・火花) を起こす
//----------------------------------------------------------------------------
void GameScene::FireTimelineEvent(const Combat::TimelineEvent& event)
{
    switch (event.type)
    {
    case Combat::TimelineEventType::Sound:
        switch (event.sound)
        {
        case Combat::TimelineSound::Whoosh:       SoundManager::PlayDodge(); break;
        case Combat::TimelineSound::SwordHit:     SoundManager::PlaySwordSwing(); break;
        case Combat::TimelineSound::DragonAttack: SoundManager::PlayDragonAttack(); break;
        case Combat::TimelineSound::Roar:         SoundManager::PlayEnemyRoar(); break;
        default: break;
        }
        break;
    case Combat::TimelineEventType::CameraShake:
        if (m_timelineEditor.IsOpen())
        {
            // エディターではカメラを直接置いているので、揺れはエディターのカメラで作る
            m_timelineShakeStrength = event.strength;
            m_timelineShakeDuration = event.duration;
            m_timelineShakeTime = event.duration;
        }
        else
            m_camera.TriggerShake(event.strength, event.duration);
        break;
    case Combat::TimelineEventType::Sparks:
    {
        Vector3 base{};
        Vector3 tip{};
        Vector3 previousTip{};
        if (m_playerAnimationMesh && m_playerAnimationMesh->GetSwordWorldSweep(base, tip, previousTip))
        {
            // 刃の進む向きへ飛ばす。止まっていれば刃の向き
            Vector3 direction = tip - previousTip;
            if (direction.LengthSquared() < 0.0001f)
                direction = tip - base;
            m_hitEffect.Spawn(tip, direction, event.count, event.strength);
        }
        break;
    }
    default:
        break;
    }
}

//----------------------------------------------------------------------------
//! 技のクリップのファイルを読み込み直し、その技で再生するクリップを差し替える
//----------------------------------------------------------------------------
bool GameScene::ReloadAttackClip(Combat::PlayerAttackSlot slot)
{
    const std::string& file = Combat::EditablePlayerAttack(slot).clipFile;
    std::error_code error;
    if (!std::filesystem::exists(AttackTimelineFile::PathFromUtf8(file), error))
        return false;
    // 名前は読み込むたびに変える。同じ名前で読み直すと、再生中の技が古いクリップを指したまま名前の対応だけが切り替わる
    // 古いクリップは CAnimationData に保持され続けるため、指したままでも壊れはしない
    static int reloadCount = 0;
    const std::string name = std::string("timeline_") + Combat::PlayerAttackSlotKey(slot) +
        "_" + std::to_string(++reloadCount);
    if (!m_playerAnimationData.LoadAnimation(file, name))
        return false;
    aiAnimation* animation = m_playerAnimationData.GetAnimation(name.c_str(), 0);
    if (animation == nullptr)
        return false;
    m_playerAnimator.SetAttackAnimation(slot, animation);
    m_timelineAnalysisRevision = -1;
    return true;
}

//----------------------------------------------------------------------------
//! 攻撃のタイムラインエディターを開き、ゲームを止めてプレビューの準備をする
//----------------------------------------------------------------------------
void GameScene::OpenTimelineEditor()
{
    // 敵の登場演出の途中なら、演出を最後まで飛ばす
    // エディターの間は演出が進まないので、飛ばさないと敵が空中で止まったままになり、
    // 「敵の前に立つ」や「敵に当たる」の計算も空中の敵で行われてしまう
    if (m_enemyIntroActive && !m_enemies.empty())
    {
        m_enemyRoarPlayed = true;          // 飛ばすときは咆哮を鳴らさない
        m_enemyIntroTime = 1000.0f;        // 演出の終わり (戦闘開始) を過ぎた時刻にして、終わりの処理だけを通す
        UpdateEnemyIntro(0.0f);
    }
    // 攻撃の途中で開いても、閉じたときに続きから再生されないよう、技は取り消しておく
    m_combat.CancelPlayerAttack();
    m_attackTimelineActive = false;
    m_playerWeaponTrail.Clear();
    // 飛んでいる火球はエディター中は止まって空中に残り、技の姿勢を隠すので消しておく
    m_enemyFireball.Clear();
    ClearEnemyMotionEffects();
    m_timelineSavedPlayerSrt = m_player->getSRT();
    m_timelineSavedGroundOffsetY = m_playerGroundOffsetY;
    // カメラはプレイヤーの斜め前から見る(剣の振りと体の両方が見える向き)
    // カメラの向きcのとき、カメラはプレイヤーから(sin c, -cos c)の方向に置かれる
    // 正面は(-sin y, -cos y)なので、c = -y がちょうど正面。そこから横へ約60度回す
    m_timelineCameraYaw = -TimelinePreviewBaseSrt().rot.y + PI * 0.35f;
    m_timelineCameraPitch = 0.22f;
    m_timelineCameraDistance = 75.0f;
    m_timelineShakeTime = 0.0f;
    m_timelineAnalysisRevision = -1;
    m_timelineEditor.Open();
    m_timelineEditorWasOpen = true;
}

//----------------------------------------------------------------------------
//! 攻撃のタイムラインエディターを閉じ、開く前のプレイヤーの位置とカメラへ戻す
//----------------------------------------------------------------------------
void GameScene::CloseTimelineEditor()
{
    m_timelineEditor.Close();
    m_timelineEditorWasOpen = false;
    // プレビューで踏み込ませた位置から、開いたときの位置へ戻す
    m_player->setSRT(m_timelineSavedPlayerSrt);
    m_playerGroundOffsetY = m_timelineSavedGroundOffsetY;
    m_player->setVisualGroundOffsetY(m_playerGroundOffsetY);
    m_playerWeaponTrail.Clear();
    // 戦闘カメラは、閉じた後の最初の更新で追従点を取り直す
    m_camera.Reset(m_player->getSRT().pos, m_player->getSRT().rot.y);
    // 変更はゲームの攻撃にすぐ反映されるが、保存しないと次に起動したときには消えるため、保存を忘れないよう知らせる
    m_timelineUnsavedNoticeTime = m_timelineEditor.IsDirty() ? 6.0f : 0.0f;
}

//----------------------------------------------------------------------------
//! プレイヤーを、技のクリップの指定した時刻の姿勢と位置にする
//----------------------------------------------------------------------------
void GameScene::PoseTimelinePreview(Combat::PlayerAttackSlot slot, float clipSeconds)
{
    const Combat::PlayerComboStep& step = Combat::EditablePlayerAttack(slot);
    aiAnimation* clip = m_playerAnimator.GetAttackAnimation(slot);
    if (clip == nullptr || !m_playerAnimationMesh)
        return;
    m_playerAnimator.PoseAttackClip(*m_playerAnimationMesh, m_playerBoneComb, clip, clipSeconds, step.clipStart);

    // 踏み込み: 技の使い始めから今までに、クリップの腰が進んだ分だけ前へ出す(ゲームと同じ計算)
    SRT srt = TimelinePreviewBaseSrt();
    float right = 0.0f;
    float forward = 0.0f;
    if (m_timelineEditor.ShowRootMotion() &&
        m_playerAnimator.SampleRootMotion(*m_playerAnimationMesh, clip,
            step.clipStart, std::max(clipSeconds, step.clipStart), step.rootMotionScale, right, forward))
    {
        const float yaw = srt.rot.y;
        const float forwardX = -std::sinf(yaw);
        const float forwardZ = -std::cosf(yaw);
        const float rightX = forwardZ;
        const float rightZ = -forwardX;
        srt.pos.x += forwardX * forward + rightX * right;
        srt.pos.z += forwardZ * forward + rightZ * right;
    }
    m_player->setSRT(srt);

    // 接地: ゲームと同じく、足の骨の一番低い点を地面へ合わせる
    // 地面を離れる技(ダッシュ攻撃)は、立ち姿より下へは下げない(跳んでいる高さが見える)
    float lowestFootY = 0.0f;
    bool haveFootBones = false;
    const std::string* footBones[] = {
        &m_leftLegChain.foot, &m_leftLegChain.toe,
        &m_rightLegChain.foot, &m_rightLegChain.toe };
    for (const std::string* bone : footBones)
    {
        Vector3 position{};
        if (bone->empty() || !m_playerAnimationMesh->GetBoneModelPosition(*bone, position))
            continue;
        if (!haveFootBones || position.y < lowestFootY)
            lowestFootY = position.y;
        haveFootBones = true;
    }
    if (haveFootBones && m_playerSoleOffsetReady)
    {
        const float grounded = m_playerGroundY - (lowestFootY + m_playerSoleOffsetY) * srt.scale.y;
        const float offset = slot == Combat::PlayerAttackSlot::Dash
            ? std::max(grounded, m_playerStandingGroundOffsetY)
            : grounded;
        m_player->setVisualGroundOffsetY(offset);
    }
    m_playerAnimationMesh->UpdateSwordWorldTransform(m_player->getRenderSRT().GetMatrix());
}

//----------------------------------------------------------------------------
//! プレビューで技を始める位置と向きを、コンボの前の段の踏み込みまで含めて返す
//----------------------------------------------------------------------------
SRT GameScene::TimelinePreviewBaseSrt() const
{
    SRT srt = TimelinePreviewStartSrt();
    // コンボを通して再生しているときは、前の段で踏み込んだ分だけ前から始める
    // (ゲームでも、次の段は前の段が止まった位置から始まる)
    if (!m_timelineEditor.ShowRootMotion() || !m_playerAnimationMesh)
        return srt;
    for (const Combat::PlayerAttackSlot slot : m_timelineEditor.GetChainHistory())
    {
        const Combat::PlayerComboStep& step = Combat::EditablePlayerAttack(slot);
        aiAnimation* clip = m_playerAnimator.GetAttackAnimation(slot);
        float right = 0.0f;
        float forward = 0.0f;
        const float linkTime = std::min(step.ComboLinkClipTime(), step.clipEnd);
        if (!m_playerAnimator.SampleRootMotion(*m_playerAnimationMesh, clip,
            step.clipStart, linkTime, step.rootMotionScale, right, forward))
            continue;
        const float forwardX = -std::sinf(srt.rot.y);
        const float forwardZ = -std::cosf(srt.rot.y);
        srt.pos.x += forwardX * forward + forwardZ * right;
        srt.pos.z += forwardZ * forward - forwardX * right;
    }
    return srt;
}

//----------------------------------------------------------------------------
//! プレビューでコンボの最初の段を始める位置と向きを返す
//----------------------------------------------------------------------------
SRT GameScene::TimelinePreviewStartSrt() const
{
    SRT srt = m_timelineSavedPlayerSrt;
    if (!m_timelineEditor.StandInFrontOfEnemy() || m_enemies.empty() || m_combat.IsEnemyDefeated())
        return srt;

    // 敵の体(当たり判定の箱)の表面から、間合いの距離だけ離れた位置に立つ
    // 立つ方向は、エディターを開いたときにプレイヤーがいた方向(敵から見て)
    const auto enemyObb = GM31::GE::Collision::BuildWorldOBBFromLocalAABB(
        m_localEnemyMeshBounds, m_enemies.front()->getRenderSRT());
    const Vector3 enemyCenter = enemyObb.worldcenter;
    Vector3 direction = srt.pos - enemyCenter;
    direction.y = 0.0f;
    if (direction.LengthSquared() < 0.0001f)
        direction = Vector3(0.0f, 0.0f, 1.0f);
    direction.Normalize();
    // 箱の表面までの水平な距離(箱の中なら0)
    const auto distanceToBody = [&enemyObb](const Vector3& point) {
        const Vector3 offset(point.x - enemyObb.worldcenter.x, 0.0f, point.z - enemyObb.worldcenter.z);
        const Vector3 axes[3] = { enemyObb.axisX, enemyObb.axisY, enemyObb.axisZ };
        const float halves[3] = { enemyObb.lengthx * 0.5f, enemyObb.lengthy * 0.5f, enemyObb.lengthz * 0.5f };
        Vector3 closest = enemyObb.worldcenter;
        for (int i = 0; i < 3; ++i)
        {
            const float projected = std::clamp(offset.Dot(axes[i]), -halves[i], halves[i]);
            closest += axes[i] * projected;
        }
        const Vector3 gap(point.x - closest.x, 0.0f, point.z - closest.z);
        return gap.Length();
    };
    // 表面までの距離が間合いになる位置を、中心からの距離で二分探索する
    float nearDistance = 0.0f;
    float farDistance = 600.0f;
    for (int i = 0; i < 40; ++i)
    {
        const float middle = (nearDistance + farDistance) * 0.5f;
        if (distanceToBody(enemyCenter + direction * middle) < m_timelineEditor.EnemyGap())
            nearDistance = middle;
        else
            farDistance = middle;
    }
    srt.pos.x = enemyCenter.x + direction.x * farDistance;
    srt.pos.z = enemyCenter.z + direction.z * farDistance;
    // 敵の方を向く(正面は(-sin, -cos))
    srt.rot.y = std::atan2(direction.x, direction.z);
    return srt;
}

//----------------------------------------------------------------------------
//! 選んでいる技のクリップ全体で剣の通り道・速さ・敵に当たる区間を求め直す
//----------------------------------------------------------------------------
void GameScene::RecomputeTimelineAnalysis()
{
    const Combat::PlayerAttackSlot slot = m_timelineEditor.GetSlot();
    const Combat::PlayerComboStep& step = Combat::EditablePlayerAttack(slot);
    aiAnimation* clip = m_playerAnimator.GetAttackAnimation(slot);
    m_timelineAnalysis = {};
    m_timelineAnalysis.slot = slot;
    m_timelineAnalysis.clipFile = step.clipFile;
    m_timelinePathTips.clear();
    m_timelinePathBases.clear();
    m_timelinePathTimes.clear();
    m_timelineAnalysisSlot = slot;
    m_timelineAnalysisRevision = m_timelineEditor.GetAnalysisRevision();
    const float length = CCharacterAnimator::ClipSeconds(clip);
    if (clip == nullptr || length <= 0.0f)
        return;
    m_timelineAnalysis.clipLoaded = true;
    m_timelineAnalysis.clipLength = length;
    m_timelineAnalysis.hasEnemy = !m_enemies.empty() && !m_combat.IsEnemyDefeated();
    const auto enemyObb = m_timelineAnalysis.hasEnemy
        ? GM31::GE::Collision::BuildWorldOBBFromLocalAABB(m_localEnemyMeshBounds, m_enemies.front()->getRenderSRT())
        : GM31::GE::Collision::BoundingBoxOBB{};
    // ゲームと同じく、敵の部位ごとの形で当たりを見る(エディターを開いている間、敵の姿勢は動かない)
    const Combat::HitShapeList enemyHurtShapes = m_timelineAnalysis.hasEnemy
        ? BuildEnemyHurtShapes()
        : Combat::HitShapeList{};

    // クリップ全体を、ゲームの2フレーム(再生速度込み)ごとに区切って姿勢を作る
    // ゲームで実際に剣が通る位置と同じになるよう、プレビューと同じ処理(PoseTimelinePreview)を使う
    // 1フレームごとにすると、Debug ビルドで弱1 (1.37秒) に64ミリ秒かかり、技を切り替えるたびに画面が止まる
    // 敵に当たるかは前の区切りの剣先からの掃過でも見ているので、2フレームごとでも当たりを見落とさない
    const float sampleStep = std::max(step.playbackRate / 30.0f, 0.008f);
    const int sampleCount = std::min(600, static_cast<int>(std::ceil(length / sampleStep)) + 1);
    bool previousValid = false;
    Vector3 previousTip{};
    bool inHit = false;
    float hitFrom = 0.0f;
    for (int i = 0; i < sampleCount; ++i)
    {
        const float t = std::min(static_cast<float>(i) * sampleStep, length);
        PoseTimelinePreview(slot, t);
        Vector3 base{};
        Vector3 tip{};
        Vector3 unusedPrevious{};
        if (!m_playerAnimationMesh->GetSwordWorldSweep(base, tip, unusedPrevious))
            continue;
        m_timelinePathTimes.push_back(t);
        m_timelinePathTips.push_back(tip);
        m_timelinePathBases.push_back(base);
        // 剣先の速さ(ゲーム内の単位/ゲームの秒)。クリップの秒を再生速度でゲームの秒へ直す
        const float speed = previousValid
            ? (tip - previousTip).Length() / (sampleStep / step.playbackRate)
            : 0.0f;
        m_timelineAnalysis.sampleTimes.push_back(t);
        m_timelineAnalysis.tipSpeeds.push_back(speed);
        // 敵に当たるか(ゲームと同じ判定。前のフレームの剣先から今の剣先までの掃過も含む)
        if (m_timelineAnalysis.hasEnemy)
        {
            const auto playerObb = GM31::GE::Collision::BuildWorldOBBFromLocalAABB(
                m_localPlayerMeshBounds, m_player->getRenderSRT());
            const bool hit = OneVsOneCombat::EvaluateSwordCollisionPreview(
                base, tip, previousValid ? previousTip : tip, playerObb, enemyObb, &enemyHurtShapes).narrowPhaseHit;
            if (hit && !inHit)
            {
                inHit = true;
                hitFrom = t;
            }
            else if (!hit && inHit)
            {
                inHit = false;
                m_timelineAnalysis.enemyHitRanges.emplace_back(hitFrom, t);
            }
        }
        previousTip = tip;
        previousValid = true;
    }
    if (inHit)
        m_timelineAnalysis.enemyHitRanges.emplace_back(hitFrom, length);
}

//----------------------------------------------------------------------------
//! タイムラインエディターを開いている間のプレビューの姿勢・軌跡・カメラを更新する
//----------------------------------------------------------------------------
void GameScene::UpdateTimelineEditor(float deltaSeconds)
{
    m_timelineEditor.Update(deltaSeconds);

    // 技・クリップ・踏み込みなど、剣の通り道が変わる値を触ったら解析をやり直す
    // 帯をドラッグしている途中は重いので待つ(離したときにやり直す)
    if ((m_timelineAnalysisRevision != m_timelineEditor.GetAnalysisRevision() ||
         m_timelineAnalysisSlot != m_timelineEditor.GetSlot()) &&
        !m_timelineEditor.IsDragging())
    {
        RecomputeTimelineAnalysis();
    }

    PoseTimelinePreview(m_timelineEditor.GetSlot(), m_timelineEditor.GetTime());

    // いまの剣が敵に当たっているか(ゲームと同じ判定)。前のフレームの剣先からの掃過も含む
    m_timelineBladeHitsEnemy = false;
    Vector3 base{};
    Vector3 tip{};
    Vector3 previousTip{};
    if (!m_enemies.empty() && !m_combat.IsEnemyDefeated() &&
        m_playerAnimationMesh->GetSwordWorldSweep(base, tip, previousTip))
    {
        const auto playerObb = GM31::GE::Collision::BuildWorldOBBFromLocalAABB(
            m_localPlayerMeshBounds, m_player->getRenderSRT());
        const auto enemyObb = GM31::GE::Collision::BuildWorldOBBFromLocalAABB(
            m_localEnemyMeshBounds, m_enemies.front()->getRenderSRT());
        const Combat::HitShapeList enemyHurtShapes = BuildEnemyHurtShapes();
        m_timelineBladeHitsEnemy = OneVsOneCombat::EvaluateSwordCollisionPreview(
            base, tip, previousTip, playerObb, enemyObb, &enemyHurtShapes).narrowPhaseHit;
    }

    // 再生中は、ゲームと同じく軌跡の区間で剣の軌跡を出す
    const Combat::PlayerComboStep& step = Combat::EditablePlayerAttack(m_timelineEditor.GetSlot());
    const float t = m_timelineEditor.GetTime();
    if (m_timelineEditor.IsPlaying() && t >= step.TrailStart() && t <= step.TrailEnd() &&
        m_playerAnimationMesh->GetSwordWorldSweep(base, tip, previousTip))
        m_playerWeaponTrail.Push(base, tip);
    else if (!m_timelineEditor.IsPlaying())
        m_playerWeaponTrail.Clear();
    // 軌跡と火花の消え方も、プレビューの速さ(スロー)に合わせる
    const float effectDelta = m_timelineEditor.IsPlaying()
        ? deltaSeconds * m_timelineEditor.GetPlaybackSpeed()
        : deltaSeconds;
    m_playerWeaponTrail.Update(effectDelta);
    m_hitEffect.Update(effectDelta);

    //---- エディターのカメラは、右ドラッグで回り込み、ホイールで寄る・離れる ----
    ImGuiIO& io = ImGui::GetIO();
    if (!io.WantCaptureMouse)
    {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Right))
        {
            m_timelineCameraYaw -= io.MouseDelta.x * 0.008f;
            m_timelineCameraPitch = std::clamp(m_timelineCameraPitch + io.MouseDelta.y * 0.006f, -0.35f, 1.30f);
        }
        if (io.MouseWheel != 0.0f)
            m_timelineCameraDistance = std::clamp(
                m_timelineCameraDistance * (io.MouseWheel > 0.0f ? 0.88f : 1.14f), 25.0f, 260.0f);
    }
    // 注視点は足元より下にする。画面の下側はタイムラインのウィンドウで隠れるので、
    // キャラクターが画面の上半分に収まるようにするため
    // 注視点は技を始める位置に固定し、踏み込みで動くキャラクターを追わない
    // (床のマス目に対してどれだけ前へ出たかが見えるように)
    // コンボを通して再生しているときも、最初の段を始めた位置に固定する(段ごとにカメラが飛ばないように)
    const Vector3 anchor = TimelinePreviewStartSrt().pos;
    Vector3 lookAt = anchor + Vector3(0.0f, -8.0f, 0.0f);
    const float horizontal = std::cos(m_timelineCameraPitch) * m_timelineCameraDistance;
    Vector3 cameraPosition = lookAt + Vector3(
        std::sinf(m_timelineCameraYaw) * horizontal,
        std::sin(m_timelineCameraPitch) * m_timelineCameraDistance,
        -std::cosf(m_timelineCameraYaw) * horizontal);
    if (m_timelineShakeTime > 0.0f)
    {
        m_timelineShakeTime = std::max(0.0f, m_timelineShakeTime - effectDelta);
        const float fade = m_timelineShakeTime / std::max(m_timelineShakeDuration, 0.001f);
        const float phase = m_timelineShakeTime * 70.0f;
        const Vector3 shake(std::sin(phase * 1.3f), std::sin(phase * 1.7f + 1.0f), std::sin(phase * 1.1f + 2.0f));
        cameraPosition += shake * (m_timelineShakeStrength * fade);
        lookAt += shake * (m_timelineShakeStrength * fade * 0.5f);
    }
    m_camera.SetCinematicView(cameraPosition, lookAt);
}

//----------------------------------------------------------------------------
//! エディターを開いている間の3D表示 (剣先の通り道・剣の箱) を描く
//----------------------------------------------------------------------------
void GameScene::DrawTimelineEditor3D()
{
    if (!m_timelineEditor.IsOpen())
        return;
    const Combat::PlayerComboStep& step = Combat::EditablePlayerAttack(m_timelineEditor.GetSlot());
    const float t = m_timelineEditor.GetTime();

    // 体や敵に隠れても見えるよう、深度を見ずに上から描く
    Renderer::SetDepthEnable(false);
    // 剣先の通り道。予兆(青)・判定(赤)・硬直(灰)で色を分け、使わない範囲は薄くする
    // エディターのタイムラインの帯と同じ色にそろえている
    if (m_timelineEditor.ShowSwordPath() && m_timelinePathTips.size() >= 2 &&
        m_timelineAnalysisSlot == m_timelineEditor.GetSlot())
    {
        const auto colorAt = [&step](float time) {
            if (time < step.clipStart || time > step.clipEnd) return Color(0.6f, 0.6f, 0.65f, 0.25f);
            if (time < step.hitStart) return Color(0.30f, 0.55f, 1.0f, 0.9f);
            if (time <= step.hitEnd) return Color(1.0f, 0.25f, 0.18f, 1.0f);
            return Color(0.55f, 0.57f, 0.62f, 0.8f);
        };
        SetLineWidth(0.0035f);
        for (std::size_t i = 1; i < m_timelinePathTips.size(); ++i)
        {
            const Vector3 direction = m_timelinePathTips[i] - m_timelinePathTips[i - 1];
            const float length = direction.Length();
            if (length > 0.0001f)
                LineDrawerDraw(length, m_timelinePathTips[i - 1], direction, colorAt(m_timelinePathTimes[i]));
        }
        // 軌跡を判定と別の区間にしているときは、軌跡が出る所を金色の扇で見せる
        // (軌跡は刃の35%の位置から剣先まで張られる。WeaponTrail と同じ)
        SetLineWidth(0.0018f);
        if (step.trailStart >= 0.0f || step.trailEnd >= 0.0f)
        {
            for (std::size_t i = 0; i < m_timelinePathTips.size(); i += 2)
            {
                const float time = m_timelinePathTimes[i];
                if (time < step.TrailStart() || time > step.TrailEnd())
                    continue;
                const Vector3 ribbonBase = m_timelinePathBases[i] + (m_timelinePathTips[i] - m_timelinePathBases[i]) * 0.35f;
                const Vector3 direction = m_timelinePathTips[i] - ribbonBase;
                const float length = direction.Length();
                if (length > 0.0001f)
                    LineDrawerDraw(length, ribbonBase, direction, Color(1.0f, 0.80f, 0.30f, 0.45f));
            }
        }
        // 判定の区間は、刃が通る面(根元から剣先)を扇のように描き、当たる範囲の広さを見せる
        for (std::size_t i = 0; i < m_timelinePathTips.size(); i += 2)
        {
            const float time = m_timelinePathTimes[i];
            if (time < step.hitStart || time > step.hitEnd)
                continue;
            const Vector3 direction = m_timelinePathTips[i] - m_timelinePathBases[i];
            const float length = direction.Length();
            if (length > 0.0001f)
                LineDrawerDraw(length, m_timelinePathBases[i], direction, Color(1.0f, 0.35f, 0.25f, 0.45f));
        }

        // 指定した時刻にいちばん近い区切りの添字を探し、その区切りの剣の根元と剣先を読み出す
        const auto nearestSample = [this](float time) {
            std::size_t best = 0;
            for (std::size_t i = 1; i < m_timelinePathTimes.size(); ++i)
                if (std::fabs(m_timelinePathTimes[i] - time) < std::fabs(m_timelinePathTimes[best] - time))
                    best = i;
            return best;
        };
        // 判定の始まりと終わりの刃を白く太く描く。帯の端をドラッグすると、刃がどこで当たり始めて
        // どこで当たり終わるかが3Dで分かる
        SetLineWidth(0.0045f);
        for (const float boundary : { step.hitStart, step.hitEnd })
        {
            const std::size_t i = nearestSample(boundary);
            const Vector3 direction = m_timelinePathTips[i] - m_timelinePathBases[i];
            const float length = direction.Length();
            if (length > 0.0001f)
                LineDrawerDraw(length, m_timelinePathBases[i], direction, Color(1.0f, 1.0f, 1.0f, 0.95f));
        }
        // イベントを置いた瞬間の剣先に、イベントの色で小さな十字を出す(火花がどこから出るかなど)
        SetLineWidth(0.004f);
        for (const Combat::TimelineEvent& event : step.events)
        {
            const Vector3 point = m_timelinePathTips[nearestSample(event.time)];
            const Color color = event.type == Combat::TimelineEventType::Sound ? Color(0.75f, 0.5f, 1.0f, 1.0f)
                : event.type == Combat::TimelineEventType::CameraShake ? Color(1.0f, 0.6f, 0.25f, 1.0f)
                : Color(1.0f, 0.9f, 0.3f, 1.0f);
            const float size = 1.6f;
            LineDrawerDraw(size * 2.0f, point - Vector3(size, 0.0f, 0.0f), Vector3(1.0f, 0.0f, 0.0f), color);
            LineDrawerDraw(size * 2.0f, point - Vector3(0.0f, size, 0.0f), Vector3(0.0f, 1.0f, 0.0f), color);
            LineDrawerDraw(size * 2.0f, point - Vector3(0.0f, 0.0f, size), Vector3(0.0f, 0.0f, 1.0f), color);
        }
    }

    // いまの剣の箱。判定の区間の中だけ出す(ゲームで判定が出ているときと同じ)
    // 敵に当たっていれば緑、当たっていなければ赤。区間の外は、選んだときだけ灰色で出す
    Vector3 base{};
    Vector3 tip{};
    Vector3 previousTip{};
    const bool inHitWindow = t >= step.hitStart && t <= step.hitEnd;
    if ((inHitWindow || m_timelineEditor.ShowHitboxOutsideWindow()) &&
        m_playerAnimationMesh->GetSwordWorldSweep(base, tip, previousTip))
    {
        const auto playerObb = GM31::GE::Collision::BuildWorldOBBFromLocalAABB(
            m_localPlayerMeshBounds, m_player->getRenderSRT());
        const auto preview = OneVsOneCombat::EvaluateSwordCollisionPreview(
            base, tip, previousTip, playerObb, playerObb);
        const Color color = !inHitWindow ? Color(0.6f, 0.6f, 0.65f, 0.8f)
            : m_timelineBladeHitsEnemy ? Color(0.25f, 1.0f, 0.35f, 1.0f)
            : Color(1.0f, 0.25f, 0.15f, 1.0f);
        DrawBoxEdges(GetObbCorners(preview.bladeObb), color);
    }
    Renderer::SetDepthEnable(true);
}

//----------------------------------------------------------------------------
//! 攻撃の段の出だしに、プレイヤーを入力方向かロックオン中の敵へ向ける
//----------------------------------------------------------------------------
void GameScene::AimPlayerAttack()
{
    if (!m_player)
        return;
    const bool lockedOn = m_lockOnTarget && !m_enemies.empty() && !m_combat.IsEnemyDefeated();
    const Vector3 targetPosition = lockedOn ? m_enemies.front()->getSRT().pos : Vector3(0.0f, 0.0f, 0.0f);
    m_player->aimAttack(m_camera.GetYaw(), lockedOn, targetPosition);
}

//----------------------------------------------------------------------------
//! 技の間、地面に着いている足が滑らないようにキャラクターの位置をずらす
//! @detail 低い方の足 (つま先) が前のフレームから動いた分だけ、キャラクターの位置を逆へずらします。
//!         地面に着いている足は、ワールドでは同じ場所に止まって見えます。
//!         腰の移動を踏み込みとして足す (rootMotionScale) のではなく足を基準にする理由は、
//!         騎士の combo_attack が腰ごと向きを変えながら踏みかえ、クリップ自体も軸足を少し引きずっているためです。
//!         腰の移動を足しても弱3の出だしで身長の1割ほど滑りますが、足を基準にすれば引きずりも消えます
//!         (クリップの足が本当に止まっているときは、ずらす量は腰の移動と同じになります)。
//----------------------------------------------------------------------------
void GameScene::UpdatePlantedFootAnchor()
{
    if (!m_player || !m_playerAnimationMesh || m_player->isKnockedBack() || m_player->isDodging() ||
        !m_playerAnimator.AttackAnchorsPlantedFoot() ||
        m_leftLegChain.toe.empty() || m_rightLegChain.toe.empty())
    {
        m_anchorFoot = -1;
        return;
    }
    Vector3 toes[2]{};
    if (!m_playerAnimationMesh->GetBoneModelPosition(m_leftLegChain.toe, toes[0]) ||
        !m_playerAnimationMesh->GetBoneModelPosition(m_rightLegChain.toe, toes[1]))
    {
        m_anchorFoot = -1;
        return;
    }
    // モデルの空間の差をワールドの向きと大きさへ直す (位置は使わない)
    const Matrix4x4 world = m_player->getRenderSRT().GetMatrix();
    const auto toWorld = [&world](const Vector3& modelVector) {
        return Vector3::TransformNormal(modelVector, world);
    };
    // 基準の足は低い方。ただし両足とも着いているときに毎フレーム入れ替わらないよう、
    // 今の足より少し低い (ワールドで 0.05 以上。身長は約 18) ときだけ替える
    // 差を大きく (0.2) すると、踏み出しかけて少し浮いた足を基準にし続け、着いている方の足が滑る (弱2から弱3)
    constexpr float SWITCH_HEIGHT = 0.05f;
    const float heightDifference = toWorld(toes[1] - toes[0]).y;    // 右 - 左
    int foot = m_anchorFoot;
    if (foot < 0)
        foot = heightDifference < 0.0f ? 1 : 0;
    else if (foot == 0 && heightDifference < -SWITCH_HEIGHT)
        foot = 1;
    else if (foot == 1 && heightDifference > SWITCH_HEIGHT)
        foot = 0;

    // 基準の足を替えたフレームも、替えた後の足の前のフレームからの動きで補う。
    // 補わないと、そのフレームだけクリップの腰の動きがそのまま足の滑りになり、
    // 弱3の終わりに足を踏みかえるたびに両足が約0.4 (身長は約18) 跳んだ
    if (m_anchorFoot >= 0)
    {
        Vector3 shift = toWorld(m_anchorToesModel[foot] - toes[foot]);
        shift.y = 0.0f;
        m_player->applyRootMotion(shift);
    }
    m_anchorFoot = foot;
    m_anchorToesModel[0] = toes[0];
    m_anchorToesModel[1] = toes[1];
}

//----------------------------------------------------------------------------
//! 接地している足のつま先をワールドへ固定し、脚を IK で合わせる
//----------------------------------------------------------------------------
void GameScene::UpdateFootLock(float deltaSeconds)
{
    if (!m_playerAnimationMesh || !m_player)
        return;
    if (!m_legChainsResolved)
    {
        // 足の固定は既定で切ってあり、dev_settings.ini の foot_lock=1 で有効になる
        // 固定を掛けると、IK でつま先を固定位置へ動かすため、足首が1フレームで0.17モデル単位動く (実測)
        // 前後のフレームでは0.003〜0.02しか動かないため、毎歩そこで足が飛んだように見える
        // 目標が脚の届く範囲の外にあるため、IK が解ききれずに足の高さまで変わる
        // 切ると、つま先はモーションのとおりに動く。足が少し滑るほうが、モーションを壊すより見た目がよいという判断である
        // 元のクリップの歩幅に合う移動速度にできた場合は、有効にして見比べる
        m_footLockEnabled = GetDevSetting("foot_lock", "0") != "0";
        // 骨の名前から左右の脚を1度だけ探す。モデルを差し替えても名前から拾えるようにしている
        FootLock::LegBoneNames left{};
        FootLock::LegBoneNames right{};
        const std::vector<std::string> boneNames = m_playerAnimationMesh->GetBoneNames();
        FootLock::FindLegBones(boneNames, left, right);
        // 名前に left / right が入っていないリグ (騎士の thighl / calfr など) は、モデルの骨の表から骨の名前を選ぶ
        // 接地(足の骨の一番低い点を地面に合わせる)もこの骨を使うので、見つからないと足が浮く
        {
            const CharacterModelProfile& profile = GetPlayerModelProfile();
            const auto fromProfile = [&](CanonicalJoint joint) -> std::string {
                for (const std::string& alias : profile.canonicalAliases[static_cast<size_t>(joint)])
                    if (std::find(boneNames.begin(), boneNames.end(), alias) != boneNames.end())
                        return alias;
                return {};
            };
            if (!left.IsValid())
                left = { fromProfile(CanonicalJoint::LeftUpperLeg), fromProfile(CanonicalJoint::LeftLowerLeg),
                    fromProfile(CanonicalJoint::LeftFoot), fromProfile(CanonicalJoint::LeftToe) };
            if (!right.IsValid())
                right = { fromProfile(CanonicalJoint::RightUpperLeg), fromProfile(CanonicalJoint::RightLowerLeg),
                    fromProfile(CanonicalJoint::RightFoot), fromProfile(CanonicalJoint::RightToe) };
            std::cout << "[Player] leg chains left=" << left.upperLeg << "/" << left.toe
                << " right=" << right.upperLeg << "/" << right.toe << std::endl;
        }
        if (left.IsValid())
            m_leftLegChain = { left.upperLeg, left.lowerLeg, left.foot, left.toe };
        if (right.IsValid())
            m_rightLegChain = { right.upperLeg, right.lowerLeg, right.foot, right.toe };
        m_legChainsResolved = true;
    }
    // 移動と待機のときだけ固定する。攻撃・回避・吹き飛ばしは脚が地面から離れる動きで、固定すると元のモーションを壊す
    const bool locomotion =
        !m_combat.IsPlayerAttacking() &&
        !m_playerAnimator.IsMotionPlaying() &&
        !m_player->isDodging() &&
        !m_player->isKnockedBack();
    if (!m_footLockEnabled || !locomotion ||
        m_leftLegChain.toe.empty() || m_rightLegChain.toe.empty())
    {
        m_footLockLeft.Reset();
        m_footLockRight.Reset();
        return;
    }

    const Matrix4x4 playerWorld = m_player->getRenderSRT().GetMatrix();
    const Matrix4x4 worldToModel = playerWorld.Invert();
    bool solvedAny = false;
    const auto solveFoot = [&](const CAnimationMesh::LegIKChain& chain, FootLock::FootState& state)
    {
        Vector3 toeModel{};
        if (!m_playerAnimationMesh->GetBoneModelPosition(chain.toe, toeModel))
            return;
        const Vector3 toeWorld = Vector3::Transform(toeModel, playerWorld);
        const Vector3 targetWorld =
            FootLock::Update(state, toeWorld, deltaSeconds, m_footLockSettings);
        if ((targetWorld - toeWorld).LengthSquared() < 0.000001f)
            return;
        const Vector3 targetModel = Vector3::Transform(targetWorld, worldToModel);
        if (m_playerAnimationMesh->SolveLegIK(chain, targetModel))
            solvedAny = true;
    };
    solveFoot(m_leftLegChain, m_footLockLeft);
    solveFoot(m_rightLegChain, m_footLockRight);
    if (solvedAny)
        m_playerAnimationMesh->RefreshBoneMatrices(m_playerBoneComb);
}

//----------------------------------------------------------------------------
//! 敵の状態に合うクリップを選んでつなぎ、骨の姿勢・足の固定・二次的な動きを求める
//----------------------------------------------------------------------------
void GameScene::UpdateEnemyAnimation(float deltaSeconds)
{
    if (!m_enemyAnimationMesh || m_enemies.empty())
        return;

    // 水平に動いている速さ(歩き・走りの再生の速さを合わせるのに使う)。急な変化でぶれないよう少しならす
    {
        const Vector3 position = m_enemies.front()->getSRT().pos;
        const float yaw = m_enemies.front()->getSRT().rot.y;
        if (m_enemyLocomotionPreviousValid && deltaSeconds > 0.0001f)
        {
            Vector3 moved = position - m_enemyLocomotionPreviousPosition;
            moved.y = 0.0f;
            const float speed = moved.Length() / deltaSeconds;
            const float follow = std::clamp(deltaSeconds * 12.0f, 0.0f, 1.0f);
            m_enemyLocomotionSpeed += (speed - m_enemyLocomotionSpeed) * follow;
            // 正面(-sin, -cos)へ進んだ分。後退の間は負になる
            const float forwardSpeed =
                (-std::sinf(yaw) * moved.x - std::cosf(yaw) * moved.z) / deltaSeconds;
            m_enemyForwardSpeed += (forwardSpeed - m_enemyForwardSpeed) * follow;
            float turned = yaw - m_enemyPreviousYaw;
            while (turned > PI) turned -= PI * 2.0f;
            while (turned < -PI) turned += PI * 2.0f;
            m_enemyYawRate += (turned / deltaSeconds - m_enemyYawRate) * follow;
        }
        m_enemyLocomotionPreviousPosition = position;
        m_enemyPreviousYaw = yaw;
        m_enemyLocomotionPreviousValid = true;
        // 回っている向きがはっきりしているときだけ、踏み替えのクリップの向きを切り替える
        if (std::abs(m_enemyYawRate) > 0.25f)
            m_enemyTurnClipSign = m_enemyYawRate > 0.0f ? 1.0f : -1.0f;
    }

    const enemy::MotionState state = m_enemies.front()->getMotionState();
    // 攻撃は予兆・判定・隙をまたいで1本のクリップとして再生する (下の clipDrivenAttack)
    // 尾回転は体ごと回る攻撃で、頭を振り下ろす攻撃クリップとは形が合わない
    // 溜めと隙は立ち姿勢のまま(尾と首だけを構えで動かす)、回っている間は
    // 歩きのクリップで脚を動かして「その場で回っている」ように見せる
    const bool inAttack =
        state == enemy::MotionState::Windup ||
        state == enemy::MotionState::Active ||
        state == enemy::MotionState::Recovery;
    const Combat::EnemyAttackKind attackKind = m_enemies.front()->getAttackKind();
    // 攻撃のクリップ。攻撃ごとに専用のクリップがあるモデル(Wyvern)はそれを、無ければ共通の攻撃クリップを使う
    aiAnimation* const attackAnimation = EnemyAttackAnimationFor(attackKind);
    const EnemyAttackClipBinding* const attackBinding = EnemyAttackBindingFor(attackKind);
    const bool tailSpinAttack = inAttack && attackKind == Combat::EnemyAttackKind::TailSpin;
    // 尾回転の専用モーション(あるモデルだけ)。回る向きに合わせて左回り・右回りを選ぶ
    // ゲームは左手系(上が+Y)なので、向き(yaw)が増える = 上から見て時計回り = 右回り
    // 回る向き spinSign が正のときは右回り ([1] = _R) のクリップを選ぶ
    // 逆を選ぶと、クリップの体が AI の決めた向き (尾がプレイヤーへ早く届く側) と逆へ回り、尾が反対側から回ってくる
    // その場合、半回転の途中で見た目の向きと物理の向きが最大約140°ずれる。半回転の終わりではどちら回りでも同じ向きになる
    aiAnimation* const tailSpinClip = tailSpinAttack && m_enemies.front()->getTailSpinClipSeconds() >= 0.0f
        ? m_enemyTailSpinAnimations[m_enemies.front()->getSpinSign() > 0.0f ? 1 : 0]
        : nullptr;
    // 攻撃クリップを使わない攻撃(尾回転・火球・突進)。立ち姿勢か歩きに、首や尾の構えを重ねて見せる
    // 火球は上を向いて吐き、突進は走るので、頭を地面へ振り下ろす攻撃クリップとは形が合わない
    const bool nonClipAttack = inAttack && !Combat::EnemyAttackUsesAttackClip(attackKind);
    const bool clipDrivenAttack = attackAnimation != nullptr && !nonClipAttack &&
        (state == enemy::MotionState::Windup ||
         state == enemy::MotionState::Active ||
         state == enemy::MotionState::Recovery);
    // 怒っている間の叩き付けの2連。2発目は右前脚のクリップの姿勢を左右反転して、左前脚で振り下ろす
    // 左前脚の判定が出る時刻より、振り上げて見せる長さだけ前から反転し、攻撃の終わりまで反転したまま続ける
    const bool slamCombo = clipDrivenAttack && attackBinding != nullptr &&
        attackBinding->comboClipStart > 0.0f && m_enemies.front()->isSlamCombo();
    // 予兆の開始から、左前脚の判定が出るまでの時間（秒）
    const float comboSecondHitStart =
        Combat::Tuning::ENEMY_ANTICIPATION + Combat::EnemySlamComboSecondStartSeconds();
    const float comboMirrorStart = comboSecondHitStart - Combat::Tuning::ENEMY_SLAM_COMBO_SECOND_WINDUP;
    const bool slamComboMirrored = slamCombo &&
        m_enemies.front()->getAttackElapsedSeconds() >= comboMirrorStart;
    constexpr float recoveryPoseHoldSeconds = 0.4f;
    // 尾回転はここに入れない。攻撃クリップ(頭の振り下ろし)の最後の姿勢で止まってしまい、
    // 回り終わった直後だけ別の攻撃の形になる
    const bool holdRecoveryPose = !clipDrivenAttack && !nonClipAttack &&
        state == enemy::MotionState::Recovery &&
        m_enemies.front()->getStateTime() < recoveryPoseHoldSeconds;
    int recoveryPoseFrame = 0;
    if (attackAnimation != nullptr)
    {
        unsigned int attackKeyCount = 0;
        for (unsigned int channelIndex = 0;
            channelIndex < attackAnimation->mNumChannels;
            ++channelIndex)
        {
            const aiNodeAnim* channel = attackAnimation->mChannels[channelIndex];
            if (channel == nullptr)
                continue;
            attackKeyCount = std::max(attackKeyCount, channel->mNumRotationKeys);
            attackKeyCount = std::max(attackKeyCount, channel->mNumPositionKeys);
        }
        if (attackKeyCount > 0)
            recoveryPoseFrame = static_cast<int>(attackKeyCount - 1);
    }

    // 倒れた敵。倒れるクリップを1回だけ再生して最後の姿勢で止まる
    const bool enemyDead = state == enemy::MotionState::Dead;
    // その場で向き直る間は、地面に着いた足を留めて踏み替えながら回る(下の ApplyEnemyFootPlant)
    const bool enemyTurnFootPlant = state == enemy::MotionState::Turn && m_enemyFootPlantEnabled &&
        m_enemyIdleAnimation != nullptr;
    // 決着の後の動きへ移るときは、直前の姿勢から短くつなぐ(攻撃の途中で倒れても姿勢が飛ばないように)
    const bool finishBlendState = enemyDead ||
        (m_battleFinish != BattleFinish::None &&
            (state == enemy::MotionState::Roar || state == enemy::MotionState::Standby));
    if (state != m_previousEnemyMotionState)
    {
        if (finishBlendState && m_enemyLastSampledAnimation != nullptr)
        {
            m_enemyAttackBlendFromAnimation = m_enemyLastSampledAnimation;
            m_enemyAttackBlendFromFrame = m_enemyLastSampledFrame;
            m_enemyAttackBlendFromFraction = m_enemyLastSampledFraction;
            CaptureEnemyBlendFromPose();
            m_enemyAttackBlendTime = 0.0f;
            m_enemyAttackBlendDuration = ENEMY_FINISH_BLEND_SECONDS;
            m_enemyAttackBlendActive = true;
        }
        const bool wasAttackMotion =
            m_previousEnemyMotionState == enemy::MotionState::Windup ||
            m_previousEnemyMotionState == enemy::MotionState::Active;
        const bool isAttackMotion =
            state == enemy::MotionState::Windup ||
            state == enemy::MotionState::Active;
        const auto isLocomotionState = [](enemy::MotionState s)
        {
            return s == enemy::MotionState::Approach || s == enemy::MotionState::Circle ||
                s == enemy::MotionState::Retreat || s == enemy::MotionState::Turn;
        };
        // 歩き同士(近づく→周回など)では足の運びを途切れさせない
        // 0へ戻すと、状態が変わるたびに同じ足から踏み出し直して、つんのめって見える
        // クリップが変わるとき(歩き→走り)は、下のつなぎで足の位相をそろえる
        if (!(wasAttackMotion && isAttackMotion) &&
            !(isLocomotionState(m_previousEnemyMotionState) && isLocomotionState(state)))
        {
            m_enemyAnimationFrame = 0;
            m_enemyAnimationTick = 0.0f;
        }
        // 攻撃へ入る瞬間の姿勢を控えておき、攻撃クリップの先頭へ短くつなぐ
        // 噛みつきはクリップの途中(頭を上げかけた姿勢)から再生するため、つながないと姿勢が飛ぶ
        if (state == enemy::MotionState::Windup && attackAnimation != nullptr)
        {
            // つなぎ元は、直前に実際に当てていたクリップ (歩き・走り・踏み替え・待機)
            // 状態から歩きか待機かを決め打ちすると、走り・待機の途中のコマ番号を歩きのクリップで読み、攻撃の入りで一瞬違う姿勢が出る
            m_enemyAttackBlendFromAnimation = m_enemyLastSampledAnimation != nullptr
                ? m_enemyLastSampledAnimation
                : (m_enemyIdleAnimation != nullptr ? m_enemyIdleAnimation : m_enemyWalkAnimation);
            m_enemyAttackBlendFromFrame = m_enemyLastSampledFrame;
            m_enemyAttackBlendFromFraction = m_enemyLastSampledFraction;
            CaptureEnemyBlendFromPose();
            m_enemyAttackBlendTime = 0.0f;
            m_enemyAttackBlendDuration = ENEMY_ATTACK_BLEND_SECONDS;
            m_enemyAttackBlendActive = m_enemyAttackBlendFromAnimation != nullptr;
        }
        m_previousEnemyMotionState = state;
    }
    if (enemyDead && m_enemyDieAnimation != nullptr)
    {
        // 再生位置は倒れてからの時間で決める(スローモーションの分も自然に遅くなる)
        unsigned int dieKeyCount = 0;
        for (unsigned int channelIndex = 0;
            channelIndex < m_enemyDieAnimation->mNumChannels;
            ++channelIndex)
        {
            const aiNodeAnim* channel = m_enemyDieAnimation->mChannels[channelIndex];
            if (channel != nullptr)
                dieKeyCount = std::max(dieKeyCount, channel->mNumRotationKeys);
        }
        const double ticksPerSecond = m_enemyDieAnimation->mTicksPerSecond > 0.0
            ? m_enemyDieAnimation->mTicksPerSecond
            : 30.0;
        const float clipSeconds = static_cast<float>(m_enemyDieAnimation->mDuration / ticksPerSecond);
        if (clipSeconds > 0.0f && dieKeyCount > 1)
        {
            const float lastKey = static_cast<float>(dieKeyCount - 1);
            const float keyPosition = std::clamp(
                m_enemies.front()->getStateTime() / clipSeconds * lastKey, 0.0f, lastKey);
            m_enemyAnimationFrame = static_cast<int>(keyPosition);
            m_enemyAnimationTick = keyPosition - std::floor(keyPosition);
        }
    }
    // ドラゴンの歩きモーションは約1.67秒に9キーある
    // 約10回の固定更新ごとに1キー進め、足が地面を滑らないようにする
    // 弱って移動が遅くなったら、歩きのアニメーションも同じ割合で遅くする
    // 足の運びと移動量が合わないと、足が地面を滑って見える
    int framesPerKey = std::clamp(
        static_cast<int>(std::lround(10.0f / std::max(0.1f, m_enemies.front()->getMoveSpeedScale()))),
        10, 24);
    // 回転中は足を踏み替えて回るので、歩きより速くキーを送る
    // 歩きの速さのままだと、脚が止まったまま体だけが回って滑って見える
    if (m_enemies.front()->isTailSpinning())
        framesPerKey = 4;
    // 突進は走るので、歩きのクリップを歩きの3倍以上の速さで回す(走る速さ185は歩き84の約2.2倍
    // 歩幅も広がって見えるよう、脚の回転はそれより速くしている)。滑って止まる間は半分の速さへ落とす
    if (state == enemy::MotionState::Turn)
        framesPerKey = std::max(framesPerKey, 13);
    if (m_enemies.front()->isChargeRunning())
        framesPerKey = 3;
    else if (m_enemies.front()->isChargeSkidding())
        framesPerKey = 6;
    if (clipDrivenAttack)
    {
        // 攻撃クリップの再生位置を「攻撃を始めてからの時間」から直接求める
        // 敵の攻撃モーションは1本しか無いので、種類ごとに再生速度と使う区間を変えて
        // 「速い噛みつき」「遅い薙ぎ払い」を作る(Combat::EnemyAttackClipOf)
        // クリップを再生し終えた後の隙は、最後の姿勢のまま待つ
        const Combat::Tuning::EnemyAttackClip& clip =
            Combat::EnemyAttackClipOf(m_enemies.front()->getAttackKind());
        const double ticksPerSecond = attackAnimation->mTicksPerSecond > 0.0
            ? attackAnimation->mTicksPerSecond
            : 30.0;
        const float clipSeconds =
            static_cast<float>(attackAnimation->mDuration / ticksPerSecond);
        const int keyCount = recoveryPoseFrame + 1;
        if (clipSeconds > 0.0f && keyCount > 1)
        {
            const float keysPerSecond = static_cast<float>(keyCount - 1) / clipSeconds;
            const float elapsed = m_enemies.front()->getAttackElapsedSeconds();
            float clipTime = std::min(clip.clipStart + elapsed * clip.playbackRate, clip.clipEnd);
            if (attackBinding != nullptr)
            {
                // 攻撃ごとの専用クリップ(Wyvern)。戦闘の時間は上の表(clip)のまま変えず、
                // 「当たる瞬間」に専用クリップの impact が来るよう、溜めと戻りを別々の速さで伸び縮みさせる
                const float gameImpact = (clip.impact - clip.clipStart) / clip.playbackRate;
                const float gameEnd = clip.ClipPlaySeconds();
                // 2連の2発目が当たる瞬間（予兆の開始からの秒）。1発目と同じく、判定が出てから FirstHitSeconds 後
                const float comboImpact = comboSecondHitStart + clip.FirstHitSeconds();
                if (slamComboMirrored && elapsed <= comboImpact)
                {
                    // 2発目は振り上げの途中 (comboClipStart) から再生し、当たる瞬間に impact が来るよう伸び縮みさせる
                    const float t = comboImpact > comboMirrorStart
                        ? (elapsed - comboMirrorStart) / (comboImpact - comboMirrorStart)
                        : 1.0f;
                    clipTime = attackBinding->comboClipStart + (attackBinding->impact - attackBinding->comboClipStart) * t;
                }
                else if (slamComboMirrored)
                {
                    // 2発目を振り下ろした後は、1発目と同じ速さで clipEnd まで戻す
                    const float t = gameEnd > gameImpact
                        ? std::min((elapsed - comboImpact) / (gameEnd - gameImpact), 1.0f)
                        : 1.0f;
                    clipTime = attackBinding->impact + (attackBinding->clipEnd - attackBinding->impact) * t;
                }
                else if (elapsed <= gameImpact)
                {
                    const float t = gameImpact > 0.0f ? elapsed / gameImpact : 1.0f;
                    clipTime = attackBinding->clipStart + (attackBinding->impact - attackBinding->clipStart) * t;
                }
                else
                {
                    const float t = gameEnd > gameImpact
                        ? std::min((elapsed - gameImpact) / (gameEnd - gameImpact), 1.0f)
                        : 1.0f;
                    clipTime = attackBinding->impact + (attackBinding->clipEnd - attackBinding->impact) * t;
                }
                clipTime = std::min(clipTime, clipSeconds);
            }
            const float keyPosition = std::clamp(
                clipTime * keysPerSecond, 0.0f, static_cast<float>(keyCount - 1));
            m_enemyAnimationFrame = static_cast<int>(keyPosition);
            m_enemyAnimationTick = keyPosition - std::floor(keyPosition);
        }
    }
    if (state == enemy::MotionState::Recovery && !holdRecoveryPose && !clipDrivenAttack &&
        m_enemyAnimationFrame == recoveryPoseFrame + 1)
    {
        m_enemyAnimationFrame = 0;
        m_enemyAnimationTick = 0.0f;
    }

    // 立ち姿勢は、待機のモーション (dragon_idle.dae) の最初のコマで止めて使う (登場演出・練習台・怯みなど)
    // 待機のモーションは途中で上体を大きく起こし、後ろ足が浮くため、斜めの光で影が足元から離れて長く伸びる
    // 最初のコマは4本の足がすべて地面に着いた構えで、攻撃・倒れるモーションの最初のコマとも同じ姿勢である
    // 歩きのモーションで止めると、どのコマでもどれか1本の足が上がっている
    aiAnimation* animation = m_enemyIdleAnimation != nullptr ? m_enemyIdleAnimation : m_enemyWalkAnimation;
    bool holdStandingPose = true;
    // 走りのクリップがあるモデル(Wyvern)は、速く動く間(近づく・下がる・突進)は走りを使う
    // 歩きの歩幅のまま速く動くと、脚の回転が速すぎて見える
    aiAnimation* const runAnimation = m_enemyRunAnimation != nullptr ? m_enemyRunAnimation : m_enemyWalkAnimation;
    // 再生位置を時間から直接決めるクリップ(登場の落下中の羽ばたき)。下のキー送りを止める
    bool timeDrivenClip = false;
    // 咆哮のクリップ(Wyvern)。登場の着地後と、戦闘中の咆哮(怒り・勝ち誇り)で、声に合わせた位置を流す
    const float roarClipTime = EnemyRoarClipTime(state);
    if (roarClipTime >= 0.0f && m_enemyRoarAnimation != nullptr)
    {
        holdStandingPose = false;
        timeDrivenClip = true;
        animation = m_enemyRoarAnimation;
        const double ticksPerSecond = animation->mTicksPerSecond > 0.0 ? animation->mTicksPerSecond : 30.0;
        const float lastKey = static_cast<float>(animation->mDuration);
        const float keyPosition = std::clamp(
            roarClipTime * static_cast<float>(ticksPerSecond), 0.0f, lastKey);
        m_enemyAnimationFrame = static_cast<int>(keyPosition);
        m_enemyAnimationTick = keyPosition - std::floor(keyPosition);
    }
    else if (m_enemyIntroActive && m_enemyIntroTime < m_enemyProfile->introFallSeconds &&
        m_enemyFlyAnimation != nullptr)
    {
        // 登場の落下中は羽ばたくクリップ(飛来の場面の続き)。翼を手続きで広げられないモデル用
        holdStandingPose = false;
        timeDrivenClip = true;
        animation = m_enemyFlyAnimation;
        unsigned int flyKeyCount = 0;
        for (unsigned int channelIndex = 0; channelIndex < animation->mNumChannels; ++channelIndex)
        {
            if (animation->mChannels[channelIndex] != nullptr)
                flyKeyCount = std::max(flyKeyCount, animation->mChannels[channelIndex]->mNumRotationKeys);
        }
        const double ticksPerSecond = animation->mTicksPerSecond > 0.0 ? animation->mTicksPerSecond : 30.0;
        const float clipSeconds = static_cast<float>(animation->mDuration / ticksPerSecond);
        if (clipSeconds > 0.0f && flyKeyCount > 1)
        {
            const float lastKey = static_cast<float>(flyKeyCount - 1);
            const float keyPosition = std::fmod(m_enemyIntroTime / clipSeconds * lastKey, lastKey);
            m_enemyAnimationFrame = static_cast<int>(keyPosition);
            m_enemyAnimationTick = keyPosition - std::floor(keyPosition);
        }
    }
    else if (!m_enemyIntroActive && tailSpinClip != nullptr)
    {
        // 尾回転は専用のモーション(溜め・半回転・一拍・隙を1本にまとめたもの)を時刻で流す
        // 体の向きの回転もクリップに入っているので、描画の向きは回り始めの向きのまま(enemy::getRenderSRT)
        holdStandingPose = false;
        timeDrivenClip = true;
        animation = tailSpinClip;
        const double ticksPerSecond = animation->mTicksPerSecond > 0.0 ? animation->mTicksPerSecond : 30.0;
        const float lastKey = static_cast<float>(EnemyClipKeyCount(animation)) - 1.0f;
        const float keyPosition = std::clamp(
            m_enemies.front()->getTailSpinClipSeconds() * static_cast<float>(ticksPerSecond), 0.0f, lastKey);
        m_enemyAnimationFrame = static_cast<int>(keyPosition);
        m_enemyAnimationTick = keyPosition - std::floor(keyPosition);
    }
    else if (!m_enemyIntroActive)
    {
        // 殴られてのけぞるクリップ(Damage)を、状態の経過時間 × rate の位置で流す。流し終わったら何もしない(待機へつなぐ)
        const auto playDamageClip = [&](float rate)
        {
            if (m_enemyDamageAnimation == nullptr)
                return;
            const float clipTime = m_enemies.front()->getStateTime() * rate;
            const double ticksPerSecond =
                m_enemyDamageAnimation->mTicksPerSecond > 0.0 ? m_enemyDamageAnimation->mTicksPerSecond : 30.0;
            const float lastKey = static_cast<float>(EnemyClipKeyCount(m_enemyDamageAnimation)) - 1.0f;
            const float keyPosition = clipTime * static_cast<float>(ticksPerSecond);
            if (lastKey > 0.0f && keyPosition < lastKey)
            {
                holdStandingPose = false;
                timeDrivenClip = true;
                animation = m_enemyDamageAnimation;
                m_enemyAnimationFrame = static_cast<int>(keyPosition);
                m_enemyAnimationTick = keyPosition - std::floor(keyPosition);
            }
        };
        switch (state)
        {
        case enemy::MotionState::Approach:
        case enemy::MotionState::Circle:
        case enemy::MotionState::Retreat:
            // 練習台(動かない敵)は歩かないので立ち姿勢のまま。歩きを再生すると足踏みして見える
            holdStandingPose = m_enemies.front()->isPassive();
            if (!holdStandingPose)
            {
                // 近づく・下がるは走り。ただし加速しきるまでは歩きのまま(止まった所からいきなり走りの脚にしない)
                // 走りの足が地面を流れる速さの6割を超えたら走りへ移る(切り替えは下のつなぎで足の位相をそろえる)
                const float runFrom = m_enemyProfile->runGroundSpeed * m_enemyModelScale * 0.6f;
                const bool fastEnough = runFrom <= 0.0f || m_enemyLocomotionSpeed >= runFrom;
                animation = (state == enemy::MotionState::Approach || state == enemy::MotionState::Retreat) &&
                        fastEnough
                    ? runAnimation
                    : m_enemyWalkAnimation;
                // 瀕死は腰を落として足を引きずる(走らない)。「もう少しで倒せる」を体の動きで伝える
                if (m_enemyWeakWalkAnimation != nullptr &&
                    m_enemies.front()->getCondition() == Combat::EnemyCondition::Dying)
                {
                    animation = m_enemyWeakWalkAnimation;
                }
            }
            break;
        // その場で向き直る間も脚を踏み替える。止めたまま体だけ回ると滑って見える
        // 踏み替えのクリップ(Wyvern の left / right)があれば、回る向きに合わせてそれを使う
        // 無ければ歩きを遅めに回す(前へ歩く脚のままなので、滑って見えるのは残る)
        case enemy::MotionState::Turn:
            holdStandingPose = m_enemies.front()->isPassive();
            // 足の固定(ApplyEnemyFootPlant)を使うときは、尾回転と同じく脚は立ち姿勢のままにして、
            // 足は地面に留め、離れすぎたら持ち上げて踏み替える。踏み替えのクリップは足を決まった周期で動かすだけで、
            // 地面に着いている間も体の回転と一緒に足が流れる (記録では振り向きの98%のコマで毎秒30以上、中央値は毎秒97)
            if (enemyTurnFootPlant)
                holdStandingPose = true;
            if (!holdStandingPose)
            {
                aiAnimation* const turnClip = m_enemyTurnClipSign > 0.0f ? m_enemyTurnLeftAnimation : m_enemyTurnRightAnimation;
                animation = turnClip != nullptr ? turnClip : m_enemyWalkAnimation;
            }
            break;
        case enemy::MotionState::Windup:
            if (nonClipAttack)
                break; // 溜めは立ち姿勢のまま。尾を寄せる・首を上げる・地面を掻く動きは構え(EnemyTellPose)で見せる
            holdStandingPose = false;
            animation = attackAnimation;
            break;
        case enemy::MotionState::Active:
            if (tailSpinAttack || m_enemies.front()->isChargeRunning())
            {
                // 回っている間・走っている間だけ脚を動かす
                // 尾回転は、その場で足を踏み替えるクリップ(回る向きに合わせて左右)を速く回す
                // 前歩きのクリップを速く回すと、脚は前へ歩いているのに体だけが回り、回転台に乗せて回しているだけに見える
                // 踏み替えのクリップが無ければ歩きを使う
                // 突進は走りのクリップがあればそれを使う
                holdStandingPose = false;
                // 足の固定(ApplyEnemyFootPlant)を使うときは、脚は立ち姿勢(待機)のままにして、
                // 足を持ち上げて運ぶのは固定の仕組みに任せる。踏み替えのクリップのままだと、
                // クリップで足を持ち上げてつま先を下へ向けた形のまま地面へ留めることになり、爪先が床へ刺さる
                if (tailSpinAttack && m_enemyFootPlantEnabled && m_enemyIdleAnimation != nullptr)
                {
                    holdStandingPose = true;
                }
                else if (tailSpinAttack)
                {
                    aiAnimation* const turnClip = m_enemies.front()->getSpinSign() > 0.0f
                        ? m_enemyTurnLeftAnimation
                        : m_enemyTurnRightAnimation;
                    animation = turnClip != nullptr ? turnClip : m_enemyWalkAnimation;
                }
                else
                {
                    animation = runAnimation;
                }
                break;
            }
            if (nonClipAttack)
                break; // 火球は立ったまま首を突き出して吐く
            holdStandingPose = false;
            animation = attackAnimation;
            break;
        case enemy::MotionState::Recovery:
            // 突進で壁にぶつかったよろめき。のけぞりのクリップを怯みより遅く(約0.9秒かけて)流し、頭から壁に当たって跳ね返された形にする
            // 以前は立ち姿勢のまま体全体を傾けて見せていたため、一番低い足だけが床に着き、後ろ足が床から最大約20浮いたまま約2秒かけて下りていた
            if (m_enemies.front()->isChargeStunned() && m_enemyDamageAnimation != nullptr)
            {
                playDamageClip(0.6f);
            }
            // 突進の後、滑って止まる間は脚を動かし続ける(歩きを遅く回す)
            else if (m_enemies.front()->isChargeSkidding())
            {
                holdStandingPose = false;
                animation = m_enemyWalkAnimation;
            }
            // 隙の間も攻撃クリップの続き(頭を戻す動き)をそのまま見せる
            else if (clipDrivenAttack)
            {
                holdStandingPose = false;
                animation = attackAnimation;
            }
            else if (holdRecoveryPose && attackAnimation != nullptr)
            {
                holdStandingPose = false;
                animation = attackAnimation;
                m_enemyAnimationFrame = recoveryPoseFrame;
            }
            break;
        case enemy::MotionState::Dead:
            if (m_enemyDieAnimation != nullptr)
            {
                holdStandingPose = false;
                animation = m_enemyDieAnimation;
            }
            break;
        case enemy::MotionState::Flinch:
            // 殴られてのけぞる(Damage)。0.53秒のクリップを少しゆっくり流し、後は待機へつなぐ(荒い息は息づかいで出す)
            playDamageClip(0.85f);
            break;
        case enemy::MotionState::Threat:
            // 威嚇(Scream2)。前半身を起こしてうなり、頭を左右に振る。威嚇の長さにぴったり合わせて流す
            if (m_enemyThreatAnimation != nullptr)
            {
                const float lastKey = static_cast<float>(EnemyClipKeyCount(m_enemyThreatAnimation)) - 1.0f;
                const float t = std::clamp(m_enemies.front()->getStateTime() / enemy::THREAT_SECONDS, 0.0f, 1.0f);
                const float keyPosition = t * lastKey;
                if (lastKey > 0.0f)
                {
                    holdStandingPose = false;
                    timeDrivenClip = true;
                    animation = m_enemyThreatAnimation;
                    m_enemyAnimationFrame = static_cast<int>(keyPosition);
                    m_enemyAnimationTick = keyPosition - std::floor(keyPosition);
                }
            }
            break;
        default:
            // 怯み(クリップが無いモデル)など。立ち姿勢に体の傾き(EnemyFlinchPose)を重ねて見せる
            break;
        }
    }
    // 立ち止まっている間に待機をループで流すか(モデルの表の loopIdleClip)
    // 最初のコマで止めたままだと、隙・予兆・怯みの間ずっと動かずに固まって見える
    // 待機を流すと、首と尾がゆっくり揺れて息をし、止まっていても生きているように見える
    const bool loopIdle = holdStandingPose && m_enemyProfile->loopIdleClip &&
        m_enemyIdleAnimation != nullptr && animation == m_enemyIdleAnimation;
    if (holdStandingPose && !loopIdle)
    {
        m_enemyAnimationFrame = 0;
        m_enemyAnimationTick = 0.0f;
    }

    // 尾回転のモーションから抜けるとき。回った後(判定・隙)のクリップの姿勢は体が半回転した向きなので、
    // そこからつなぐと、描画の向き(抜けた瞬間に回った後の向きへ移る)と二重に回り、つなぎの間だけ体がぐるりと回る
    // 隙の終わりは待機の最初のコマを半回転させた姿勢にしてあるので、つなぎの始まりを待機の最初のコマに差し替える
    // ただし回っている途中(判定の間)で抜けたとき(怯む・倒れる)は、差し替えずに画面の姿勢からつなぎ、
    // 二重に回らないよう、つなぎの間は描く向きを回り始めの向きから物理の向きへ移す(enemy::setSpinExitYawWeight)
    // 差し替えると、浮かせた前足と持ち上げた体が1フレームで待機の姿勢へ落ち (記録で足が1フレームに約8下がる)、その画面はモーションブラーで大きくぶれる
    bool spinInterrupted = false;
    {
        const bool tailSpinTurned = tailSpinClip != nullptr && animation == tailSpinClip &&
            (state == enemy::MotionState::Active || state == enemy::MotionState::Recovery);
        const bool tailSpinClipNow = tailSpinClip != nullptr && animation == tailSpinClip;
        if (m_enemyTailSpinClipWasActive && !tailSpinClipNow &&
            m_enemyTailSpinClipLastState == enemy::MotionState::Active)
        {
            spinInterrupted = true;
            // 物理の向きを、前の更新で画面に描いた体の向きへ合わせる(つなぎの終わりの向き = 抜けた瞬間の見た目の向き)
            if (m_enemyLastHipHeadingValid && m_enemySpinHeadingOffsetValid)
            {
                SRT srt = m_enemies.front()->getSRT();
                float yaw = m_enemyLastHipHeading - m_enemySpinHeadingOffset;
                while (yaw > PI) yaw -= PI * 2.0f;
                while (yaw < -PI) yaw += PI * 2.0f;
                srt.rot.y = yaw;
                m_enemies.front()->setSRT(srt);
            }
        }
        else if (m_enemyTailSpinClipWasActive && !tailSpinClipNow)
        {
            const auto isSpinClip = [this](const aiAnimation* clip)
            {
                return clip != nullptr && (clip == m_enemyTailSpinAnimations[0] || clip == m_enemyTailSpinAnimations[1]);
            };
            if (isSpinClip(m_enemyLastSampledAnimation) && m_enemyIdleAnimation != nullptr)
            {
                m_enemyLastSampledAnimation = m_enemyIdleAnimation;
                m_enemyLastSampledFrame = 0;
                m_enemyLastSampledFraction = 0.0f;
                // 画面の姿勢(回った後の向きのクリップ)ではなく、待機の最初のコマからつなぐ
                m_enemyLastPoseUsableAsBlendFrom = false;
            }
            if (isSpinClip(m_enemyAttackBlendFromAnimation))
            {
                m_enemyAttackBlendActive = false;
                m_enemyGenericBlend = false;
            }
        }
        m_enemyTailSpinClipWasActive = tailSpinTurned;
        m_enemies.front()->setRenderSpinFromClip(tailSpinTurned);
        if (tailSpinClipNow)
            m_enemyTailSpinClipLastState = state;
    }

    // 時刻で再生位置を決めるクリップ(羽ばたき・咆哮)に入る・出るときは、直前の姿勢から短くつなぐ
    // つながないと、着地の瞬間(羽ばたき→咆哮)や吠え終わり(咆哮→歩き)で姿勢が飛ぶ
    bool clipSwitchBlendStarted = false;
    {
        aiAnimation* const timeDrivenNow = timeDrivenClip ? animation : nullptr;
        if (timeDrivenNow != m_enemyPreviousTimeDrivenClip &&
            animation != nullptr &&
            m_enemyLastSampledAnimation != nullptr &&
            m_enemyLastSampledAnimation != animation &&
            !clipDrivenAttack)
        {
            m_enemyAttackBlendFromAnimation = m_enemyLastSampledAnimation;
            m_enemyAttackBlendFromFrame = m_enemyLastSampledFrame;
            m_enemyAttackBlendFromFraction = m_enemyLastSampledFraction;
            CaptureEnemyBlendFromPose();
            m_enemyAttackBlendTime = 0.0f;
            // 殴られたのけぞりは一瞬でつなぐ(ゆっくりつなぐと、効いていないように見える)
            m_enemyAttackBlendDuration = animation == m_enemyDamageAnimation
                ? ENEMY_DAMAGE_BLEND_SECONDS
                : ENEMY_CLIP_SWITCH_BLEND_SECONDS;
            m_enemyAttackBlendActive = true;
            m_enemyGenericBlend = true;
            clipSwitchBlendStarted = true;
            // 登場の終わりの「待機→歩き」のつなぎは、このつなぎで代える(待機の姿勢から始めると吠え終わりの姿勢が飛ぶ)
            m_enemyIntroBattleBlendActive = false;
        }
        m_enemyPreviousTimeDrivenClip = timeDrivenNow;
    }

    // 待機・歩き・走り・踏み替え・攻撃の終わりの間でクリップが変わるときも、直前の姿勢からつなぐ
    // つながないと、隙から歩き出すときや走りから向き直るときに、1フレームで姿勢が切り替わって見える
    if (!clipSwitchBlendStarted && !timeDrivenClip && !clipDrivenAttack && !finishBlendState &&
        !m_enemyIntroBattleBlendActive &&
        animation != nullptr && m_enemyLastSampledAnimation != nullptr &&
        m_enemyLastSampledAnimation != animation)
    {
        // 歩き・走り・踏み替えの間では、足の運びの進み具合(0〜1)を引き継ぐ
        // どのクリップも1周で左右の足を1回ずつ出すので、割合でそろえると同じ足が同じ所にある
        const auto isCycleClip = [this](const aiAnimation* clip)
        {
            return clip != nullptr &&
                (clip == m_enemyWalkAnimation || clip == m_enemyRunAnimation ||
                 clip == m_enemyTurnLeftAnimation || clip == m_enemyTurnRightAnimation ||
                 clip == m_enemyWeakWalkAnimation);
        };
        if (isCycleClip(m_enemyLastSampledAnimation) && isCycleClip(animation))
        {
            const unsigned int fromKeys = EnemyClipKeyCount(m_enemyLastSampledAnimation);
            const unsigned int toKeys = EnemyClipKeyCount(animation);
            if (fromKeys > 1 && toKeys > 1)
            {
                const float phase =
                    (static_cast<float>(static_cast<unsigned int>(std::max(m_enemyLastSampledFrame, 0)) % fromKeys) +
                     m_enemyLastSampledFraction) / static_cast<float>(fromKeys);
                const float keyPosition = phase * static_cast<float>(toKeys);
                m_enemyAnimationFrame = static_cast<int>(keyPosition);
                m_enemyAnimationTick = keyPosition - std::floor(keyPosition);
            }
        }
        m_enemyAttackBlendFromAnimation = m_enemyLastSampledAnimation;
        m_enemyAttackBlendFromFrame = m_enemyLastSampledFrame;
        m_enemyAttackBlendFromFraction = m_enemyLastSampledFraction;
        CaptureEnemyBlendFromPose();
        m_enemyAttackBlendTime = 0.0f;
        m_enemyAttackBlendDuration = tailSpinAttack && state == enemy::MotionState::Active
            ? ENEMY_SPIN_LEG_BLEND_SECONDS
            : ENEMY_LOCOMOTION_BLEND_SECONDS;
        m_enemyAttackBlendActive = true;
        m_enemyGenericBlend = true;
    }
    // 尾回転を途中で抜けたつなぎ(上のどれかで始まったもの)。少し長めにつなぎ、描く向きも合わせる
    if (spinInterrupted && m_enemyAttackBlendActive)
    {
        m_enemyAttackBlendDuration = std::max(m_enemyAttackBlendDuration, ENEMY_SPIN_INTERRUPT_BLEND_SECONDS);
        m_enemySpinExitBlend = true;
        m_enemySpinExitYawScale = 1.0f;
    }
    // このフレームの姿勢に混ぜた、つなぎ元の割合(尾回転を途中で抜けたつなぎの間だけ使う)
    float spinExitYawWeight = 0.0f;

    // 左右反転へ切り替える最初のフレームでは、クリップを当てる前の骨の行列 (直前のフレームの右前脚の姿勢) を残し、反転後の姿勢へ短くつなぐ
    // 残さずに切り替えると、右前脚を下ろした姿勢から左前脚を上げた姿勢へ1フレームで移る
    if (slamComboMirrored && !m_enemyComboMirrored)
    {
        m_enemyComboBlendFromPose = m_enemyAnimationMesh->CaptureCurrentLocalPose();
        m_enemyComboBlendTime = 0.0f;
    }
    m_enemyComboMirrored = slamComboMirrored;

    bool blendedIntroThisUpdate = false;
    if (animation != nullptr)
    {
        m_enemyAnimationMesh->SetCurentAnimation(animation);
        // キー間の小数部。経過時間で進めた値をそのまま使う
        const float fraction = holdRecoveryPose ? 0.0f :
            m_enemyAnimationTick;
        // カットシーンの立ち姿勢(待機の最初のコマ)から、戦闘の歩きの最初のコマへ短くつなぐ
        const bool blendIntroToBattle =
            m_enemyIntroBattleBlendActive &&
            !m_enemyIntroActive &&
            m_enemyIdleAnimation != nullptr &&
            m_enemyWalkAnimation != nullptr;
        if (blendIntroToBattle)
        {
            blendedIntroThisUpdate = true;
            const float blendRate = std::clamp(
                m_enemyIntroBattleBlendTime / ENEMY_INTRO_BATTLE_BLEND_SECONDS,
                0.0f,
                1.0f);
            m_enemyAnimationMesh->UpdateBlendedRotationAnimation(
                m_enemyBoneComb,
                m_enemyIdleAnimation,
                m_enemyIntroBlendFromFrame,
                m_enemyIntroBlendFromFraction,
                true,
                m_enemyWalkAnimation,
                0,
                0.0f,
                true,
                blendRate);
            m_enemyIntroBattleBlendTime += std::max(deltaSeconds, 0.0f);
            if (m_enemyIntroBattleBlendTime >= ENEMY_INTRO_BATTLE_BLEND_SECONDS)
                m_enemyIntroBattleBlendActive = false;
        }
        else if (m_enemyAttackBlendActive && (clipDrivenAttack || finishBlendState || m_enemyGenericBlend))
        {
            // 攻撃の入り・決着の後の動きの入り。直前の姿勢から次のクリップの再生位置へ短くつなぐ
            const float blendRate = std::clamp(
                m_enemyAttackBlendTime / m_enemyAttackBlendDuration, 0.0f, 1.0f);
            if (m_enemySpinExitBlend)
                spinExitYawWeight = m_enemySpinExitYawScale * (1.0f - blendRate);
            m_enemyLastSampledAnimation = animation;
            m_enemyLastSampledFrame = m_enemyAnimationFrame;
            m_enemyLastSampledFraction = fraction;
            // つなぎ先が繰り返すクリップ(歩き・走り・踏み替え・待機)なら、コマ番号を周回させて読む
            // 繰り返さない扱いで読むと、進み続けるコマ番号が最後のコマに張り付き、つなぎの間だけ脚が止まる
            const bool loopTarget =
                animation == m_enemyWalkAnimation || animation == m_enemyRunAnimation ||
                animation == m_enemyTurnLeftAnimation || animation == m_enemyTurnRightAnimation ||
                (animation == m_enemyWeakWalkAnimation && animation != nullptr) ||
                (animation == m_enemyIdleAnimation && loopIdle);
            if (m_enemyAttackBlendFromPoseValid)
            {
                m_enemyAnimationMesh->UpdateBlendedRotationAnimation(
                    m_enemyBoneComb,
                    m_enemyAttackBlendFromPose,
                    animation,
                    m_enemyAnimationFrame,
                    fraction,
                    loopTarget,
                    blendRate);
            }
            else
            {
                m_enemyAnimationMesh->UpdateBlendedRotationAnimation(
                    m_enemyBoneComb,
                    m_enemyAttackBlendFromAnimation,
                    m_enemyAttackBlendFromFrame,
                    m_enemyAttackBlendFromFraction,
                    true,
                    animation,
                    m_enemyAnimationFrame,
                    fraction,
                    loopTarget,
                    blendRate);
            }
            m_enemyLastPoseUsableAsBlendFrom = true;
            m_enemyAttackBlendTime += std::max(deltaSeconds, 0.0f);
            if (m_enemyAttackBlendTime >= m_enemyAttackBlendDuration)
            {
                m_enemyAttackBlendActive = false;
                m_enemyGenericBlend = false;
            }
        }
        else
        {
            m_enemyGenericBlend = false;
            m_enemyLastSampledAnimation = animation;
            m_enemyLastSampledFrame = m_enemyAnimationFrame;
            m_enemyLastSampledFraction = fraction;
            m_enemyAnimationMesh->Update(m_enemyBoneComb, m_enemyAnimationFrame,
                fraction, !holdRecoveryPose);
            m_enemyLastPoseUsableAsBlendFrom = true;
        }
    }
    else
    {
        m_enemyAnimationMesh->UpdateManualPose(m_enemyBoneComb, {});
        m_enemyLastPoseUsableAsBlendFrom = false;
    }
    // 叩き付けの2連の2発目は、右前脚のクリップを当てた姿勢を左右反転して、左前脚で振り下ろす姿勢にする
    // 首の構えや前足を地面に残す IK より前に反転し、後から足す動きは反転後の姿勢に重ねる
    if (m_enemyComboMirrored && animation == attackAnimation &&
        m_enemyAnimationMesh->MirrorCurrentPose(m_enemyBoneComb) &&
        m_enemyComboBlendTime < ENEMY_COMBO_MIRROR_BLEND_SECONDS)
    {
        m_enemyComboBlendTime += std::max(deltaSeconds, 0.0f);
        const float blendRate = std::clamp(m_enemyComboBlendTime / ENEMY_COMBO_MIRROR_BLEND_SECONDS, 0.0f, 1.0f);
        const std::unordered_map<std::string, Matrix4x4> mirroredPose =
            m_enemyAnimationMesh->CaptureCurrentLocalPose();
        std::unordered_map<std::string, Matrix4x4> blendedPose;
        blendedPose.reserve(mirroredPose.size());
        for (const auto& [boneName, mirroredLocal] : mirroredPose)
        {
            const auto from = m_enemyComboBlendFromPose.find(boneName);
            blendedPose.emplace(boneName, from != m_enemyComboBlendFromPose.end()
                ? CAnimationMesh::BlendLocalMatrix(from->second, mirroredLocal, blendRate)
                : mirroredLocal);
        }
        m_enemyAnimationMesh->ApplyLocalPose(m_enemyBoneComb, blendedPose, {});
    }
    m_enemies.front()->setSpinExitYawWeight(spinExitYawWeight);
    m_enemySpinExitYawWeightLast = spinExitYawWeight;
    if (spinExitYawWeight <= 0.0f)
        m_enemySpinExitBlend = false;
    // 攻撃ごとのシルエット。クリップの姿勢の上から首・あご・尾・前脚を回し、
    // 3種類の攻撃を遠目にも見分けられるようにする(接地の計算より前に済ませる)
    // 攻撃ごとに専用のクリップがあるモデル(Wyvern)は、クリップの動きだけで見分けられるので構えを重ねない
    // (重ねると、クリップの振りかぶりにさらに首や前脚の回転が足されて形が崩れる)
    Combat::EnemyTellPose tellPose = clipDrivenAttack && attackBinding != nullptr
        ? Combat::EnemyTellPose{}
        : m_enemies.front()->getAttackTellPose();
    // 前脚が翼になっているモデルは、前脚を振り上げる構えを使わない(翼ごとばたついて見えた)
    if (m_enemyProfile->frontLegsAreWings)
        tellPose.frontLegLift = 0.0f;
    // 首でハンターを目で追い、尾は回転に遅れてついてくる(攻撃の構えの間は効かない)
    AddEnemySecondaryMotion(tellPose, deltaSeconds);
    // 足で立たせるモデルの火球は、全身を傾ける代わりに胸を上下させる(前足は下の IK で地面に残す)
    tellPose.chestHeave += m_enemies.front()->getAttackChestLift();
    ApplyEnemyTellPose(tellPose);
    // 息づかいで胸を持ち上げた分だけ、前足も一緒に浮いてしまう。前足のつま先を、胸を動かす前の位置へ
    // 脚のIKで戻す(肩が上がって脚が伸び、足は地面に残る)。胸が上下して見えるのはこのため
    if (std::abs(tellPose.chestHeave) > 0.0005f &&
        m_enemyProfile->HasBone(EnemyBone::BreathSpine) &&
        m_enemyProfile->HasBone(EnemyBone::FrontAnkleL) && m_enemyProfile->HasBone(EnemyBone::FrontAnkleR))
    {
        Vector3 pivot{};
        if (m_enemyAnimationMesh->GetBoneModelPosition(m_enemyProfile->Bone(EnemyBone::BreathSpine), pivot))
        {
            // 背骨はモデルの左右の軸(+X)まわりに回っている。その逆回転で、胸を動かす前のつま先の位置を求める
            const Matrix4x4 undo = Matrix4x4::CreateFromAxisAngle(Vector3(1.0f, 0.0f, 0.0f), -tellPose.chestHeave);
            bool solved = false;
            const auto plantFoot = [&](EnemyBone upper, EnemyBone lower, EnemyBone ankle, EnemyBone toe, int side)
            {
                Vector3 toeNow{};
                if (!m_enemyProfile->HasBone(upper) || !m_enemyProfile->HasBone(lower) || !m_enemyProfile->HasBone(toe) ||
                    !m_enemyAnimationMesh->GetBoneModelPosition(m_enemyProfile->Bone(toe), toeNow))
                    return;
                const Vector3 toeBefore = pivot + Vector3::Transform(toeNow - pivot, undo);
                CAnimationMesh::LegIKChain chain{
                    m_enemyProfile->Bone(upper), m_enemyProfile->Bone(lower),
                    m_enemyProfile->Bone(ankle), m_enemyProfile->Bone(toe) };
                chain.keepOrientation = m_enemyProfile->frontLegKeepOrientation[side];
                if (m_enemyAnimationMesh->SolveLegIK(chain, toeBefore))
                    solved = true;
            };
            plantFoot(EnemyBone::FrontUpperL, EnemyBone::FrontLowerL, EnemyBone::FrontAnkleL, EnemyBone::FrontFootL, 0);
            plantFoot(EnemyBone::FrontUpperR, EnemyBone::FrontLowerR, EnemyBone::FrontAnkleR, EnemyBone::FrontFootR, 1);
            if (solved)
                m_enemyAnimationMesh->RefreshBoneMatrices(m_enemyBoneComb);
        }
    }
    // 尾回転の間は、地面に着いた足をその場に留め、離れすぎたら踏み替える(足が床を滑らないように)
    // 溜め(尾を寄せて体をひねる)の間も、体の向きが変わるので固定する
    // 勢いよく回っている間(半回転と半回転の間の一拍を除く)は前足を浮かせ、後ろ足を軸に回る
    // 半回転の速い所では軽く跳んで、4本とも地面から離して空中で回る(足を着けたまま回すと床の上で足が回る)
    {
        float hopProgress = -1.0f;
        const bool spinning = state == enemy::MotionState::Active && m_enemies.front()->isTailSpinning() &&
            !m_enemies.front()->isTailSpinPausing();
        // 尾回転の専用モーションがあるときは、足の運び(地面に留める・跳ぶ)もクリップに入っているので使わない
        const bool spinFromClip = tailSpinClip != nullptr;
        if (m_enemyFootPlantEnabled && spinning && !enemyDead && !spinFromClip)
        {
            const Combat::EnemySpinPhase spin = Combat::EnemySpinPhaseAt(
                m_enemies.front()->getStateTime(), m_enemies.front()->getSpinState().halfTurns);
            hopProgress = Combat::EnemySpinHopProgress(spin.segmentT);
        }
        // 跳ぶ高さ(ワールドの長さ)。放物線で上がって下りる。高く跳ぶと尾を振る攻撃ではなく跳びはねに見える
        constexpr float ENEMY_SPIN_HOP_HEIGHT = 3.0f;
        m_enemyHopOffsetY = hopProgress >= 0.0f
            ? ENEMY_SPIN_HOP_HEIGHT * 4.0f * hopProgress * (1.0f - hopProgress)
            : 0.0f;
        // 叩き付けの2連では、2発目の前に体が向き直って間合いを詰め直すため、振り上げる前左の足のほかの3本を地面に留める
        // 判定が終わるまで留め、隙に入ってから元の位置へ踏み戻す。振り下ろしの最中に足を踏み戻すと、爪の動きより足の動きが目立つ
        const bool slamComboFootPlant = m_enemyFootPlantEnabled && m_enemyComboMirrored && !enemyDead &&
            state == enemy::MotionState::Active;
        ApplyEnemyFootPlant(
            (m_enemyFootPlantEnabled && tailSpinAttack && !enemyDead && !spinFromClip &&
                (state == enemy::MotionState::Windup || state == enemy::MotionState::Active)) ||
                enemyTurnFootPlant || slamComboFootPlant,
            spinning,
            hopProgress,
            enemyTurnFootPlant,
            deltaSeconds,
            slamComboFootPlant ? ENEMY_SLAM_COMBO_PLANT_MASK : ENEMY_ALL_FEET_MASK);
    }
    // 敵の静的AABBだけでは、スキニングで脚や胴が沈んだ姿勢のときに
    // 実頂点の最下点を拾えない。描画専用の接地オフセットだけを現在姿勢に
    // 合わせ、物理で使う敵のワールドSRTは変更しない
    if (!m_enemies.empty() &&
        (m_localEnemyMeshBounds.min.z != 0.0f ||
            m_localEnemyMeshBounds.max.z != 0.0f))
    {
        constexpr float enemyGroundY = -0.3f;
        constexpr float groundingSafetyMargin = 0.01f;
        // 攻撃の演出で本体を前後へ傾けているため、最下点は「ローカルZの最大値」では
        // なくなる。傾きを織り込まずに接地させると、傾けた分だけ敵が地面へ埋まる
        const Combat::EnemyPoseOffset enemyPose =
            m_enemies.front()->getAttackPoseOffset();
        const float vertexLowest =
            m_enemyAnimationMesh->GetAnimatedLowestLocalHeight(enemyPose.pitch) -
            groundingSafetyMargin;
        // 足で立たせる。一番低い頂点ではなく、4本の足(指の付け根の骨)の一番低いものを床に合わせる
        // 一番低い頂点に合わせると、尾回転や予兆で尾・首・翼が足より下へ来たときに体ごと持ち上がり、4本の足が全部浮く (記録では床から最大17)
        // 倒れた後と、登場で羽ばたいて降りてくる間は足で立っていないため、一番低い頂点に合わせる
        float lowestHeight = vertexLowest;
        m_enemyGroundSink = 0.0f;
        const bool standsOnFeet = !enemyDead && m_enemyFootClearance > 0.0f &&
            !(m_enemyIntroActive && m_enemyIntroTime < m_enemyProfile->introFallSeconds);
        // 足を留めている間に、地面に着いた足が1本も無い(全部持ち上げている)ときは、体の高さを前の更新のまま保つ
        bool holdGroundOffset = false;
        // 尾回転の専用モーションは、地面に着いた足を待機の立ち姿勢の足の高さ(床)に置いて作ってある
        // 一番低い足に合わせ直すと、持ち上げている足が一番低いときに体ごと上下するので、立ち姿勢の高さで描く
        // モーションに入る前の高さを保つと、入る前の歩きや向き直りで体が少し上がっていた分だけ、溜め・回転・隙の間ずっと4本の足が床から浮く (記録で 1.3〜2)
        // 直前の歩きなどからつないでいる間は、つなぎ途中の姿勢の足が立ち姿勢の高さに無いので、ふだんどおり一番低い足を床に合わせる
        // (つなぎ終わりはモーションの最初のコマ = 待機の立ち姿勢なので、どちらで合わせても同じ高さになる)
        const bool standOnClipGround = tailSpinClip != nullptr && m_enemyStandingGroundOffsetValid &&
            !m_enemyAttackBlendActive;
        if (standsOnFeet)
        {
            float footLowest = (std::numeric_limits<float>::max)();
            // 尾回転で足を留めている間は、体を支えるのは地面に留めた足だけ。持ち上げて運んでいる足・浮かせた前足を
            // 床に合わせると、その足が一番低いときに体ごと下がり、持ち上げたはずの足が床をこすって流れる
            // 向き直りでは使わず、IKをかける前のクリップのままの足の高さ(4本のうち一番低い足)で決める
            // 向き直りの入りは歩きから立ち姿勢へつないでいる途中で、4本の足の高さがそろっていない
            // 留めた足だけで決めると、宙にある足に合わせて体が約3.5沈み、IKをかけた後の足で決めると、
            // 一番低い足が踏み出した瞬間に次に低い足 (約2上) へ合わせ直して、体が1フレームで約2下がる (記録)
            // クリップのままの足で決めれば、足を固定しない時と同じように体の高さがなめらかに変わる
            const bool turnClipGround = m_enemyFootPlantTurnRelease && m_enemyFootPlantWeight > 0.0f;
            bool anyPlanted = false;
            if (m_enemyFootPlantWeight > 0.0f && !m_enemyFootPlantTurnRelease)
            {
                for (const EnemyPlantedFoot& planted : m_enemyPlantedFeet)
                    anyPlanted = anyPlanted || (planted.planted && planted.air <= 0.0f);
                holdGroundOffset = holdGroundOffset || (!anyPlanted && m_enemyHeldGroundOffsetValid);
            }
            for (int footIndex = 0; footIndex < 4; ++footIndex)
            {
                const EnemyBone footBone = ENEMY_FOOT_BONES[footIndex];
                const EnemyPlantedFoot& planted = m_enemyPlantedFeet[footIndex];
                if (anyPlanted && !(planted.planted && planted.air <= 0.0f))
                    continue;
                Vector3 foot{};
                if (turnClipGround && m_enemyFootClipModelValid[footIndex])
                    foot = m_enemyFootClipModel[footIndex];
                else if (!m_enemyProfile->HasBone(footBone) ||
                    !m_enemyAnimationMesh->GetBoneModelPosition(m_enemyProfile->Bone(footBone), foot))
                    continue;
                // GetAnimatedLowestLocalHeight と同じ向きの高さ(-y*sin(p) - z*cos(p))
                footLowest = std::min(footLowest,
                    -foot.y * std::sin(enemyPose.pitch) - foot.z * std::cos(enemyPose.pitch));
            }
            if (footLowest < (std::numeric_limits<float>::max)())
            {
                // 骨は足の裏より m_enemyFootClearance だけ上にある(立ち姿勢で測った値)
                lowestHeight = footLowest - m_enemyFootClearance - groundingSafetyMargin;
                // 足で立たせると、足より下へ来た部位(爪の先・尾など)は床へ入る
                // 爪の先が少し入る程度は見えないが、深く入ると突き抜けて見えるので、
                // ENEMY_MAX_GROUND_SINK を超える分だけは体を持ち上げる(浮く量はそれより小さく抑えられる)
                lowestHeight = std::min(lowestHeight, vertexLowest + ENEMY_MAX_GROUND_SINK / m_enemyModelScale);
                // 床より下へ入った頂点の深さ(ワールドの長さ。撮影の記録で確かめる)
                m_enemyGroundSink = std::max(0.0f, (lowestHeight - vertexLowest) * m_enemyModelScale);
                if (!m_captureDir.empty())
                    m_enemyGroundSinkBone = m_enemyAnimationMesh->GetLastLowestBoneName();
            }
        }
        float groundOffsetY = standOnClipGround
            ? m_enemyStandingGroundOffsetY
            : holdGroundOffset
            ? m_enemyHeldGroundOffsetY
            : enemyGroundY - lowestHeight * m_enemyModelScale;
        // 走り(Wyvern の Run)は、1歩ごとに4本の足が全部宙に浮く瞬間(跳ぶ間)がある
        // 一番低い足を床に合わせると、跳んでいる間も体を床まで引き下ろすので、着く足が替わるたびに
        // 体が1フレームで5〜7上下し、突進・近づく走りががくがくして見えた(記録で後ろ足が1フレームに20跳ねた)
        // 走りのクリップの足は、床に着いている間は待機と同じ高さにあるので、走っている間は
        // 立ち姿勢の高さ(クリップの高さ)より下へは引き下ろさない(足が床へ入る向きにだけ持ち上げる)
        // 歩き↔走りのつなぎで切り替えの段が出ないよう、効き目は0.2秒かけて出し入れする
        {
            const bool runClipNow = standsOnFeet && m_enemyStandingGroundOffsetValid &&
                m_enemyRunAnimation != nullptr && animation == m_enemyRunAnimation;
            const float step = std::max(deltaSeconds, 0.0f) / 0.2f;
            m_enemyRunGroundWeight = std::clamp(
                m_enemyRunGroundWeight + (runClipNow ? step : -step), 0.0f, 1.0f);
            if (!standOnClipGround && !holdGroundOffset && m_enemyRunGroundWeight > 0.0f)
                groundOffsetY += m_enemyRunGroundWeight *
                    std::max(0.0f, m_enemyStandingGroundOffsetY - groundOffsetY);
        }
        m_enemyHeldGroundOffsetY = groundOffsetY;
        m_enemyHeldGroundOffsetValid = true;
        // 尾回転で跳んでいる間は、その分だけ体を持ち上げる(保つ高さには含めない)
        const float visualGroundOffsetY = groundOffsetY + m_enemyHopOffsetY;
        for (const auto& enemyObject : m_enemies)
        {
            if (enemyObject)
                enemyObject->setVisualGroundOffsetY(visualGroundOffsetY);
        }
    }
    // 画面に描く体の向き(後ろ脚の付け根の左右を結ぶ線)を控える。尾回転を途中で抜けたときに物理の向きを合わせるのに使う
    {
        Vector3 hipL{}, hipR{};
        m_enemyLastHipHeadingValid = GetEnemyBoneWorld(EnemyBone::BackUpperL, hipL) &&
            GetEnemyBoneWorld(EnemyBone::BackUpperR, hipR) &&
            (std::abs(hipR.x - hipL.x) + std::abs(hipR.z - hipL.z)) > 0.001f;
        if (m_enemyLastHipHeadingValid)
        {
            m_enemyLastHipHeading = std::atan2(hipR.x - hipL.x, hipR.z - hipL.z);
            // 溜めの間は描く向き = 物理の向きで、クリップもほぼ立ち姿勢なので、ここで差を測っておく
            if (tailSpinAttack && state == enemy::MotionState::Windup)
            {
                float offset = m_enemyLastHipHeading - m_enemies.front()->getSRT().rot.y;
                while (offset > PI) offset -= PI * 2.0f;
                while (offset < -PI) offset += PI * 2.0f;
                m_enemySpinHeadingOffset = offset;
                m_enemySpinHeadingOffsetValid = true;
            }
        }
    }
    m_enemyBoneComb.Update();
    MeasureEnemyFootSlide(deltaSeconds);
    UpdateEnemyMouthPosition();
    UpdateEnemyDrool(deltaSeconds);
    if (blendedIntroThisUpdate)
    {
        // ブレンド中はWalkの先頭姿勢を維持し、完了後に通常のキー送りへ戻す
        m_enemyAnimationFrame = 0;
        m_enemyAnimationTick = 0.0f;
    }
    else if (holdRecoveryPose)
    {
        m_enemyAnimationFrame = recoveryPoseFrame + 1;
        m_enemyAnimationTick = 0.0f;
    }
    else
    {
        // 攻撃中は再生位置をクリップの時間から直接決めているので、ここでは進めない
        // 立ち姿勢も最初の姿勢で止めておく
        // 倒れるクリップも再生位置を時間から決めているので同じ
        if (clipDrivenAttack || (holdStandingPose && !loopIdle) || enemyDead)
            return;
        // 尾回転の一拍(半回転と半回転の間)では脚も止める
        // 体が回っていないのに歩きのキーだけ進むと、その場で足踏みして見える
        if (!m_enemies.empty() && m_enemies.front()->isTailSpinPausing())
            return;
        if (timeDrivenClip)
            return;
        // 更新の回数ではなく経過時間でキーを進め、フレームレートが違う環境でもアニメーションの速さを変えない
        // framesPerKey は 60Hz で調整した値のため、60Hz での更新回数として秒へ直して使う
        float keysPerUpdate = deltaSeconds * 60.0f / static_cast<float>(framesPerKey);
        const bool locomotionClip = animation != nullptr &&
            (animation == m_enemyWalkAnimation || animation == m_enemyRunAnimation ||
             animation == m_enemyWeakWalkAnimation);
        const float clipGroundSpeed =
            animation == m_enemyRunAnimation ? m_enemyProfile->runGroundSpeed :
            animation == m_enemyWeakWalkAnimation ? m_enemyProfile->weakWalkGroundSpeed :
            m_enemyProfile->walkGroundSpeed;
        if (locomotionClip && clipGroundSpeed > 0.0f && animation->mDuration > 0.0)
        {
            // 地面に着いた足が流れる速さ(クリップを測った値 × 拡大率)が、実際に動いている速さと
            // 同じになるように再生の速さを決める(足が地面を滑らないように)
            // その場で向き直る・尾を回すときは体がほとんど進まないので、決め打ちの速さで脚を動かす
            // (Cethiel の値 framesPerKey=10 を1倍として、同じ割合で速くする)
            const float worldGroundSpeed = clipGroundSpeed * m_enemyModelScale;
            float playbackRate = 10.0f / static_cast<float>(framesPerKey);
            if (state != enemy::MotionState::Turn && !m_enemies.front()->isTailSpinning() &&
                worldGroundSpeed > 0.0f)
            {
                playbackRate = m_enemyLocomotionSpeed / worldGroundSpeed;
            }
            // 下限は低めにする。歩きながら止まる間、脚も体と一緒にゆっくりになっていく(下限0.6だと足が前へ滑った)
            playbackRate = std::clamp(playbackRate, 0.25f, 3.0f);
            const double ticksPerSecond = animation->mTicksPerSecond > 0.0 ? animation->mTicksPerSecond : 30.0;
            // FBX のクリップは1ティック1キー(30fps)
            const float keysPerSecond = static_cast<float>(ticksPerSecond);
            keysPerUpdate = deltaSeconds * keysPerSecond * playbackRate;
        }
        const bool turnClip = animation != nullptr &&
            (animation == m_enemyTurnLeftAnimation || animation == m_enemyTurnRightAnimation);
        if (turnClip)
        {
            // 踏み替えは、体が実際に回っている速さに合わせて足を運ぶ
            // 尾回転は1回の半回転が0.42秒と速いので上限まで速く踏む(それでも足は追いつかず、軸足で回って見える)
            const float degreesPerSecond = std::abs(m_enemyYawRate) * (180.0f / PI);
            // 3倍では脚がばたついて見えた(足を掻き回しているだけで、踏んで回っているように見えない)
            const float playbackRate = m_enemies.front()->isTailSpinning()
                ? 2.0f
                : std::clamp(degreesPerSecond / std::max(1.0f, m_enemyProfile->turnClipDegreesPerSecond), 0.7f, 2.2f);
            const double ticksPerSecond = animation->mTicksPerSecond > 0.0 ? animation->mTicksPerSecond : 30.0;
            keysPerUpdate = deltaSeconds * static_cast<float>(ticksPerSecond) * playbackRate;
        }
        else if (loopIdle)
        {
            // 待機は等速で流す(息づかい・首と尾の揺れ)
            const double ticksPerSecond = animation->mTicksPerSecond > 0.0 ? animation->mTicksPerSecond : 30.0;
            keysPerUpdate = deltaSeconds * static_cast<float>(ticksPerSecond);
        }
        // 後ろへ下がっている間は、歩き・走りのクリップを逆に流す
        // 前へ歩く脚のまま後ろへ動くと、足が地面を前へ滑る(ムーンウォークのように見える)
        const bool playBackward = locomotionClip &&
            m_enemyForwardSpeed < -0.25f * m_enemyLocomotionSpeed && m_enemyForwardSpeed < -1.0f;
        if (playBackward)
        {
            m_enemyAnimationTick -= keysPerUpdate;
            while (m_enemyAnimationTick < 0.0f)
            {
                m_enemyAnimationTick += 1.0f;
                --m_enemyAnimationFrame;
            }
            // コマ番号は0より下を読めないので、1周分足して周回させる
            const int keyCount = static_cast<int>(EnemyClipKeyCount(animation));
            if (m_enemyAnimationFrame < 0 && keyCount > 0)
                m_enemyAnimationFrame += keyCount * (1 + (-m_enemyAnimationFrame) / keyCount);
        }
        else
        {
            m_enemyAnimationTick += keysPerUpdate;
            while (m_enemyAnimationTick >= 1.0f)
            {
                m_enemyAnimationTick -= 1.0f;
                ++m_enemyAnimationFrame;
            }
        }
    }
}

//----------------------------------------------------------------------------
//! クリップのキーの数 (回転のキーが一番多いチャンネルの数) を返す
//----------------------------------------------------------------------------
unsigned int GameScene::EnemyClipKeyCount(const aiAnimation* clip)
{
    if (clip == nullptr)
        return 0;
    unsigned int keyCount = 0;
    for (unsigned int channelIndex = 0; channelIndex < clip->mNumChannels; ++channelIndex)
    {
        const aiNodeAnim* channel = clip->mChannels[channelIndex];
        if (channel == nullptr)
            continue;
        keyCount = std::max(keyCount, channel->mNumRotationKeys);
    }
    return keyCount;
}

//----------------------------------------------------------------------------
//! 待機の最初のコマで、足の骨から足の裏までの厚みと、立ち姿勢を床に置く持ち上げ量を測る
//----------------------------------------------------------------------------
void GameScene::MeasureEnemyFootClearance()
{
    m_enemyFootClearance = 0.0f;
    if (!m_enemyAnimationMesh || m_enemyIdleAnimation == nullptr)
        return;
    // 待機の最初のコマは4本の足がすべて地面に着いた立ち姿勢。このときの
    // 「足の骨の一番低いもの」と「一番低い頂点(足の裏)」の差が、骨から足の裏までの厚み
    m_enemyAnimationMesh->SetCurentAnimation(m_enemyIdleAnimation);
    int frame = 0;
    m_enemyAnimationMesh->Update(m_enemyBoneComb, frame, 0.0f, true);
    float footLowest = (std::numeric_limits<float>::max)();
    for (const EnemyBone footBone : ENEMY_FOOT_BONES)
    {
        Vector3 foot{};
        if (m_enemyProfile->HasBone(footBone) &&
            m_enemyAnimationMesh->GetBoneModelPosition(m_enemyProfile->Bone(footBone), foot))
        {
            footLowest = std::min(footLowest, -foot.z); // 傾きなしの高さ
        }
    }
    // 立ち姿勢の一番低い頂点(足の裏)を床に置く持ち上げ量。接地の計算(UpdateEnemyAnimation)と同じ式
    {
        constexpr float enemyGroundY = -0.3f;
        constexpr float groundingSafetyMargin = 0.01f;
        m_enemyStandingGroundOffsetY = enemyGroundY -
            (m_enemyAnimationMesh->GetAnimatedLowestLocalHeight(0.0f) - groundingSafetyMargin) * m_enemyModelScale;
        m_enemyStandingGroundOffsetValid = true;
    }
    if (footLowest == (std::numeric_limits<float>::max)())
        return;
    const float clearance = footLowest - m_enemyAnimationMesh->GetAnimatedLowestLocalHeight(0.0f);
    // 骨が足の裏より下にあるモデルと測れないモデルは、足で立たせず一番低い頂点で接地させる
    if (clearance > 0.0f)
        m_enemyFootClearance = clearance;
    LogStartup(("game: enemy foot clearance " + std::to_string(clearance)).c_str());
}

//----------------------------------------------------------------------------
//! 首と尾の二次的な動きと息づかいを求めて構えに足す
//----------------------------------------------------------------------------
void GameScene::AddEnemySecondaryMotion(Combat::EnemyTellPose& tell, float deltaSeconds)
{
    if (m_enemies.empty() || !m_enemies.front() || !m_player)
        return;
    const enemy& e = *m_enemies.front();
    const enemy::MotionState state = e.getMotionState();
    const float dt = std::clamp(deltaSeconds, 0.0f, 0.05f);

    // 効かせる場面: 歩いている・向き直っている・様子を見ている間と、隙の後半(攻撃の形が戻ってから)
    // 攻撃の予兆・判定・咆哮・怯み・倒れた後は、構えやクリップの形を崩さないよう効かせない
    const bool allowed = !m_enemyIntroActive && m_battleFinish == BattleFinish::None &&
        (state == enemy::MotionState::Approach || state == enemy::MotionState::Circle ||
         state == enemy::MotionState::Retreat || state == enemy::MotionState::Turn ||
         (state == enemy::MotionState::Recovery && e.getStateTime() >= 0.35f && !e.isChargeStunned()));
    const float weightTarget = allowed ? 1.0f : 0.0f;
    // 入りも抜けも0.25秒ほどかけて、構えとの間でつなぐ
    m_enemySecondaryWeight += std::clamp(weightTarget - m_enemySecondaryWeight, -dt * 4.0f, dt * 4.0f);

    //---- 首はハンターを目で追う ----
    // ハンターがいる向きと体の正面の差(左が正。enemy::angleToTarget と同じ向きの取り方)
    // 首だけで追える範囲(約50度)を超えた分は、体の向き直りに任せる
    const Vector3 enemyPos = e.getSRT().pos;
    const Vector3 playerPos = m_player->getSRT().pos;
    float lookError = std::atan2(-(playerPos.x - enemyPos.x), -(playerPos.z - enemyPos.z)) - e.getSRT().rot.y;
    while (lookError > PI) lookError -= PI * 2.0f;
    while (lookError < -PI) lookError += PI * 2.0f;
    constexpr float LOOK_GAIN = 0.75f;
    constexpr float LOOK_LIMIT = 0.85f;
    // 首と尾の左右は、どちらも正でモデルの +X(左)へ振れる(尾回転の構えと同じ向き)
    const float lookTarget = std::clamp(-lookError * LOOK_GAIN, -LOOK_LIMIT, LOOK_LIMIT);
    // 目で追う速さ。速すぎると首がカクつき、遅すぎると見ていないように見える
    m_enemyLookYaw += (lookTarget - m_enemyLookYaw) * std::clamp(dt * 4.5f, 0.0f, 1.0f);

    //---- 尾は体の回転に遅れてついてくる ----
    // 体が左へ回ると、尾は慣性で取り残されて回る内側へしなる。回るのを止めると、勢いで振り戻ってから落ち着く
    // 根元(tailYaw)は少し減衰の強いばね、先(tailWhip)は根元を追いかけるもう1段のばね
    constexpr float TAIL_GAIN = 0.32f;
    constexpr float TAIL_LIMIT = 0.75f;
    const float tailTarget = std::clamp(-m_enemyYawRate * TAIL_GAIN, -TAIL_LIMIT, TAIL_LIMIT);
    const auto spring = [dt](float& value, float& velocity, float target, float frequency, float damping)
    {
        const float accel = frequency * frequency * (target - value) - 2.0f * damping * frequency * velocity;
        velocity += accel * dt;
        value += velocity * dt;
    };
    spring(m_enemyTailLag, m_enemyTailLagVelocity, tailTarget, 7.0f, 0.55f);
    spring(m_enemyTailTip, m_enemyTailTipVelocity, m_enemyTailLag, 5.0f, 0.35f);

    // その場で向き直る間は尾を持ち上げる。踏み替えのクリップは尾を地面すれすれへ下ろしていて、
    // 回る勢いで尾がしなると床を突き抜け、それに合わせて体ごと浮く (撮影の記録で最大約20)
    const float turnTailTarget = state == enemy::MotionState::Turn ? 0.55f : 0.0f;
    m_enemyTurnTailLift += (turnTailTarget - m_enemyTurnTailLift) * std::clamp(dt * 5.0f, 0.0f, 1.0f);
    tell.tailLift += m_enemyTurnTailLift;

    const float w = m_enemySecondaryWeight;
    tell.neckYaw += m_enemyLookYaw * w;
    tell.tailYaw += m_enemyTailLag * w;
    // 先は根元より遅れて大きくしなる
    tell.tailWhip += (m_enemyTailTip - m_enemyTailLag) * 1.6f * w + m_enemyTailLag * 0.4f * w;

    // 尾が壁に触れている間は、壁から離れる向きへ曲げる(PushEnemyBodyOutOfWalls が量を決める)
    // 攻撃の構えの間も効かせる(尾を振る技でも、壁に当たった尾が体ごと押して床を滑らせないように)
    // 離れたら少しずつまっすぐへ戻す。すぐ戻すと、また壁に触れて曲がるのを繰り返して尾が震える
    if (!m_enemyTailTouchingWall)
    {
        const float relax = dt * 0.8f;
        m_enemyTailWallBend = std::clamp(0.0f, m_enemyTailWallBend - relax, m_enemyTailWallBend + relax);
    }
    tell.tailYaw += m_enemyTailWallBend;

    //---- 止まっていても生きて見えるように息づかいを足す ----
    // Wyvern の待機クリップは首と尾が少し揺れるだけで、腰の高さは1コマも変わらない
    // 止まっている間に息をしていないと置物に見えるので、胸の上下・首の上げ下げ・口の開け閉めを足す
    // 疲れているほど(体力が減る・攻撃した直後・走った直後)、息は速く大きく、口を開けて喘ぐ
    // 攻撃の予兆・判定・咆哮の間は止める(構えの形を崩さないため)
    // 予兆の間も息は止めない (止めると、溜めの1秒あまり体が固まって見える)。ただし構えの形を崩さないよう
    // 4割に弱め、口の開け閉めは足さない(火球の「口を開ける」合図と紛れるため)
    // 尾回転の一拍(半回転と半回転の間)も、立ち止まってハンターを見ているので息をする
    const bool spinPause = e.isTailSpinPausing();
    const bool breathAllowed = !m_enemyIntroActive &&
        (state != enemy::MotionState::Active || spinPause) && state != enemy::MotionState::Threat &&
        state != enemy::MotionState::Roar && state != enemy::MotionState::Dead;
    const float breathTarget = !breathAllowed ? 0.0f :
        (state == enemy::MotionState::Windup ? 0.4f : spinPause ? 0.6f : 1.0f);
    m_enemyBreathWeight += std::clamp(breathTarget - m_enemyBreathWeight, -dt * 3.0f, dt * 3.0f);
    const float jawWeight = state == enemy::MotionState::Windup ? 0.0f : 1.0f;
    // 息の上がり具合。攻撃を振る・突進する・走ると上がり、休むと3〜4秒で戻る
    const bool exerting = state == enemy::MotionState::Active ||
        m_enemyLocomotionSpeed > m_enemyProfile->runGroundSpeed * m_enemyModelScale * 0.6f;
    m_enemyExertion = std::clamp(m_enemyExertion + (exerting ? dt * 0.9f : -dt * 0.28f), 0.0f, 1.0f);
    const Combat::EnemyCondition condition = e.getCondition();
    // 胸の上下は、元気なときでも遠目に分かる大きさにする。0.045 では止まって見える
    float breathRate = 0.30f;   // 1秒あたりの呼吸の回数
    float heaveAmplitude = 0.085f;
    float neckAmplitude = 0.08f;
    float jawBase = 0.0f;
    float jawPant = 0.03f;
    float headHang = 0.0f;
    if (condition == Combat::EnemyCondition::Tired)
    {
        breathRate = 0.55f; heaveAmplitude = 0.12f; neckAmplitude = 0.12f;
        jawBase = 0.10f; jawPant = 0.14f; headHang = -0.06f;
    }
    else if (condition == Combat::EnemyCondition::Dying)
    {
        breathRate = 0.80f; heaveAmplitude = 0.15f; neckAmplitude = 0.15f;
        jawBase = 0.20f; jawPant = 0.18f; headHang = -0.14f;
    }
    if (e.isEnraged())
    {
        // 怒っている間は荒く速い鼻息(口は少し開けて牙を見せる)
        breathRate *= 1.3f;
        jawBase += 0.05f;
    }
    breathRate *= 1.0f + 0.9f * m_enemyExertion;
    heaveAmplitude *= 1.0f + 0.5f * m_enemyExertion;
    jawPant += 0.16f * m_enemyExertion;
    m_enemyBreathPhase = std::fmod(m_enemyBreathPhase + breathRate * dt, 1.0f);
    // 吸う(4割の時間で胸が上がる)・吐く(6割で下がる)。吸い終わりと吐き終わりは止まって見えるよう滑らかに
    const auto smooth = [](float t) { t = std::clamp(t, 0.0f, 1.0f); return t * t * (3.0f - 2.0f * t); };
    const float inhale = m_enemyBreathPhase < 0.4f
        ? smooth(m_enemyBreathPhase / 0.4f)
        : 1.0f - smooth((m_enemyBreathPhase - 0.4f) / 0.6f);
    m_enemyInhale = inhale;

    //---- 止まる・動き出すときの重さを胸の傾きで見せる ----
    // 減速すると胸が前へのめり、加速すると後ろへ残る。止まった後に少し揺れ戻して落ち着く
    if (dt > 0.0001f)
    {
        const float forwardAccel = (m_enemyForwardSpeed - m_enemyPreviousForwardSpeed) / dt;
        const float leanTarget = std::clamp(forwardAccel * 0.00035f, -0.07f, 0.07f);
        spring(m_enemyBrakeLean, m_enemyBrakeLeanVelocity, leanTarget, 6.0f, 0.40f);
    }
    m_enemyPreviousForwardSpeed = m_enemyForwardSpeed;

    const float bw = m_enemyBreathWeight;
    // 前足は体の真下でほぼ伸びて立っているので、胸を持ち上げる側は大きくできない(脚のIKが届かず前足が浮く)
    // 上下の幅を広げた分は、吐いて胸が沈む側(前足の肘が曲がる側)へ多く振る
    tell.chestHeave += (heaveAmplitude * (inhale - 0.55f) + m_enemyBrakeLean) * bw;
    tell.neckPitch += (neckAmplitude * (inhale - 0.5f) + headHang) * bw;
    // 吐くときに口が開く。疲れているほど大きく開けて喘ぐ
    tell.jawOpen += (jawBase + jawPant * (1.0f - inhale)) * bw * jawWeight;
}

//----------------------------------------------------------------------------
//! 疲れて喘いでいる間、口の中に張るよだれの糸と、口の脇から垂れる糸を出す
//----------------------------------------------------------------------------
void GameScene::UpdateEnemyDrool(float deltaSeconds)
{
    if (m_enemies.empty() || !m_enemies.front() || deltaSeconds <= 0.0f)
        return;
    const enemy& e = *m_enemies.front();
    // 糸の端は口の縁に付いて動くため、新しく出さないときも縁の位置は毎回渡す
    // 口の縁が求められないモデルは、よだれを出さない
    const float scale = Combat::EnemyReachScale();
    if (m_enemyLipValid)
        m_enemyDrool.SetMouth(m_enemyLowerLip, m_enemyUpperLip);
    // 出ている糸は、頭がどう動いても毎フレーム進める (端が縁に付いたまま揺れ、切れたしずくは勢いのまま落ちる)
    m_enemyDrool.Update(deltaSeconds);
    if (!m_enemyLipValid)
        return;

    // 疲れて口を開けて喘いでいる間だけ、よだれが出る。攻撃の構えや咆哮の最中は出さない
    const Combat::EnemyCondition condition = e.getCondition();
    const bool tired = condition != Combat::EnemyCondition::Healthy || m_enemyExertion > 0.55f;
    if (!tired || m_enemyBreathWeight < 0.5f)
    {
        // 喘ぐのをやめて口を攻撃に使うときは、口の中の糸を切る (火球を溜める口の中に糸が残らないようにする)
        m_enemyDrool.BreakWebs();
        m_enemyDroolTimer = 0.0f;
        m_enemyDroolWebTimer = 0.0f;
        return;
    }
    const bool dying = condition == Combat::EnemyCondition::Dying;
    const bool weary = condition == Combat::EnemyCondition::Tired;

    // 口の中の糸。上あごと下あごの間に、疲れているほど多く張る。切れたら少し間を置いて張り直す
    const int webTarget = dying ? 4 : (weary ? 3 : 2);
    m_enemyDroolWebTimer -= deltaSeconds;
    if (m_enemyDroolWebTimer <= 0.0f && m_enemyDrool.GetWebCount() < webTarget)
    {
        m_droolJitter = std::fmod(m_droolJitter * 1.618f + 0.381f, 1.0f);
        m_enemyDroolWebTimer = 0.25f + 0.5f * m_droolJitter;
        m_enemyDrool.SpawnWeb((0.9f + 0.4f * m_droolJitter) * scale);
    }

    // 口の脇から垂れる糸。1本が垂れて切れるまで 1〜2 秒かかるため、間隔は長めにする
    // 瀕死ほど頻繁に垂れる。揺らぎを入れて規則的に見えないようにする
    m_enemyDroolTimer -= deltaSeconds;
    if (m_enemyDroolTimer > 0.0f)
        return;
    const float interval = dying ? 1.0f : (weary ? 1.6f : 2.4f);
    m_droolJitter = std::fmod(m_droolJitter * 1.618f + 0.381f, 1.0f);
    m_enemyDroolTimer = interval * (0.6f + 0.8f * m_droolJitter);
    m_enemyDrool.SpawnHanging((0.9f + 0.5f * m_droolJitter) * scale, ARENA_FLOOR_TOP_Y);
}

//----------------------------------------------------------------------------
//! 影・闘技場・キャラクター・エフェクト・画面表示を描く
//----------------------------------------------------------------------------
void GameScene::draw(uint64_t deltatime)
{
    if (m_flightActive)
    {
        DrawDragonFlight();
        CaptureFrameIfRequested();
        return;
    }
    // 影の生成は本描画より先に行う
    // ライトから見た深度を作ってから、通常のカメラで描き直す2パス構成
    // 影パス用のシェーダーはライトのビュー射影行列を専用の定数バッファ(b7)から
    // 直接読むため、カメラのビュー・射影行列は触らずに済んでいる
    { PROFILE_SCOPE("影"); RenderShadowMap(); }

    m_camera.Draw();
    // 闘技場の壁の上に見える空を、飛来の場面と同じ夕焼けにする
    // 空を描かないと画面を消す色の青がそのまま見え、飛来の場面の夕焼けの直後に空の色が変わる
    { PROFILE_SCOPE("空"); m_flightBackdrop.DrawSky(m_camera.GetPosition()); }

    // 古い物理のデバッグ表示で、ローカル軸の X・Y・Z を描く色
    Color axiscol[3] = {
        Color(1, 0, 0, 1), 
        Color(0, 1, 0, 1),
        Color(0, 1, 1, 1)
    };

    if (m_drawLegacyPhysicsDebug)
    {
        for (int cnt = 0; cnt < m_segments.size(); cnt++)
        {
            Matrix4x4 worldmtx = Matrix4x4::Identity;
            m_segments[cnt]->SetWidth(3);
            m_segments[cnt]->Draw(worldmtx, Color(0,0,0,1));
        }

        // プレイヤーの向きを確かめるため、拡大率を除いたプレイヤーの変換でローカル軸を描く
        for (int cnt=0;cnt<m_segments.size();cnt++)
        {
            SRT srt = m_player->getSRT();
            Matrix4x4 localmtx{};
            srt.scale = Vector3(1, 1, 1);
            localmtx = srt.GetMatrix();
            m_segments[cnt]->SetWidth(3);
            m_segments[cnt]->Draw(localmtx, axiscol[cnt]);
        }
    }

    // 闘技場の外の地面。床より十分下に置いてあり、闘技場の内側では床に隠れる
    { PROFILE_SCOPE("外の地面"); m_outskirts.Draw(); }

    // 床と外周の壁は見た目だけで、当たり判定の平面は m_walls と同じ変換で別に持つ
    // 床の大きさと高さは初期化のときに決める
    { PROFILE_SCOPE("床"); m_arenaFloor.Draw(); }

    Renderer::DisableCulling(false);
    if (m_arenaStoneWall.IsReady())
    {
        // 胸壁の付いた石の城壁(Poly Haven「Modular Fort 01」のモデルを16枚並べたもの)
        PROFILE_SCOPE("城壁");
        m_arenaStoneWall.Draw();
    }
    else
    {
        // 石のテクスチャが読めなかったときは、一色の箱で描く
        m_arenaWallVisual.SetSize(ARENA_WALL_WIDTH, ARENA_WALL_HEIGHT, ARENA_WALL_DEPTH);
        m_arenaWallCapVisual.SetSize(ARENA_WALL_WIDTH + 6.0f, 8.0f, ARENA_WALL_DEPTH + 8.0f);
        for (const auto& arenaWall : m_walls)
        {
            SRT wallSrt = arenaWall->getSRT();
            // 壁は全周を同じ色で見せるため、照明による面ごとの明暗を付けない
            m_arenaWallVisual.DrawUnlit(wallSrt, ARENA_WALL_COLOR);
            wallSrt.pos.y = ARENA_WALL_HEIGHT + 4.0f;
            m_arenaWallCapVisual.DrawUnlit(wallSrt, ARENA_WALL_COLOR);
        }
    }
    Renderer::DisableCulling(true);

    {
        PROFILE_SCOPE("プレイヤーの描画");
        SRT srt = m_player->getRenderSRT();
        Matrix4x4 worldmtx{};
        worldmtx = srt.GetMatrix();
        Renderer::SetWorldMatrix(&worldmtx);

        ShaderManager::Get<CShader>("Shader3DSkin")->SetGPU();
        m_playerBoneComb.Update();
        m_playerBoneComb.SetGPU();
        // ジャスト回避が決まった瞬間の光。出だしを最も強くし、残り時間の2乗で素早く引かせる
        // 長く残すと被弾のフラッシュと紛れるため、「一瞬光った」と分かる長さに留める
        if (m_justDodgeFlashTime > 0.0f && m_justDodgeFlashSeconds > 0.0f)
        {
            const float t = std::clamp(m_justDodgeFlashTime / m_justDodgeFlashSeconds, 0.0f, 1.0f);
            Renderer::SetCharacterTint(Vector4(
                m_justDodgeCueColor[0], m_justDodgeCueColor[1], m_justDodgeCueColor[2],
                t * t * m_justDodgeFlashStrength));
        }
        m_playerAnimationMesh->Draw();
        // 他の描画へ影響しないよう必ず戻す
        Renderer::SetCharacterTint(Vector4(0.0f, 0.0f, 0.0f, 0.0f));
    }

    for (auto& e : m_enemies) {
        PROFILE_SCOPE("敵の描画");
        SRT srt = e->getRenderSRT();
        Matrix4x4 worldmtx{};
        worldmtx = srt.GetMatrix();
        Renderer::SetWorldMatrix(&worldmtx);

        ShaderManager::Get<CShader>("Shader3DSkin")->SetGPU();
        m_enemyBoneComb.SetGPU();

        // 被弾フラッシュ。短時間だけ発光させ、命中した瞬間を分かりやすくする
        if (m_enemyHitFlashTime > 0.0f)
        {
            const float intensity = std::clamp(m_enemyHitFlashTime / 0.12f, 0.0f, 1.0f);
            // 強くしすぎると敵全体が金色に塗り潰され、姿勢も予兆も読めなくなる
            // 「一瞬光った」と分かる程度に留める
            Renderer::SetCharacterTint(
                Vector4(1.0f, 0.85f, 0.55f, intensity * 0.16f));
        }
        // 翼の膜は1枚の面でできていて、裏面カリングが有効だと裏から見たときに消えるため、両面を描く
        Renderer::DisableCulling(false);
        m_enemyAnimationMesh->Draw();
        // 他の描画へ影響しないよう必ず戻す
        Renderer::DisableCulling(true);
        Renderer::SetCharacterTint(Vector4(0.0f, 0.0f, 0.0f, 0.0f));
    }

    // キャラクターのブラー。ここより後に描く剣の軌跡・火花・UIはぼけない
    { PROFILE_SCOPE("モーションブラー"); RenderCharacterMotionBlur(); }

    // ここから火球までのエフェクトは、光の分を別の画像へも書き出し、最後にぼかして画面へ足す
    { PROFILE_SCOPE("光のにじみ(準備)"); EffectGlow::Get().BeginEffects(); }
    // 剣の軌跡は半透明なので、キャラクターを描いた後に重ねる
    // 色は金色寄りにする。白に近い色は、明るい灰色のマス目の床に溶けてほとんど見えない
    // 反撃の受付中と反撃の攻撃中は、ジャスト回避の合図と同じ青へ寄せ、「この一振りで崩せる」と見せる
    {
        PROFILE_SCOPE("剣の軌跡");
        const Color normalTrail(1.0f, 0.78f, 0.30f, 1.0f);
        const Color counterTrail(m_justDodgeCueColor[0], m_justDodgeCueColor[1], m_justDodgeCueColor[2], 1.0f);
        m_playerWeaponTrail.Draw(Fx::Lerp(normalTrail, counterTrail, m_counterSwordGlow));
    }
    { PROFILE_SCOPE("反撃の剣の光"); DrawCounterSwordGlow(); }
    // 命中の火花と閃光。カメラへ正対させるためビュー行列を渡す
    // 色は火花側が寿命に応じて白熱→橙→赤と変えるので、ここでは指定しない
    { PROFILE_SCOPE("火花・閃光"); m_hitEffect.Draw(m_camera.GetViewMatrix()); }
    // 敵の攻撃の通り道。剣の軌跡(金色)と見分けられ、明るい灰色の床にも溶けない赤寄りの色にする
    // 白っぽい色は床に溶けて見えにくい
    const Color enemyTrailColor(0.95f, 0.30f, 0.18f, 0.65f);
    { PROFILE_SCOPE("敵の軌跡(尾)"); m_enemyTailTrail.Draw(enemyTrailColor); }
    { PROFILE_SCOPE("敵の軌跡(頭)"); m_enemyHeadTrail.Draw(enemyTrailColor); }
    // 土煙・地面の衝撃の輪・咆哮の衝撃波。半透明なので、加算合成の炎より先に描く
    { PROFILE_SCOPE("土煙・衝撃波"); m_enemyMotionFx.Draw(m_camera.GetViewMatrix()); }
    // よだれ。濡れて透けた糸で、光らないため加算合成の炎より先に描く
    { PROFILE_SCOPE("よだれ"); m_enemyDrool.Draw(m_camera.GetViewMatrix(), m_camera.GetProjMatrix(), static_cast<float>(Application::GetHeight())); }
    // 敵の火球と、吐く前に口に溜まる火。火花と同じく加算合成で、キャラクターの後に重ねる
    { PROFILE_SCOPE("火球"); m_enemyFireball.Draw(m_camera.GetViewMatrix()); }
    { PROFILE_SCOPE("光のにじみ(合成)"); EffectGlow::Get().EndEffects(); }
    // 咆哮の声の圧。3D の画面とエフェクトをまとめて歪ませる。HUD は歪ませない
    if (m_roarDistortion.IsActive())
    {
        PROFILE_SCOPE("咆哮の歪み");
        // 口の画面上の位置 (UV)。口が見えていなければ画面の中心から広げる
        float centerU = 0.5f;
        float centerV = 0.5f;
        bool mouthVisible = false;
        if (m_enemyMouthValid)
        {
            const DirectX::XMVECTOR projected = DirectX::XMVector3Project(
                DirectX::XMVectorSet(m_enemyMouthPosition.x, m_enemyMouthPosition.y, m_enemyMouthPosition.z, 1.0f),
                0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 1.0f,
                m_camera.GetProjMatrix(), m_camera.GetViewMatrix(), Matrix4x4::Identity);
            const float depth = DirectX::XMVectorGetZ(projected);
            if (depth >= 0.0f && depth <= 1.0f)
            {
                // 画面の外にある口からも輪が入ってくるよう、少しだけ外まで許す
                centerU = std::clamp(DirectX::XMVectorGetX(projected), -0.3f, 1.3f);
                centerV = std::clamp(DirectX::XMVectorGetY(projected), -0.3f, 1.3f);
                mouthVisible = true;
            }
        }
        m_roarDistortion.Apply(centerU, centerV, mouthVisible);
    }
    // タイムラインエディターを開いている間は、エディターの3D表示(剣先の通り道・剣の箱)だけを出す
    DrawTimelineEditor3D();
    if (m_drawAttackCollisionDebug && !m_enemyIntroActive && !m_timelineEditor.IsOpen())
    {
        const auto& collision = m_combat.GetCollisionDebugState();
        const bool showSwordSweep = collision.swordTransformValid &&
            m_combat.IsPlayerAttackActive();
        if (m_drawAttackCollisionXray)
            Renderer::SetDepthEnable(false);

        // 部位ごとの判定。受ける形は常に、攻撃する形は敵の判定が出ている間だけ描く
        // 当たった部位は赤く太く描く。剣の判定は構えているだけでも毎フレーム計算しているので、
        // 敵の部位を赤くするのは攻撃の判定が出ている間だけにする。待機中に剣が胴へ触れて赤くなると、当たったように見える
        const Color hitColor(1.0f, 0.05f, 0.02f, 1.0f);
        if (!m_enemies.empty() && m_drawEnemyHurtShapes)
            DrawCapsuleList(collision.enemyHurtShapes, Color(0.20f, 1.0f, 0.40f, 0.9f),
                showSwordSweep && collision.narrowPhaseHit ? collision.enemyHurtHitIndex : -1, hitColor);
        if (m_drawPlayerHurtShapes)
            DrawCapsuleList(collision.playerHurtShapes, Color(0.15f, 0.75f, 1.0f, 0.9f),
                collision.playerHurtHitIndex, hitColor);
        if (!m_enemies.empty() && m_drawEnemyAttackShapes && m_combat.IsEnemyAttackActive())
            DrawCapsuleList(collision.enemyAttackShapes,
                collision.enemyAttackLive ? Color(1.0f, 0.55f, 0.05f, 1.0f) : Color(0.6f, 0.6f, 0.65f, 0.7f),
                collision.enemyAttackHitIndex, hitColor);
        // 剣の攻撃する形。剣の位置は構えているだけでも毎フレーム求めているが、
        // 当たるのは攻撃の判定が出ている間だけなので、そのときだけ描く
        if (m_drawSwordShapes && showSwordSweep)
            DrawCapsuleList(collision.swordShapes, Color(1.0f, 0.90f, 0.10f, 1.0f),
                collision.narrowPhaseHit ? collision.swordHitIndex : -1, hitColor);

        if (!m_enemies.empty() && m_drawEnemyAabb)
        {
            DrawBoxEdges(GetAabbCorners(collision.enemyBroadPhase),
                collision.broadPhaseOverlap
                    ? Color(1.0f, 0.85f, 0.05f, 1.0f)
                    : Color(0.10f, 0.55f, 1.0f, 1.0f));
        }
        if (m_drawPlayerObb || m_drawEnemyObb)
        {
            if (m_drawPlayerObb)
            {
                DrawBoxEdges(GetObbCorners(collision.playerObb),
                    Color(0.15f, 0.75f, 1.0f, 1.0f));
            }
            if (!m_enemies.empty() && m_drawEnemyObb)
            {
                DrawBoxEdges(GetObbCorners(collision.enemyObb),
                    collision.narrowPhaseHit
                        ? Color(1.0f, 0.05f, 0.02f, 1.0f)
                        : Color(0.15f, 1.0f, 0.30f, 1.0f));
            }
        }

        // 剣の箱と攻撃の粗い判定は、攻撃判定が出ている間だけ描く
        // 剣の位置が取れている間ずっと描くと、歩いているだけでも判定が出ているように見える
        if (collision.swordTransformValid && m_combat.IsPlayerAttackActive())
        {
            if (m_drawAttackAabb)
            {
                DrawBoxEdges(GetAabbCorners(collision.attackBroadPhase),
                    collision.broadPhaseOverlap
                        ? Color(1.0f, 0.85f, 0.05f, 1.0f)
                        : Color(0.10f, 0.90f, 1.0f, 1.0f));
            }
            if (m_drawSwordObb)
            {
                DrawBoxEdges(GetObbCorners(collision.bladeObb),
                    collision.narrowPhaseHit
                        ? Color(1.0f, 0.05f, 0.02f, 1.0f)
                        : Color(1.0f, 0.35f, 0.02f, 1.0f));
                if (showSwordSweep)
                {
                    DrawBoxEdges(GetObbCorners(collision.tipSweepObb),
                        collision.narrowPhaseHit
                            ? Color(1.0f, 0.05f, 0.02f, 1.0f)
                            : Color(0.85f, 0.15f, 1.0f, 1.0f));
                }
            }
        }

        if (m_drawAttackCollisionXray)
            Renderer::SetDepthEnable(true);
    }
    std::vector<wall*> hitWallObjects = m_hitWallObjects;

    SRT playersrt = m_player->getSRT();
    m_worldbsplayer = transformBSphere(m_localbsplayer, playersrt);
    if (m_drawLegacyPhysicsDebug)
        SphereDrawerDraw(m_worldbsplayer.radius, Color(1, 1, 1, 0.5f),
            m_worldbsplayer.center.x,
            m_worldbsplayer.center.y,
            m_worldbsplayer.center.z);
    collectHitWalls(hitWallObjects, m_walls, m_worldbsplayer.radius, m_worldbsplayer.center);

    for (auto& e : m_enemies) {
        SRT enemyCollisionSrt = e->getSRT();
        enemyCollisionSrt.scale = Vector3::Min(
            enemyCollisionSrt.scale, Vector3(8.0f, 8.0f, 8.0f));
        GM31::GE::Collision::BoundingSphere enemySphere =
            transformBSphere(m_localbsenemy, enemyCollisionSrt);
        if (m_drawLegacyPhysicsDebug)
            SphereDrawerDraw(enemySphere.radius, Color(1, 0, 0, 0.25f),
                enemySphere.center.x,
                enemySphere.center.y,
                enemySphere.center.z);
        collectHitWalls(hitWallObjects, m_walls, enemySphere.radius, enemySphere.center);
    }

    // 物理壁の半透明表示はデバッグ時だけ描画し、通常画面の色に混ぜない
    if (m_drawLegacyPhysicsDebug)
    {
        Renderer::DisableCulling(false);
        for (const auto& wallobj : m_walls) {
            if (containsWall(hitWallObjects, wallobj.get())) {
                wallobj->drawred(deltatime);
            }
            else {
                wallobj->draw(deltatime);
            }
        }
        Renderer::DisableCulling(true);
    }
    if (m_timelineEditor.IsOpen())
    {
        // エディターの間は戦闘のHUD(体力・操作説明)を出さない。タイムラインのウィンドウだけにする
        m_timelineEditor.Draw(m_timelineAnalysis, m_timelineBladeHitsEnemy);
        return;
    }
    { PROFILE_SCOPE("HUD"); DrawGameplayHud(); }
    DrawEnemyIntroOverlay();
    DrawBattleFinishOverlay();
    DrawPauseOverlay();
    DrawDebugTimeOverlay();
    CaptureFrameIfRequested();
}

//----------------------------------------------------------------------------
//! 撮影の間、敵とプレイヤーとカメラの状態を1フレーム1行で CSV へ書き出す
//----------------------------------------------------------------------------
void GameScene::WriteCaptureLog()
{
    if (m_captureDir.empty() || m_enemies.empty() || !m_player ||
        m_capturedFrames >= m_captureCount)
        return;
    if (!m_captureLog)
    {
        // 書いている途中でも外から読めるよう、共有を許して開く(_wfopen_sは他から開けない)
        // 外部のスクリプトが敵の状態を読みながらキー入力を送って、遊んだ様子を確かめるのに使う
        m_captureLog = _wfsopen((m_captureDir + L"\\enemy_log.csv").c_str(), L"w", _SH_DENYNO);
        if (!m_captureLog)
            return;
        fprintf(m_captureLog, "time,state,attack,enemy_x,enemy_z,enemy_yaw_deg,facing_error_deg,distance,player_x,player_z,player_hp,foot_fl,foot_fr,foot_bl,foot_br,fx_puffs,fx_rings,wall_push,player_hp_trail,state_time,body_y,player_y,time_scale,camera_wall_gap,camera_yaw_deg,locked,enemy_hp,stamina,camera_slide_deg,camera_player_dist,player_on_screen,ground_sink,ground_sink_bone,inhale,breath_weight,exertion,drips,brake_lean,foot_slide,foot_steps,plant_weight,plant_err,slide_foot,attack_gap,attack_live,player_hit_part,body_direction,roar_fx\n");
    }
    const enemy& e = *m_enemies.front();
    const Vector3 enemyPos = e.getSRT().pos;
    const Vector3 playerPos = m_player->getSRT().pos;
    const float dx = playerPos.x - enemyPos.x;
    const float dz = playerPos.z - enemyPos.z;
    float facingError = std::atan2(-dx, -dz) - e.getSRT().rot.y;
    while (facingError > PI) facingError -= PI * 2.0f;
    while (facingError < -PI) facingError += PI * 2.0f;
    constexpr float TO_DEG = 180.0f / PI;
    // 状態名は日本語なので、表計算で読めるよう番号で書く(enemy::MotionState の並び)
    // 足の骨の床からの高さ(踏んだ瞬間の土煙を合わせるのに使う)
    float footHeight[4] = {};
    for (int i = 0; i < 4; ++i)
    {
        Vector3 foot{};
        if (GetEnemyBoneWorld(ENEMY_FOOT_BONES[i], foot))
            footHeight[i] = foot.y - ARENA_FLOOR_TOP_Y;
    }
    // 体の向き(尾の根元から首の根元へ向かう向き、度)。描く向きとクリップの体の回転を合わせた、見た目の向き
    // 尾回転を途中で抜けたときなどに、見た目の向きが飛ばないかを確かめる
    float bodyDirection = 0.0f;
    {
        Vector3 tail{}, neck{};
        if (GetEnemyBoneWorld(EnemyBone::Tail1, tail) && GetEnemyBoneWorld(EnemyBone::Neck1, neck))
            bodyDirection = std::atan2(neck.x - tail.x, neck.z - tail.z) * 180.0f / PI;
    }
    // 胴の高さ(倒れるクリップで体が地面へ着く瞬間を測る)と、プレイヤーの描画の高さ(接地の確認)
    Vector3 enemyBody{};
    const float bodyHeight = GetEnemyBoneWorld(EnemyBone::Body, enemyBody)
        ? enemyBody.y - ARENA_FLOOR_TOP_Y
        : 0.0f;
    // カメラから一番近い壁の内面までの距離。負なら壁の中へ入っている
    float cameraWallGap = std::numeric_limits<float>::max();
    {
        const Vector3 cameraPosition = m_camera.GetPosition();
        for (int i = 0; i < ARENA_WALL_SEGMENTS; ++i)
        {
            const float angle = (2.0f * PI * static_cast<float>(i)) / static_cast<float>(ARENA_WALL_SEGMENTS);
            const float towardWall = cameraPosition.x * std::sinf(angle) + cameraPosition.z * std::cosf(angle);
            cameraWallGap = std::min(cameraWallGap, ARENA_RADIUS - ARENA_WALL_DEPTH * 0.5f - towardWall);
        }
    }
    // プレイヤーが画面に映っているか(胸の高さの点が画面の内側に投影されるか)と、カメラからプレイヤーまでの距離
    // 壁際でカメラがプレイヤーの頭のすぐ後ろまで寄り、プレイヤーが画面から消えていないかの確認に使う
    const float cameraPlayerDistance = (m_camera.GetPosition() - (playerPos + Vector3(0.0f, 15.0f, 0.0f))).Length();
    int playerOnScreen = 0;
    {
        ImVec2 screen{};
        if (ProjectWorldToScreen(m_camera.GetViewMatrix(), m_camera.GetProjMatrix(),
            playerPos + Vector3(0.0f, 15.0f, 0.0f), screen))
        {
            const ImGuiViewport* viewport = ImGui::GetMainViewport();
            const float x = screen.x - viewport->Pos.x;
            const float y = screen.y - viewport->Pos.y;
            playerOnScreen = (x >= 0.0f && y >= 0.0f &&
                x <= static_cast<float>(Application::GetWidth()) &&
                y <= static_cast<float>(Application::GetHeight())) ? 1 : 0;
        }
    }
    // 部位ごとの判定の確認用: 敵の攻撃する形とプレイヤーの受ける形の、表面どうしのすき間の最小値
    // 負なら重なっている。攻撃する形が無いとき(攻撃していない・火球)は 999 を書く
    const auto& collision = m_combat.GetCollisionDebugState();
    float attackGap = 999.0f;
    for (const Combat::HitCapsule& attackShape : collision.enemyAttackShapes)
    {
        for (const Combat::HitCapsule& hurtShape : collision.playerHurtShapes)
        {
            Vector3 c1{};
            Vector3 c2{};
            const float distance = std::sqrt(Combat::ClosestPointsSegmentSegment(
                attackShape.a, attackShape.b, hurtShape.a, hurtShape.b, c1, c2));
            attackGap = (std::min)(attackGap, distance - attackShape.radius - hurtShape.radius);
        }
    }
    fprintf(m_captureLog, "%.2f,%d,%d,%.1f,%.1f,%.0f,%.0f,%.1f,%.1f,%.1f,%.1f,%.2f,%.2f,%.2f,%.2f,%zu,%zu,%.2f,%.1f,%.3f,%.2f,%.2f,%.3f,%.2f,%.1f,%d,%.1f,%.1f,%.1f,%.1f,%d,%.2f,%s,%.3f,%.2f,%.2f,%zu,%.3f,%.1f,%d,%.2f,%.2f,%d,%.2f,%d,%d,%.1f,%.2f\n",
        m_battleSeconds,
        static_cast<int>(e.getMotionState()),
        static_cast<int>(e.getAttackKind()),
        enemyPos.x, enemyPos.z,
        e.getSRT().rot.y * TO_DEG,
        std::abs(facingError) * TO_DEG,
        std::sqrt(dx * dx + dz * dz),
        playerPos.x, playerPos.z,
        m_combat.GetPlayerHp(),
        footHeight[0], footHeight[1], footHeight[2], footHeight[3],
        m_enemyMotionFx.GetPuffCount(), m_enemyMotionFx.GetRingCount(),
        m_enemyWallPush.Length(),
        m_playerHpTrail,
        e.getStateTime(),
        bodyHeight,
        m_player->getRenderSRT().pos.y,
        (m_battleFinish != BattleFinish::None ? BattleFinishTimeScale() : 1.0f) * m_debugTimeScale,
        cameraWallGap,
        m_camera.GetYaw() * TO_DEG,
        m_lockOnTarget ? 1 : 0,
        m_combat.GetEnemyHp(),
        m_playerStamina,
        m_camera.GetWallSlideYaw() * TO_DEG,
        cameraPlayerDistance,
        playerOnScreen,
        m_enemyGroundSink,
        m_enemyGroundSinkBone.c_str(),
        m_enemyInhale,
        m_enemyBreathWeight,
        m_enemyExertion,
        m_enemyDrool.GetStrandCount(),
        m_enemyBrakeLean,
        m_enemyFootSlideMax,
        m_enemyFootStepCount,
        m_enemyFootPlantWeight,
        m_enemyFootPlantErrorMax,
        m_enemyFootSlideFoot,
        attackGap,
        collision.enemyAttackLive ? 1 : 0,
        collision.playerHurtHitIndex,
        bodyDirection,
        m_roarDistortion.GetIntensity());
    m_enemyFootSlideMax = 0.0f;
    m_enemyFootSlideFoot = -1;
    m_enemyFootPlantErrorMax = 0.0f;
    fflush(m_captureLog);
}

namespace
{

//----------------------------------------------------------------------------
//! 戦闘記録に書く敵の攻撃の名前を返す
//! @param  [in] kind 敵の攻撃の種類
//! @return 表計算ソフトで文字化けしないよう英字にした名前
//----------------------------------------------------------------------------
const char* EnemyAttackLogName(Combat::EnemyAttackKind kind)
{
    switch (kind)
    {
    case Combat::EnemyAttackKind::Bite: return "bite";
    case Combat::EnemyAttackKind::Sweep: return "sweep";
    case Combat::EnemyAttackKind::TailSpin: return "tail_spin";
    case Combat::EnemyAttackKind::Fireball: return "fireball";
    case Combat::EnemyAttackKind::Charge: return "charge";
    case Combat::EnemyAttackKind::Slam:
    default: return "slam";
    }
}

//----------------------------------------------------------------------------
//! 戦闘記録に書く敵の状態の名前を返す
//! @param  [in] state 敵の動きの状態
//! @return 表計算ソフトで文字化けしないよう英字にした名前
//----------------------------------------------------------------------------
const char* EnemyStateLogName(enemy::MotionState state)
{
    switch (state)
    {
    case enemy::MotionState::Approach: return "approach";
    case enemy::MotionState::Circle: return "circle";
    case enemy::MotionState::Windup: return "windup";
    case enemy::MotionState::Active: return "active";
    case enemy::MotionState::Recovery: return "recovery";
    case enemy::MotionState::Retreat: return "retreat";
    case enemy::MotionState::Flinch: return "flinch";
    case enemy::MotionState::Roar: return "roar";
    case enemy::MotionState::Turn: return "turn";
    case enemy::MotionState::Dead: return "dead";
    case enemy::MotionState::Standby:
    default: return "standby";
    }
}
}    // namespace

//----------------------------------------------------------------------------
//! dev_settings.ini の combat_log が指定されていれば、戦闘記録の CSV を開く
//----------------------------------------------------------------------------
void GameScene::OpenCombatLog()
{
    if (m_combatLog)
        return;
    std::string path = GetDevSetting("combat_log", "");
    // 自動のプレイヤーで試合を繰り返すときは、試合ごとに別の名前へ書く。決着のたびにシーンが作り直され、前の試合の記録を上書きするため
    if (!path.empty() && GetDevSetting("auto_play", "-1") != "-1")
        path += "." + std::to_string(g_autoPlayFightIndex) + ".csv";
    // combat_log_dir を指定すると、戦闘ごとに始めた日時の名前 (combat_月日_時分秒.csv) でそのフォルダへ書く
    // 人が何回か続けて遊んだ戦闘を、上書きせずにすべて残して後から調べるため
    if (path.empty())
    {
        const std::string dir = GetDevSetting("combat_log_dir", "");
        if (!dir.empty())
        {
            SYSTEMTIME now{};
            GetLocalTime(&now);
            char name[64];
            std::snprintf(name, sizeof(name), "/combat_%02u%02u_%02u%02u%02u.csv",
                now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
            CreateDirectoryA(dir.c_str(), nullptr);
            path = dir + name;
        }
    }
    if (path.empty())
        return;
    const std::wstring widePath(path.begin(), path.end()); // 英数字のパスだけを想定している
    _wfopen_s(&m_combatLog, widePath.c_str(), L"w");
    if (!m_combatLog)
    {
        // 前回の記録をほかのソフトが開いたままだと上書きできないため、記録が黙って残らないことを避けて、起動時刻を付けた別の名前へ書く
        const std::wstring fallback = widePath + L"." + std::to_wstring(GetTickCount64()) + L".csv";
        _wfopen_s(&m_combatLog, fallback.c_str(), L"w");
        if (!m_combatLog)
            return;
    }
    // 1行 = 1つの出来事。time は戦闘開始(登場演出の終わり)からの実時間の秒
    // detail・value・note の意味は event ごとに違い、各 LogCombatEvent の呼び出し側の値を書く
    fprintf(m_combatLog,
        "time,event,detail,value,note,attack_seq,attack,attack_try,enemy_state,distance,"
        "player_x,player_z,enemy_x,enemy_z,dodging,dodge_frame,invincible,stamina,player_hp,enemy_hp\n");
    fflush(m_combatLog);
}

//----------------------------------------------------------------------------
//! 難易度の調整用の自動のプレイヤーに、画面から読み取れる情報を渡して操作を受け取る
//----------------------------------------------------------------------------
AutoPlay::Action GameScene::UpdateAutoPlay(float deltaSeconds)
{
    const enemy& foe = *m_enemies.front();

    // 被弾の回数と、敵が怒った回数を数える (結果の行に書く)
    const float hp = m_combat.GetPlayerHp();
    if (hp < m_autoPlayPreviousHp - 0.01f)
    {
        ++m_autoPlayHitsTaken;
        ++m_autoPlayHitsByKind[std::clamp(static_cast<int>(foe.getAttackKind()), 0, 5)];
    }
    m_autoPlayPreviousHp = hp;
    m_autoPlayLowestHp = std::min(m_autoPlayLowestHp, hp);
    if (foe.isEnraged() && !m_autoPlayWasEnraged)
        ++m_autoPlayRageCount;
    m_autoPlayWasEnraged = foe.isEnraged();

    // 自動のプレイヤーが詰まって決着しない試合は、15分 (auto_play_time_limit 秒) で打ち切る
    static const float autoPlayTimeLimit = std::stof(GetDevSetting("auto_play_time_limit", "900"));
    if (m_battleSeconds > autoPlayTimeLimit)
    {
        WriteAutoPlayResult("timeout");
        m_combat.ForceDefeatForDebug(false);
        return {};
    }

    AutoPlay::Perception p{};
    p.deltaSeconds = deltaSeconds;
    p.playerPosition = m_player->getSRT().pos;
    p.stamina = m_playerStamina;
    p.dodging = m_player->isDodging();
    p.knockedBack = m_player->isKnockedBack();
    p.attacking = m_combat.IsPlayerAttacking();
    p.comboStep = m_combat.GetPlayerComboStep();
    p.enemyPosition = foe.getSRT().pos;
    // 口の位置と飛んでいる火球。人も口に溜まる火と飛んでくる火球を見て、届く時を読む
    p.mouthPosition = m_enemyMouthPosition;
    p.mouthValid = m_enemyMouthValid;
    p.fireballFlying = m_enemyFireball.GetFlyingBall(p.fireballPosition, p.fireballVelocity);
    p.enemyYaw = foe.getSRT().rot.y;
    p.stateTime = foe.getStateTime();
    p.recoverySeconds = foe.getRecoveryDuration();
    p.attackKind = foe.getAttackKind();
    p.spinHalfTurns = foe.getSpinHalfTurns();
    p.spinSign = foe.getSpinSign();
    p.slamCombo = foe.isSlamCombo();
    switch (foe.getMotionState())
    {
    case enemy::MotionState::Windup:   p.phase = AutoPlay::EnemyPhase::Windup; break;
    case enemy::MotionState::Active:   p.phase = AutoPlay::EnemyPhase::Active; break;
    case enemy::MotionState::Recovery: p.phase = AutoPlay::EnemyPhase::Recovery; break;
    case enemy::MotionState::Flinch:
    case enemy::MotionState::Roar:
    case enemy::MotionState::Threat:
    case enemy::MotionState::Dead:     p.phase = AutoPlay::EnemyPhase::Open; break;
    default:                           p.phase = AutoPlay::EnemyPhase::Idle; break;
    }

    // 敵の体のうち、プレイヤーに最も近い点を水平の距離で探す。剣が届くかはこの点までの距離で決める
    // 敵の位置 (体の中心) までの距離では、長い首の先の頭へ斬りかかれる距離が分からない
    p.nearestBodyPoint = p.enemyPosition;
    p.bodyDistance = 1.0e9f;
    for (const Combat::HitCapsule& shape : BuildEnemyHurtShapes())
    {
        const Vector3 a(shape.a.x, 0.0f, shape.a.z);
        const Vector3 b(shape.b.x, 0.0f, shape.b.z);
        const Vector3 point(p.playerPosition.x, 0.0f, p.playerPosition.z);
        const Vector3 ab = b - a;
        const float lengthSq = ab.LengthSquared();
        const float t = lengthSq > 0.0001f ? std::clamp((point - a).Dot(ab) / lengthSq, 0.0f, 1.0f) : 0.0f;
        const Vector3 closest = a + ab * t;
        const float distance = (point - closest).Length() - shape.radius;
        if (distance < p.bodyDistance)
        {
            p.bodyDistance = distance;
            p.nearestBodyPoint = closest;
        }
    }
    if (p.bodyDistance > 1.0e8f)
    {
        p.bodyDistance = (Vector3(p.playerPosition.x, 0.0f, p.playerPosition.z) -
            Vector3(p.enemyPosition.x, 0.0f, p.enemyPosition.z)).Length() - 20.0f;
    }
    return m_autoPlayer.Update(p);
}

//----------------------------------------------------------------------------
//! 自動のプレイヤーの試合の結果を1行書く
//----------------------------------------------------------------------------
void GameScene::WriteAutoPlayResult(const char* result)
{
    if (m_autoPlayResultWritten)
        return;
    m_autoPlayResultWritten = true;
    // 決着の一撃は次のフレームを待たずにここで数える
    const float hp = m_combat.GetPlayerHp();
    if (hp < m_autoPlayPreviousHp - 0.01f)
        ++m_autoPlayHitsTaken;
    m_autoPlayLowestHp = std::min(m_autoPlayLowestHp, hp);

    const std::string path = GetDevSetting("auto_play_out", "auto_play_results.csv");
    FILE* file = nullptr;
    if (fopen_s(&file, path.c_str(), "a") == 0 && file)
    {
        // 列: 腕前,試合の番号,結果,戦闘の秒数,プレイヤーの体力,最も減った体力,敵の体力,被弾,敵の攻撃の数,気付いた数,回避,攻撃,怒った回数,
        //     攻撃の種類ごとの被弾 (叩き付け;噛みつき;薙ぎ払い;尾回転;火球;突進),攻撃の種類ごとの敵が出した数 (同じ並び),
        //     攻撃の種類ごとの当たった数 (同じ並び。調整用の無敵でも数える)
        const AutoPlay::Stats& stats = m_autoPlayer.GetStats();
        fprintf(file, "%s,%d,%s,%.1f,%.1f,%.1f,%.0f,%d,%d,%d,%d,%d,%d,%d;%d;%d;%d;%d;%d,%d;%d;%d;%d;%d;%d,%d;%d;%d;%d;%d;%d\n",
            m_autoPlayer.GetSkill().name,
            g_autoPlayFightIndex,
            result,
            m_battleSeconds,
            hp,
            m_autoPlayLowestHp,
            m_combat.GetEnemyHp(),
            m_autoPlayHitsTaken,
            stats.attacksSeen,
            stats.attacksNoticed,
            stats.dodgesPressed,
            stats.attacksPressed,
            m_autoPlayRageCount,
            m_autoPlayHitsByKind[0], m_autoPlayHitsByKind[1], m_autoPlayHitsByKind[2],
            m_autoPlayHitsByKind[3], m_autoPlayHitsByKind[4], m_autoPlayHitsByKind[5],
            stats.seenByKind[0], stats.seenByKind[1], stats.seenByKind[2],
            stats.seenByKind[3], stats.seenByKind[4], stats.seenByKind[5],
            m_autoPlayLandedByKind[0], m_autoPlayLandedByKind[1], m_autoPlayLandedByKind[2],
            m_autoPlayLandedByKind[3], m_autoPlayLandedByKind[4], m_autoPlayLandedByKind[5]);
        fclose(file);
    }
    ++g_autoPlayFightIndex;
}

//----------------------------------------------------------------------------
//! 戦闘記録へ出来事を1行書く
//----------------------------------------------------------------------------
void GameScene::LogCombatEvent(const char* event, const char* detail, float value, const char* note)
{
    if (!m_combatLog || !m_player)
        return;
    const bool haveEnemy = !m_enemies.empty() && m_enemies.front();
    const Vector3 playerPos = m_player->getSRT().pos;
    const Vector3 enemyPos = haveEnemy ? m_enemies.front()->getSRT().pos : Vector3(0.0f, 0.0f, 0.0f);
    const float dx = playerPos.x - enemyPos.x;
    const float dz = playerPos.z - enemyPos.z;
    const bool dodging = m_player->isDodging();
    const int dodgeFrame = dodging ? m_player->getDodgeFrame() : -1;
    const bool invincible = m_player->isKnockedBack() ||
        (dodging && dodgeFrame >= m_dodgeInvincibleStartFrame && dodgeFrame <= m_dodgeInvincibleEndFrame);
    fprintf(m_combatLog,
        "%.3f,%s,%s,%.3f,%s,%d,%s,%d,%s,%.2f,%.2f,%.2f,%.2f,%.2f,%d,%d,%d,%.1f,%.1f,%.1f\n",
        m_battleSeconds,
        event,
        detail ? detail : "",
        value,
        note ? note : "",
        m_enemyAttackSeq,
        EnemyAttackLogName(m_loggedEnemyAttackKind),
        m_enemyAttackKindTry,
        haveEnemy ? EnemyStateLogName(m_enemies.front()->getMotionState()) : "none",
        std::sqrt(dx * dx + dz * dz),
        playerPos.x, playerPos.z, enemyPos.x, enemyPos.z,
        dodging ? 1 : 0,
        dodgeFrame,
        invincible ? 1 : 0,
        m_playerStamina,
        m_combat.GetPlayerHp(),
        m_combat.GetEnemyHp());
    fflush(m_combatLog);
}

//----------------------------------------------------------------------------
//! 敵の攻撃の始まり・判定・出し切り・立て直しを、状態の変化から戦闘記録へ書く
//----------------------------------------------------------------------------
void GameScene::LogEnemyAttackProgress()
{
    if (!m_combatLog || m_enemies.empty() || !m_enemies.front() || !m_player)
        return;
    const enemy& e = *m_enemies.front();

    // 前転の始まりは入力の処理で書くので、ここでは無敵の終わりと前転の終わりだけを書く
    const bool dodging = m_player->isDodging();
    const bool dodgeInvincible = dodging &&
        m_player->getDodgeFrame() >= m_dodgeInvincibleStartFrame &&
        m_player->getDodgeFrame() <= m_dodgeInvincibleEndFrame;
    if (m_loggedDodgeInvincible && !dodgeInvincible && dodging)
        LogCombatEvent("dodge_invincible_end");
    if (m_loggedDodging && !dodging)
        LogCombatEvent("dodge_end");
    m_loggedDodging = dodging;
    m_loggedDodgeInvincible = dodgeInvincible;

    const enemy::MotionState state = e.getMotionState();
    if (state == m_loggedEnemyState)
        return;
    if (state == enemy::MotionState::Windup)
    {
        // 構え始め = 1回の攻撃の始まり。攻撃に通し番号と「その種類の何回目か」を付ける
        m_loggedEnemyAttackKind = e.getAttackKind();
        const size_t kindIndex = std::min(static_cast<size_t>(m_loggedEnemyAttackKind), m_enemyAttackKindCount.size() - 1);
        ++m_enemyAttackSeq;
        m_enemyAttackKindTry = ++m_enemyAttackKindCount[kindIndex];
    }
    char note[96] = "";
    float value = 0.0f;
    if (state == enemy::MotionState::Recovery)
    {
        // 出し切った瞬間。口(頭の先)の位置と、プレイヤーからの水平距離を残す
        // 「頭の横へ残ったか」を、敵の中心ではなく攻撃した部位の位置で比べるため
        const Vector3 playerPos = m_player->getSRT().pos;
        const float hx = m_enemyMouthPosition.x - playerPos.x;
        const float hz = m_enemyMouthPosition.z - playerPos.z;
        value = std::sqrt(hx * hx + hz * hz);
        std::snprintf(note, sizeof(note), "head %.1f %.1f %.1f",
            m_enemyMouthPosition.x, m_enemyMouthPosition.y, m_enemyMouthPosition.z);
    }
    LogCombatEvent("enemy_state", EnemyStateLogName(state), value, note);
    m_loggedEnemyState = state;
}

//----------------------------------------------------------------------------
//! 回避を押してから決まった秒数後に攻撃を押したことにする試しを順に進める
//----------------------------------------------------------------------------
void GameScene::UpdateInputProbe(float realDeltaSeconds, bool& pressAttack, bool& pressDodge)
{
    pressAttack = false;
    pressDodge = false;
    if (!m_inputProbeEnabled || m_enemyIntroActive || !m_player)
        return;

    m_inputProbeTime += realDeltaSeconds;
    if (m_inputProbeIndex < 0)
    {
        // 戦闘が始まってすぐは、登場演出から切り替わった直後の動きが残るので少し待つ
        if (m_inputProbeTime < INPUT_PROBE_START_DELAY)
            return;
        m_inputProbeIndex = 0;
        m_inputProbeTime = 0.0f;
        m_inputProbeAttackSent = false;
        m_inputProbeDodgeSent = false;
    }
    if (m_inputProbeIndex >= static_cast<int>(m_inputProbeOffsets.size()))
        return;

    const float offset = m_inputProbeOffsets[m_inputProbeIndex];
    if (!m_inputProbeDodgeSent)
    {
        // 試行の最初のフレームで回避を押し、ここから時間を数える
        pressDodge = true;
        m_inputProbeDodgeSent = true;
        m_inputProbeTime = 0.0f;
        LogCombatEvent("probe_trial", "dodge_then_attack", offset);
    }
    else if (!m_inputProbeAttackSent && m_inputProbeTime >= offset)
    {
        // 回避を押してから offset 秒後(を越えた最初のフレーム)に、攻撃を1回だけ押す
        pressAttack = true;
        m_inputProbeAttackSent = true;
        LogCombatEvent("probe_attack", "", m_inputProbeTime);
    }

    if (m_inputProbeTime >= INPUT_PROBE_TRIAL_SECONDS)
    {
        ++m_inputProbeIndex;
        m_inputProbeTime = 0.0f;
        m_inputProbeAttackSent = false;
        m_inputProbeDodgeSent = false;
        if (m_inputProbeIndex >= static_cast<int>(m_inputProbeOffsets.size()))
        {
            LogCombatEvent("probe_done");
            if (m_inputProbeExit)
                PostQuitMessage(0);
        }
    }
}

//----------------------------------------------------------------------------
//! 撮影の設定に従い、決まった間隔でゲームが描いた画面を PNG で保存する
//----------------------------------------------------------------------------
void GameScene::CaptureFrameIfRequested()
{
    // 撮るのは、飛来の場面(capture_flight=1)か、登場演出の間(capture_intro=1)か、戦闘の間のどれか1つだけ
    if (m_captureDir.empty() || m_capturedFrames >= m_captureCount)
        return;
    if (m_captureFlight)
    {
        if (!m_flightActive)
            return;
    }
    else if (m_flightActive || m_enemyIntroActive != m_captureIntro)
        return;
    const float clock = m_captureFlight ? m_flightTime : (m_captureIntro ? m_enemyIntroTime : m_battleSeconds);
    const float nextTime =
        m_captureStartSeconds + m_captureIntervalSeconds * static_cast<float>(m_capturedFrames);
    if (clock < nextTime)
        return;
    // ファイル名に戦闘開始(登場演出を撮るときは演出の始まり)からの秒を入れて、どの瞬間の絵か分かるようにする
    wchar_t name[64];
    swprintf_s(name, L"\\f%03d_%06.2f.png", m_capturedFrames, clock);
    if (m_captureUi)
        Renderer::SaveBackBufferPngAtFrameEnd((m_captureDir + name).c_str());
    else
        Renderer::SaveBackBufferPng((m_captureDir + name).c_str());
    if (m_captureHitFit)
    {
        FILE* fitFile = _wfsopen((m_captureDir + L"\\hit_fit.txt").c_str(), L"a", _SH_DENYNO);
        if (fitFile)
        {
            const int state = m_enemies.empty() ? -1 : static_cast<int>(m_enemies.front()->getMotionState());
            fprintf(fitFile, "=== t=%.2f state=%d\n%s\n", clock, state, MeasureEnemyHurtShapeFit().c_str());
            fclose(fitFile);
        }
    }
    ++m_capturedFrames;
    if (m_captureExit && m_capturedFrames >= m_captureCount)
        PostQuitMessage(0);
}

//----------------------------------------------------------------------------
//! 戦闘中の体力・スタミナ・ロックオンの照準などを画面に描く
//----------------------------------------------------------------------------
void GameScene::DrawGameplayHud()
{
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImDrawList* drawList = ImGui::GetForegroundDrawList(viewport);
    const float left = viewport->Pos.x + 28.0f;
    const float top = viewport->Pos.y + 28.0f;
    const float width = 300.0f;
    const float height = 18.0f;
    const auto drawBar = [drawList, left, width, height](float y, float ratio, ImU32 fill)
    {
        drawList->AddRectFilled(ImVec2(left, y), ImVec2(left + width, y + height), IM_COL32(10, 12, 18, 230), 3.0f);
        drawList->AddRectFilled(ImVec2(left + 2.0f, y + 2.0f), ImVec2(left + 2.0f + (width - 4.0f) * std::clamp(ratio, 0.0f, 1.0f), y + height - 2.0f), fill, 3.0f);
        drawList->AddRect(ImVec2(left, y), ImVec2(left + width, y + height), IM_COL32(235, 240, 250, 230), 3.0f, 0, 1.5f);
    };
    // 被弾時に画面の縁を赤くする。中央を覆わないので敵の予兆は隠れない
    if (m_playerDamageFlashTime > 0.0f)
    {
        const float intensity = std::clamp(m_playerDamageFlashTime / 0.45f, 0.0f, 1.0f);
        const float bandWidth = viewport->WorkSize.x * 0.16f;
        const float bandHeight = viewport->WorkSize.y * 0.16f;
        const ImU32 edge = IM_COL32(190, 30, 30, static_cast<int>(150.0f * intensity));
        const ImU32 clear = IM_COL32(190, 30, 30, 0);
        const ImVec2 min = viewport->Pos;
        const ImVec2 max(min.x + viewport->WorkSize.x, min.y + viewport->WorkSize.y);
        drawList->AddRectFilledMultiColor(
            min, ImVec2(min.x + bandWidth, max.y), edge, clear, clear, edge);
        drawList->AddRectFilledMultiColor(
            ImVec2(max.x - bandWidth, min.y), max, clear, edge, edge, clear);
        drawList->AddRectFilledMultiColor(
            min, ImVec2(max.x, min.y + bandHeight), edge, edge, clear, clear);
        drawList->AddRectFilledMultiColor(
            ImVec2(min.x, max.y - bandHeight), max, clear, clear, edge, edge);
    }

    // 決着の演出の間はHUDを消す(画面の縁の赤だけは被弾の余韻として残す)
    if (m_battleFinish != BattleFinish::None)
        return;

    // 体力バーの赤い部分は、時間で戻る体力(OneVsOneCombat の回復できる体力)
    // 被弾した分の一部が赤く残り、少し待つと緑が赤の中へ伸びて戻る
    const float playerHp = m_combat.GetPlayerHp();
    const float playerMaxHp = m_combat.GetPlayerMaxHp();
    m_playerHpTrail = std::min(playerMaxHp, playerHp + m_combat.GetPlayerRecoverableHp());
    // 赤(戻る分)を先に描き、その上に今の体力の緑を重ねる
    drawBar(top, m_playerHpTrail / playerMaxHp, IM_COL32(200, 45, 40, 255));
    drawList->AddRectFilled(ImVec2(left + 2.0f, top + 2.0f),
        ImVec2(left + 2.0f + (width - 4.0f) * std::clamp(playerHp / playerMaxHp, 0.0f, 1.0f), top + height - 2.0f),
        IM_COL32(75, 205, 75, 255), 3.0f);
    drawBar(top + 24.0f, m_playerStamina / PLAYER_MAX_STAMINA, IM_COL32(235, 195, 55, 255));

    if (m_showControlGuide)
        DrawControlGuide();

    // タイムラインエディターを保存せずに閉じたときの注意(画面の上の中央、数秒で消える)
    if (m_timelineUnsavedNoticeTime > 0.0f)
    {
        m_timelineUnsavedNoticeTime = std::max(0.0f, m_timelineUnsavedNoticeTime - ImGui::GetIO().DeltaTime);
        const float alpha = std::clamp(m_timelineUnsavedNoticeTime, 0.0f, 1.0f);
        const char* text = "攻撃のタイムラインに保存していない変更があります(F6で開いて Ctrl+S)";
        const ImVec2 size = ImGui::CalcTextSize(text);
        const ImVec2 position(viewport->Pos.x + (viewport->WorkSize.x - size.x) * 0.5f, viewport->Pos.y + 70.0f);
        drawList->AddRectFilled(ImVec2(position.x - 12.0f, position.y - 7.0f),
            ImVec2(position.x + size.x + 12.0f, position.y + size.y + 7.0f),
            IM_COL32(60, 20, 15, static_cast<int>(210.0f * alpha)), 6.0f);
        drawList->AddText(position, IM_COL32(255, 220, 200, static_cast<int>(255.0f * alpha)), text);
    }

    // 一時停止中は照準を消す(画面の中央に出す「一時停止」の文字と重なるため)
    if (!m_lockOnTarget || m_enemyIntroActive || m_enemies.empty() || m_paused)
        return;

    // ロックオンの表示は、敵に出る照準だけにする。色は一定にし、敵の状態を伝える文字も出さない
    // 照準の色や文字で敵の状態を伝えると、敵の体ではなく UI を見て戦うことになり、予兆を体の動きで読むという遊びが成り立たない
    const ImU32 lockColor = IM_COL32(244, 194, 72, 255);

    // 照準は敵の胸の高さに、体の骨から求めた水平の位置で出す
    // 境界ボックスの Y 寸法は竜では体の長さになり、敵の位置の真上に出すと竜が横を向いたときに背中の上の空中に浮くため
    // 背中の骨と首の付け根の中間は、胸の上あたりの胴の中心になる。骨は動きに合わせて動くので、
    // 尾回転や突進の間も照準が体に付いてくる
    Vector3 markerWorldPosition{};
    Vector3 backBone{};
    Vector3 neckBone{};
    if (GetEnemyBoneWorld(EnemyBone::Body, backBone) && GetEnemyBoneWorld(EnemyBone::Neck1, neckBone))
    {
        markerWorldPosition = (backBone + neckBone) * 0.5f;
    }
    else
    {
        float targetBottomY = 0.0f;
        float targetHeight = 40.0f;
        GetEnemyVisualVerticalExtent(targetBottomY, targetHeight);
        markerWorldPosition = m_enemies.front()->getSRT().pos;
        markerWorldPosition.y = targetBottomY + targetHeight * 0.6f;
    }
    ImVec2 marker{};
    if (!ProjectWorldToScreen(
        m_camera.GetViewMatrix(), m_camera.GetProjMatrix(),
        markerWorldPosition, marker))
        return;

    const float markerRadius = 28.0f;
    const float corner = 9.0f;
    const ImU32 shadow = IM_COL32(7, 8, 10, 230);
    drawList->AddCircle(marker, markerRadius, shadow, 32, 6.0f);
    drawList->AddCircle(marker, markerRadius, lockColor, 32, 2.0f);
    drawList->AddLine(ImVec2(marker.x - markerRadius - corner, marker.y - markerRadius),
        ImVec2(marker.x - markerRadius, marker.y - markerRadius), shadow, 6.0f);
    drawList->AddLine(ImVec2(marker.x - markerRadius - corner, marker.y - markerRadius),
        ImVec2(marker.x - markerRadius - corner, marker.y - markerRadius + corner), shadow, 6.0f);
    drawList->AddLine(ImVec2(marker.x + markerRadius + corner, marker.y - markerRadius),
        ImVec2(marker.x + markerRadius, marker.y - markerRadius), shadow, 6.0f);
    drawList->AddLine(ImVec2(marker.x + markerRadius + corner, marker.y - markerRadius),
        ImVec2(marker.x + markerRadius + corner, marker.y - markerRadius + corner), shadow, 6.0f);
    drawList->AddLine(ImVec2(marker.x - markerRadius - corner, marker.y + markerRadius),
        ImVec2(marker.x - markerRadius, marker.y + markerRadius), shadow, 6.0f);
    drawList->AddLine(ImVec2(marker.x - markerRadius - corner, marker.y + markerRadius),
        ImVec2(marker.x - markerRadius - corner, marker.y + markerRadius - corner), shadow, 6.0f);
    drawList->AddLine(ImVec2(marker.x + markerRadius + corner, marker.y + markerRadius),
        ImVec2(marker.x + markerRadius, marker.y + markerRadius), shadow, 6.0f);
    drawList->AddLine(ImVec2(marker.x + markerRadius + corner, marker.y + markerRadius),
        ImVec2(marker.x + markerRadius + corner, marker.y + markerRadius - corner), shadow, 6.0f);
    drawList->AddCircleFilled(marker, 4.0f, lockColor);
}

//----------------------------------------------------------------------------
//! 画面右下に操作説明を描く。ゲームパッドがつながっていればパッドの表記にする
//----------------------------------------------------------------------------
void GameScene::DrawControlGuide()
{
    // 操作説明。遊ぶ人(作品を見る人)が操作を探して時間を使わないよう、戦闘中は常に画面の右下に出す
    // ゲームパッドがつながっていればパッドの表記、なければキーボード・マウスの表記にする(GameInput::GetDisplayDevice)
    const GameInput& gameInput = GameInput::Get();
    struct Row { const char* action; const char* button; };
    const Row rows[] = {
        { "移動", gameInput.GetMoveLabel() },
        { "視点", gameInput.GetLookLabel() },
        { "弱攻撃", gameInput.GetButtonLabel(GameAction::Attack) },
        { "強攻撃", gameInput.GetButtonLabel(GameAction::HeavyAttack) },
        { "回避", gameInput.GetButtonLabel(GameAction::Dodge) },
        { "ダッシュ", gameInput.GetButtonLabel(GameAction::Sprint) },
        { "ロックオン", gameInput.GetButtonLabel(GameAction::LockOn) },
        { "一時停止", gameInput.GetButtonLabel(GameAction::Pause) },
    };

    ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImDrawList* drawList = ImGui::GetForegroundDrawList(viewport);
    const float lineHeight = ImGui::GetTextLineHeight() + 4.0f;
    const float padding = 10.0f;
    float actionWidth = 0.0f;
    float buttonWidth = 0.0f;
    for (const Row& row : rows)
    {
        actionWidth = std::max(actionWidth, ImGui::CalcTextSize(row.action).x);
        buttonWidth = std::max(buttonWidth, ImGui::CalcTextSize(row.button).x);
    }
    const float columnGap = 16.0f;
    const float boxWidth = padding * 2.0f + actionWidth + columnGap + buttonWidth;
    const float boxHeight = padding * 2.0f + lineHeight * static_cast<float>(std::size(rows));
    const ImVec2 boxMax(
        viewport->Pos.x + viewport->WorkSize.x - 24.0f,
        viewport->Pos.y + viewport->WorkSize.y - 24.0f);
    const ImVec2 boxMin(boxMax.x - boxWidth, boxMax.y - boxHeight);

    // 背景は半透明にして、敵の予兆(体の動き)を隠さない。明るい床の上でも文字が読める濃さにする
    drawList->AddRectFilled(boxMin, boxMax, IM_COL32(8, 10, 14, 190), 6.0f);
    float y = boxMin.y + padding;
    for (const Row& row : rows)
    {
        drawList->AddText(ImVec2(boxMin.x + padding, y), IM_COL32(230, 233, 240, 255), row.action);
        drawList->AddText(
            ImVec2(boxMin.x + padding + actionWidth + columnGap, y),
            IM_COL32(255, 226, 150, 255), row.button);
        y += lineHeight;
    }
}

//----------------------------------------------------------------------------
//! 雲を突き抜ける瞬間までに雲海が下から迫る高さを返す
//----------------------------------------------------------------------------
float GameScene::DragonFlightCloudRise() const
{
    // 急降下に入ると加速しながら雲海へ近づき、白くなる頃に雲海の高さ(約300下)を抜ける
    const float t = std::clamp(m_flightDiveTime / (FLIGHT_DIVE_SECONDS + FLIGHT_WHITE_SECONDS), 0.0f, 1.0f);
    return 330.0f * t * t;
}

//----------------------------------------------------------------------------
//! 翼を開き具合と羽ばたきの位相に合わせて動かす、骨ごとの回転を作る
//----------------------------------------------------------------------------
std::unordered_map<std::string, Matrix4x4> GameScene::BuildEnemyWingRotations(
    float flapPhase, float open) const
{
    std::unordered_map<std::string, Matrix4x4> offsets;
    if (!m_enemyAnimationMesh || open <= 0.0f)
        return offsets;
    // モデル空間の軸は BuildEnemyTellRotations と同じ(前 = -Y)
    const Vector3 forwardModel(0.0f, -1.0f, 0.0f);
    const auto& boneGlobals = m_enemyAnimationMesh->GetDebugBoneMatrices();
    const auto rotation = [&](const char* boneName, float angle)
    {
        const auto found = boneGlobals.find(boneName);
        if (found == boneGlobals.end() || std::abs(angle) < 0.0005f)
            return Matrix4x4::Identity;
        Matrix4x4 global = found->second;
        global._41 = global._42 = global._43 = 0.0f;
        Vector3 axis = Vector3::TransformNormal(forwardModel, global.Invert());
        if (axis.LengthSquared() < 0.000001f)
            return Matrix4x4::Identity;
        axis.Normalize();
        return Matrix4x4::CreateFromAxisAngle(axis, angle);
    };
    // 翼はふだん背中で縦にたたまれている。先の骨を開くと、膜が横へ広がる(撮影で確かめた)
    // 付け根を大きく上下させ、先の骨は少し遅らせて、しなって見せる
    const float flap = std::sin(flapPhase) * open;
    const float tipFlap = std::sin(flapPhase - 0.9f) * open;
    // side: 左の翼(モデルの+X側)は1、右の翼は-1。+X側の翼は、前の軸まわりの負の回転で先が上がる
    // 骨の位置からは決められない(左右とも付け根が体の中心にある)
    // 翼の骨の名前はモデルの表から読み出す。手続きで広げる翼が無いモデル(Wyvern。飛ぶ動きはクリップにある)では何もしない
    const auto wing = [&](EnemyBone rootRole, EnemyBone tipRole, float side)
    {
        if (!m_enemyProfile->HasBone(rootRole) || !m_enemyProfile->HasBone(tipRole))
            return;
        const char* rootBone = m_enemyProfile->BoneName(rootRole);
        const char* tipBone = m_enemyProfile->BoneName(tipRole);
        const float lift = FLIGHT_WING_FLAP * flap + FLIGHT_WING_FOLD_LIFT * (1.0f - open);
        const float tip = FLIGHT_WING_TIP_OPEN * open + FLIGHT_WING_TIP_FLAP * tipFlap;
        // このモデルの翼は飛ぶには小さいので、広げている間だけ骨ごと拡大して翼らしい大きさにする
        const float scale = 1.0f + (FLIGHT_WING_SCALE - 1.0f) * open;
        offsets[rootBone] = Matrix4x4::CreateScale(scale) * rotation(rootBone, -lift * side);
        offsets[tipBone] = rotation(tipBone, -tip * side);
    };
    wing(EnemyBone::WingRootL, EnemyBone::WingTipL, 1.0f);
    wing(EnemyBone::WingRootR, EnemyBone::WingTipR, -1.0f);
    return offsets;
}

//----------------------------------------------------------------------------
//! 飛んでいる姿勢と急降下へ移る姿勢の、骨ごとの回転を作る
//----------------------------------------------------------------------------
std::unordered_map<std::string, Matrix4x4> GameScene::BuildEnemyFlightRotations(
    float flapPhase, float dive) const
{
    std::unordered_map<std::string, Matrix4x4> offsets;
    if (!m_enemyAnimationMesh)
        return offsets;
    // モデル空間の軸は BuildEnemyTellRotations と同じ(上 = -Z、前 = -Y、左右 = X)
    const Vector3 upModel(0.0f, 0.0f, -1.0f);
    const Vector3 lateralModel(1.0f, 0.0f, 0.0f);
    const Vector3 forwardModel(0.0f, -1.0f, 0.0f);
    const auto& boneGlobals = m_enemyAnimationMesh->GetDebugBoneMatrices();
    // モデル空間の軸で回す回転を、その骨のローカル空間の回転へ直す
    const auto rotation = [&](const char* boneName, const Vector3& modelAxis, float angle)
    {
        const auto found = boneGlobals.find(boneName);
        if (found == boneGlobals.end() || std::abs(angle) < 0.0005f)
            return Matrix4x4::Identity;
        Matrix4x4 global = found->second;
        global._41 = global._42 = global._43 = 0.0f;
        Vector3 axis = Vector3::TransformNormal(modelAxis, global.Invert());
        if (axis.LengthSquared() < 0.000001f)
            return Matrix4x4::Identity;
        axis.Normalize();
        return Matrix4x4::CreateFromAxisAngle(axis, angle);
    };
    const auto bend = [&](EnemyBone role, float angle)
    {
        if (!m_enemyProfile->HasBone(role))
            return;
        const char* boneName = m_enemyProfile->BoneName(role);
        offsets[boneName] = rotation(boneName, lateralModel, angle);
    };

    offsets = BuildEnemyWingRotations(flapPhase, 1.0f - dive);

    // 首はまっすぐ前へ伸ばし、頭だけ少し起こして進む先を見る
    bend(EnemyBone::Neck1, -0.95f);
    bend(EnemyBone::Neck2, -0.25f);
    bend(EnemyBone::Neck3, 0.05f);
    bend(EnemyBone::JawUpper, 0.30f);
    // 脚はたたんで後ろへ流す
    bend(EnemyBone::FrontUpperL, -0.9f);
    bend(EnemyBone::FrontUpperR, -0.9f);
    bend(EnemyBone::BackUpperL, -0.9f);
    bend(EnemyBone::BackUpperR, -0.9f);
    bend(EnemyBone::FrontLowerL, 0.8f);
    bend(EnemyBone::FrontLowerR, 0.8f);
    bend(EnemyBone::BackLowerL, 0.7f);
    bend(EnemyBone::BackLowerR, 0.7f);
    // 尾は羽ばたきに遅れて上下にうねらせる
    const float tailWave = std::sin(flapPhase - 1.2f);
    bend(EnemyBone::Tail1, 0.12f + 0.08f * tailWave);
    bend(EnemyBone::Tail2, 0.08f + 0.14f * tailWave);
    bend(EnemyBone::Tail3, 0.04f + 0.20f * tailWave);

    return offsets;
}

//----------------------------------------------------------------------------
//! 読み込みの間に流す飛来の場面を進め、降下して白くなったら登場演出へつなぐ
//----------------------------------------------------------------------------
void GameScene::UpdateDragonFlight(float deltaSeconds)
{
    m_flightTime += deltaSeconds;

    // 裏のスレッドの読み込みが終わったら、仕上げをしてここから先へ進めるようにする
    if (m_loadFuture.valid() &&
        m_loadFuture.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
    {
        m_loadFuture.get();
        FinishSceneInit();
        m_flightLoadFinished = true;
        m_flightLoadFinishedTime = m_flightTime;
    }
    // 読み込みが終わったら、決定ボタンを押すまで目の前で羽ばたいて待つ(画面の右下に押すボタンを出す)
    // 読み込みは迫ってくる姿を見せ切る前に終わることが多いため、戦いへ入る時を遊ぶ人が決められるようにする
    // 数えるのは読み込みが終わってから(案内が出てから)押したものだけ
    // 自動で進める設定(auto_start=1。自動の通しの確認用)では、押さずに進む
    if (m_flightLoadFinished && !m_flightStartRequested &&
        (GameInput::Get().IsTriggered(GameAction::Confirm) || GameFlow::autoStart))
    {
        m_flightStartRequested = true;
        // 迫ってくる途中で押したら、降下は見せずに白まで飛ばす(遠くのまま降下すると不自然なため)
        if (m_flightTime < FLIGHT_APPROACH_SECONDS)
            m_flightDiveTime = FLIGHT_DIVE_SECONDS;
    }
    if (m_flightStartRequested)
        m_flightDiveTime += deltaSeconds;
    if (m_flightDiveTime >= FLIGHT_DIVE_SECONDS + FLIGHT_WHITE_SECONDS)
    {
        m_flightActive = false;
        m_flightWhiteFade = FLIGHT_WHITE_FADE_SECONDS;
        return;
    }

    const auto smooth = [](float value)
    {
        const float t = std::clamp(value, 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    };
    const float dive = smooth(m_flightDiveTime / 0.55f);

    m_flightBackdrop.Update(deltaSeconds, FLIGHT_CLOUD_SPEED);
    // 羽ばたきは大きくゆっくり。1秒に1.5回
    constexpr float FLAP_RADIANS_PER_SECOND = 2.0f * PI * 1.5f;
    m_flightFlapPhase += deltaSeconds * FLAP_RADIANS_PER_SECOND;

    // 姿勢: 飛ぶクリップがあるモデル(Wyvern)はそれを流す
    // 無ければ待機の最初のコマに、手続きで飛ぶ姿勢(翼・首・脚・尾)を重ねる
    if (m_enemyFlyAnimation != nullptr)
    {
        const double ticksPerSecond = m_enemyFlyAnimation->mTicksPerSecond > 0.0
            ? m_enemyFlyAnimation->mTicksPerSecond
            : 30.0;
        const float lastKey = static_cast<float>(m_enemyFlyAnimation->mDuration);
        const float clipSeconds = static_cast<float>(m_enemyFlyAnimation->mDuration / ticksPerSecond);
        if (lastKey > 0.0f && clipSeconds > 0.0f)
        {
            const float keyPosition = std::fmod(m_flightTime / clipSeconds * lastKey, lastKey);
            int frame = static_cast<int>(keyPosition);
            m_enemyAnimationMesh->SetCurentAnimation(m_enemyFlyAnimation);
            m_enemyAnimationMesh->Update(m_enemyBoneComb, frame, keyPosition - std::floor(keyPosition), true);
        }
    }
    else
    {
        if (m_enemyIdleAnimation != nullptr)
        {
            int frame = 0;
            m_enemyAnimationMesh->SetCurentAnimation(m_enemyIdleAnimation);
            m_enemyAnimationMesh->Update(m_enemyBoneComb, frame, 0.0f, true);
        }
        if (m_enemyAnimationMesh->AddBoneLocalRotations(BuildEnemyFlightRotations(m_flightFlapPhase, dive)))
            m_enemyAnimationMesh->RefreshBoneMatrices(m_enemyBoneComb);
    }
    m_enemyBoneComb.Update();

    // 体: 向きは+Z(カメラの方)。羽ばたきに合わせて少し上下し、降下で頭を下げて下へ抜ける
    const float bob = std::sin(m_flightFlapPhase - 2.2f);
    const float dropProgress = std::clamp(
        m_flightDiveTime / (FLIGHT_DIVE_SECONDS + FLIGHT_WHITE_SECONDS), 0.0f, 1.0f);
    const Vector3 drop(0.0f, -FLIGHT_DIVE_DROP * dropProgress * dropProgress, 0.0f);
    m_flightDragonSrt = SRT{};
    m_flightDragonSrt.scale = Vector3(m_enemyModelScale, m_enemyModelScale, m_enemyModelScale);
    m_flightDragonSrt.pos = Vector3(0.0f, 4.0f * bob * (1.0f - dive), 0.0f) + drop;
    const float pitch = 0.12f + 0.03f * bob - 1.15f * dive;   // 負で頭が下がる
    m_flightDragonSrt.rot = Vector3(PI * 0.5f + pitch, PI, 0.0f);

    // カメラ: ドラゴンの進む先に置いて後ろ向きに飛ばし、夕日を背に遠くから迫ってくる姿を正面から映す
    // 距離を一定の速さで縮めるだけで、近づくほど速く大きくなって見える(遠近の効果)
    // 降下では、カメラはその場に残って見下ろす。ドラゴンだけが画面の下へ抜けていく
    const Vector3 localCenter = (m_localEnemyMeshBounds.min + m_localEnemyMeshBounds.max) * 0.5f;
    const Vector3 focus = Vector3::Transform(localCenter, m_flightDragonSrt.GetMatrix());
    const Vector3 anchor = focus - drop;
    const float approach = std::clamp(m_flightTime / FLIGHT_APPROACH_SECONDS, 0.0f, 1.0f);
    // 終わり際だけ少し緩めて、降下へ移るときに急に止まって見えないようにする
    const float approachEased = 1.0f - std::pow(1.0f - approach, 1.4f);
    const float distance = FLIGHT_CAMERA_DISTANCE_START +
        (FLIGHT_CAMERA_DISTANCE_END - FLIGHT_CAMERA_DISTANCE_START) * approachEased;
    // 少しだけ横へずらす。真正面だと平らに見える
    const Vector3 cameraPosition = anchor + Vector3(distance * 0.12f, -6.0f + 34.0f * dive, distance);
    const Vector3 cruiseLook = anchor + Vector3(0.0f, 4.0f, 0.0f);
    const Vector3 lookAt = cruiseLook + (focus - cruiseLook) * (0.8f * dive);
    m_camera.SetCinematicView(cameraPosition, lookAt);
}

//----------------------------------------------------------------------------
//! 飛来の場面の空・雲・竜と、画面の案内を描く
//----------------------------------------------------------------------------
void GameScene::DrawDragonFlight()
{
    // この場面に影は要らない(足元に地面が無い)
    Renderer::SetLightViewProjection(Matrix4x4::Identity, false);
    m_camera.Draw();
    m_flightBackdrop.DrawSky(m_camera.GetPosition());
    m_flightBackdrop.PrepareClouds(m_camera.GetViewMatrix(), m_camera.GetPosition(), DragonFlightCloudRise());

    Matrix4x4 world = m_flightDragonSrt.GetMatrix();
    Renderer::SetWorldMatrix(&world);
    ShaderManager::Get<CShader>("Shader3DSkin")->SetGPU();
    m_enemyBoneComb.SetGPU();
    // 翼の膜は1枚の面でできているため、羽ばたきで裏が見えても消えないように両面を描く
    Renderer::DisableCulling(false);
    m_enemyAnimationMesh->Draw();
    Renderer::DisableCulling(true);

    m_flightBackdrop.DrawClouds();

    // 画面に重ねるもの。上下の黒帯は登場演出と同じ高さにして、次の場面へ同じ構えのままつなぐ
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImDrawList* drawList = ImGui::GetForegroundDrawList(viewport);
    const ImVec2 min = viewport->WorkPos;
    const ImVec2 max(min.x + viewport->WorkSize.x, min.y + viewport->WorkSize.y);
    const float height = viewport->WorkSize.y;
    // 帯は不透明にする。半透明だと、帯の向こうに太陽の光がにじんで見えた(撮影で確認)
    drawList->AddRectFilled(min, ImVec2(max.x, min.y + height * 0.12f), IM_COL32(4, 6, 10, 255));
    drawList->AddRectFilled(ImVec2(min.x, max.y - height * 0.12f), max, IM_COL32(4, 6, 10, 255));

    const float white = std::clamp((m_flightDiveTime - FLIGHT_DIVE_SECONDS) / FLIGHT_WHITE_SECONDS, 0.0f, 1.0f);
    // 読み込みの間は「NOW LOADING」、終わったら押すボタン(「PRESS ENTER」)。降下が始まると消える
    const float captionFade = std::clamp(1.0f - m_flightDiveTime / 0.15f, 0.0f, 1.0f);
    if (!m_flightLoadFinished)
    {
        DrawNowLoadingCaption(m_flightTime, static_cast<int>(255.0f * captionFade));
    }
    else if (!m_flightStartRequested || m_flightDiveTime < 0.15f)
    {
        // 切り替わりで文字が飛び出さないよう、少しかけて浮かび上がらせる
        const float appear = std::clamp((m_flightTime - m_flightLoadFinishedTime) / 0.3f, 0.0f, 1.0f);
        DrawPressButtonCaption(
            GameInput::Get().GetButtonLabel(GameAction::Confirm),
            m_flightTime - m_flightLoadFinishedTime,
            static_cast<int>(255.0f * captionFade * appear));
    }

    const float fadeIn = std::clamp(m_flightTime / FLIGHT_FADE_IN_SECONDS, 0.0f, 1.0f);
    if (fadeIn < 1.0f)
        drawList->AddRectFilled(min, max, IM_COL32(0, 0, 0, static_cast<int>(255.0f * (1.0f - fadeIn))));
    if (white > 0.0f)
        drawList->AddRectFilled(min, max, IM_COL32(255, 248, 236, static_cast<int>(255.0f * white)));
}

//----------------------------------------------------------------------------
//! 登場演出の間の上下の黒帯と、演出を飛ばすボタンの案内を描く
//----------------------------------------------------------------------------
void GameScene::DrawEnemyIntroOverlay()
{
    // 飛来の場面で雲へ突っ込んだ白が、落ちてくる場面の上から晴れていく
    if (m_flightWhiteFade > 0.0f)
    {
        ImGuiViewport* whiteViewport = ImGui::GetMainViewport();
        const ImVec2 whiteMin = whiteViewport->WorkPos;
        const ImVec2 whiteMax(whiteMin.x + whiteViewport->WorkSize.x, whiteMin.y + whiteViewport->WorkSize.y);
        const float amount = m_flightWhiteFade / FLIGHT_WHITE_FADE_SECONDS;
        ImGui::GetForegroundDrawList(whiteViewport)->AddRectFilled(
            whiteMin, whiteMax, IM_COL32(255, 248, 236, static_cast<int>(255.0f * amount * amount)));
    }
    if (!m_enemyIntroActive)
        return;

    ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImDrawList* drawList = ImGui::GetForegroundDrawList(viewport);
    const ImVec2 min = viewport->WorkPos;
    const ImVec2 max(min.x + viewport->WorkSize.x, min.y + viewport->WorkSize.y);
    const float height = viewport->WorkSize.y;

    constexpr float battleStartTime = 4.55f;
    const float fadeOut = std::clamp((battleStartTime - m_enemyIntroTime) / 0.55f, 0.0f, 1.0f);
    const int barAlpha = static_cast<int>(std::clamp(170.0f * fadeOut, 0.0f, 170.0f));
    drawList->AddRectFilled(ImVec2(min.x, min.y), ImVec2(max.x, min.y + height * 0.12f),
        IM_COL32(4, 6, 10, barAlpha));
    drawList->AddRectFilled(ImVec2(min.x, max.y - height * 0.12f), ImVec2(max.x, max.y),
        IM_COL32(4, 6, 10, barAlpha));
    // 飛ばせることを下の帯の左端に小さく出す(帯の中なのでドラゴンを隠さない。右下は操作説明と重なる)
    if (m_enemyIntroTime >= ENEMY_INTRO_SKIP_ALLOWED_AFTER)
    {
        char hint[64];
        sprintf_s(hint, "%s: スキップ", GameInput::Get().GetButtonLabel(GameAction::Confirm));
        const ImVec2 hintSize = ImGui::CalcTextSize(hint);
        drawList->AddText(
            ImVec2(min.x + 24.0f, max.y - height * 0.06f - hintSize.y * 0.5f),
            IM_COL32(220, 222, 228, static_cast<int>(200.0f * fadeOut)), hint);
    }
}

//----------------------------------------------------------------------------
//! 調整用のスローか停止が掛かっている間、その状態を画面に出す
//----------------------------------------------------------------------------
void GameScene::DrawDebugTimeOverlay()
{
    if (!m_debugTimeFrozen && m_debugTimeScale >= 0.999f)
        return;
    // 遅くしたまま忘れないよう、画面の上の中央に今の速さを出す
    char text[96];
    if (m_debugTimeFrozen)
        sprintf_s(text, "停止中  F8: 再開 / F9: 1コマ進める  (速さ x%.2f)", m_debugTimeScale);
    else
        sprintf_s(text, "スロー x%.2f  F7: 速さを変える / F8: 止める", m_debugTimeScale);
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImDrawList* drawList = ImGui::GetForegroundDrawList(viewport);
    const ImVec2 extent = ImGui::CalcTextSize(text);
    const float x = viewport->WorkPos.x + (viewport->WorkSize.x - extent.x) * 0.5f;
    const float y = viewport->WorkPos.y + 12.0f;
    drawList->AddRectFilled(ImVec2(x - 12.0f, y - 6.0f), ImVec2(x + extent.x + 12.0f, y + extent.y + 6.0f),
        IM_COL32(0, 0, 0, 170), 6.0f);
    drawList->AddText(ImVec2(x, y), IM_COL32(255, 220, 120, 255), text);
}

//----------------------------------------------------------------------------
//! 一時停止中に画面を少し暗くし、「一時停止」と再開のボタン名を出す
//----------------------------------------------------------------------------
void GameScene::DrawPauseOverlay()
{
    if (!m_paused)
        return;
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImDrawList* drawList = ImGui::GetForegroundDrawList(viewport);
    const ImVec2 min = viewport->WorkPos;
    const ImVec2 max(min.x + viewport->WorkSize.x, min.y + viewport->WorkSize.y);
    // 止まった画面は見えたままにする(どこで止めたか分かるように)
    drawList->AddRectFilled(min, max, IM_COL32(0, 0, 0, 140));
    const char* title = "一時停止";
    char hint[64];
    sprintf_s(hint, "%s: 再開", GameInput::Get().GetButtonLabel(GameAction::Pause));
    ImFont* font = ImGui::GetFont();
    const float titleSize = ImGui::GetFontSize() * 2.2f;
    const ImVec2 titleExtent = font->CalcTextSizeA(titleSize, FLT_MAX, 0.0f, title);
    const ImVec2 hintExtent = ImGui::CalcTextSize(hint);
    const float centerX = (min.x + max.x) * 0.5f;
    const float centerY = (min.y + max.y) * 0.5f;
    // 文字の後ろに板を敷く(明るい床やドラゴンの上でも読めるように)
    const float panelHalfWidth = std::max(titleExtent.x, hintExtent.x) * 0.5f + 48.0f;
    drawList->AddRectFilled(
        ImVec2(centerX - panelHalfWidth, centerY - titleExtent.y - 22.0f),
        ImVec2(centerX + panelHalfWidth, centerY + hintExtent.y + 30.0f),
        IM_COL32(8, 10, 14, 215), 8.0f);
    drawList->AddRect(
        ImVec2(centerX - panelHalfWidth, centerY - titleExtent.y - 22.0f),
        ImVec2(centerX + panelHalfWidth, centerY + hintExtent.y + 30.0f),
        IM_COL32(224, 191, 128, 200), 8.0f, 0, 1.5f);
    drawList->AddText(font, titleSize,
        ImVec2(centerX - titleExtent.x * 0.5f, centerY - titleExtent.y),
        IM_COL32(245, 235, 215, 255), title);
    drawList->AddText(ImVec2(centerX - hintExtent.x * 0.5f, centerY + 12.0f),
        IM_COL32(220, 222, 228, 230), hint);
}

//----------------------------------------------------------------------------
//! 飛来の場面に必要なものを準備し、残りの読み込みを始める
//----------------------------------------------------------------------------
void GameScene::init()
{
    LogStartup("game: init start");
    // デバッグ表示は起動時の設定に従う。映像を撮るときは devmode=0 か --nodebug で出さない
    // シーンは倒されてやり直すたびに作り直されるため、ここで設定し直さないと2回目以降に出なくなる
    DebugUI::SetVisible(DebugUI::IsGameplayDefaultVisible());
    DebugUI::SetCursorVisible(false);
    m_resultRequested = false;
    m_paused = false;
    SoundManager::StopBgm();
    // プレイヤーのモデル。騎士(購入アセット。リポジトリに入っていない)が置いてあればそれを使い、
    // 無ければ Sword and Shield Pack。dev_settings.ini の player_model=paladin で Sword and Shield Pack に固定できる
    // どちらもモデルと同じリグのクリップを使うので、別キャラクターへのリターゲットは行わない
    const CharacterModelProfile& playerProfile =
        SelectPlayerModelProfile(GetDevSetting("player_model", "knight"));
    std::cout << "[Player] model=" << playerProfile.displayName
        << " scale=" << playerProfile.modelScale.y << std::endl;
    g_loadmodel[0].meshid = getfilename(playerProfile.meshPath);
    g_loadmodel[0].filename = playerProfile.meshPath;
    g_loadmodel[0].texdirectoryname = playerProfile.textureDirectory;
    // 敵のモデル。Wyvern(購入アセット。リポジトリに入っていない)が置いてあればそれを使い、無ければ Cethiel のドラゴン
    // dev_settings.ini の enemy_model=cethiel で Cethiel に固定できる(見比べる用)
    // enemy_scale は拡大率に掛ける倍率(大きさの調整用。既定1)
    m_enemyProfile = &SelectEnemyModelProfile(GetDevSetting("enemy_model", "wyvern"));
    // タイトル・リザルトの間に裏で読んでいた敵のモデルを受け取る(読みかけなら待つ)
    // モデルの読み込み(AssimpPerse)は共有の作業領域を使うので、ほかのモデルを読む前に必ずここで受け取る
    m_enemyPreloaded = EnemyPreload::Take(*m_enemyProfile);
    {
        float scaleFactor = 1.0f;
        try { scaleFactor = std::stof(GetDevSetting("enemy_scale", "1")); }
        catch (...) { scaleFactor = 1.0f; }
        m_enemyModelScale = m_enemyProfile->modelScale * std::clamp(scaleFactor, 0.1f, 10.0f);
    }
    std::cout << "[Enemy] model=" << m_enemyProfile->displayName
        << " scale=" << m_enemyModelScale << std::endl;
    g_loadmodel[1].meshid = m_enemyProfile->meshId;
    g_loadmodel[1].filename = m_enemyProfile->meshPath;
    g_loadmodel[1].texdirectoryname = m_enemyProfile->textureDirectory;
    // 大型のモデルは、間合い・攻撃の届く距離・歩幅を同じ割合で伸ばす(Combat::EnemyReachScale)
    {
        const float referenceScale = m_enemyProfile->combatReferenceScale > 0.0f
            ? m_enemyProfile->combatReferenceScale
            : m_enemyProfile->modelScale;
        Combat::EnemyReachScale() = m_enemyModelScale / referenceScale;
    }
    // 闘技場の広さと登場の位置は、敵の大きさの倍率から決める (倍率1で半径300・位置-120)
    // 広さは面積が大きさに比例するくらい(平方根)に抑える。倍率どおりに広げると壁が遠すぎて、
    // 壁際へ誘う・壁を背にする立ち回りが成り立たなくなる
    const float sizeRatio = Combat::EnemyReachScale();
    SetArenaRadius(300.0f * std::sqrt(sizeRatio));
    m_enemyIntroLandingPosition = Vector3(0.0f, 0.0f, -120.0f * std::sqrt(sizeRatio));
    std::cout << "[Enemy] reach=" << Combat::EnemyReachScale()
        << " arena=" << ARENA_RADIUS << std::endl;
    m_combat.Reset();
    m_playerStamina = PLAYER_MAX_STAMINA;
    ApplyDebugEnemyStartHp();
    // 撮影・調整用: dev_settings.ini の enemy_invincible=1 / player_invincible=1 で最初から無敵にする
    // 当たって演出は出るが、体力だけ減らない。デバッグ表示の「戦闘」タブでも切り替えられる
    m_combat.SetEnemyDebugInvincible(GetDevSetting("enemy_invincible", "0") == "1");
    m_combat.SetPlayerDebugInvincible(GetDevSetting("player_invincible", "0") == "1");
    // 難易度の調整用: auto_play=0〜3 で、腕前を決めた自動のプレイヤーに戦わせる (AutoPlayer.h)
    // gameloop=0 なら決着のたびにこのシーンが作り直されるので、auto_play_fights 試合を終えたらここで閉じる
    try { m_autoPlayLevel = std::stoi(GetDevSetting("auto_play", "-1")); }
    catch (...) { m_autoPlayLevel = -1; }
    if (m_autoPlayLevel >= 0)
    {
        int fights = 20;
        try { fights = std::stoi(GetDevSetting("auto_play_fights", "20")); }
        catch (...) {}
        if (g_autoPlayFightIndex >= fights)
            PostQuitMessage(0);
    }
    // 確認・撮影用: hit_shapes=1 で、部位ごとの当たり判定の形を最初から描く(当たり判定タブの「当たり判定の形を描く」と同じ)
    // hit_shapes=2 なら「物陰でも透けて見せる」も入れる(敵の体の下に入ったプレイヤーの形を見るため)
    {
        const std::string hitShapes = GetDevSetting("hit_shapes", "0");
        if (hitShapes == "1" || hitShapes == "2")
            m_drawAttackCollisionDebug = true;
        if (hitShapes == "2")
            m_drawAttackCollisionXray = true;
    }
    // 比較用: enemy_foot_plant=0 で尾回転の足の固定を切り、足が流れる回り方と見比べられるようにする
    m_enemyFootPlantEnabled = GetDevSetting("enemy_foot_plant", "1") != "0";
    m_enemyTurnStepSeconds = std::stof(GetDevSetting("enemy_turn_step_seconds", "0.20"));
    m_enemyTurnStepDistance = std::stof(GetDevSetting("enemy_turn_step_distance", "0.42"));
    // 調整用: time_scale=0.25 のように書くと、最初からゆっくり動かす(F7 で変えられる)
    try { m_debugTimeScale = std::clamp(std::stof(GetDevSetting("time_scale", "1")), 0.05f, 1.0f); }
    catch (...) { m_debugTimeScale = 1.0f; }
    m_debugTimeFrozen = false;
    m_debugStepRequested = false;
    // 剣の軌跡。刃のワールド座標だけを渡す作りなので、
    // 武器やキャラクターのモデルが変わっても初期化はこのままでよい
    m_playerWeaponTrail.Initialize();
    // 反撃の受付中の剣の光。刃を包む光・芯・剣先のきらめきの3枚
    m_counterSwordGlowBatch.Initialize(8);
    m_hitEffect.Initialize();
    m_enemyFireball.Initialize();
    m_enemyMotionFx.Initialize();
    m_enemyDrool.Initialize();
    // 尾は回転で大きく弧を描くので、剣より長く残して通り道を読ませる
    m_enemyTailTrail.Initialize(32, 0.24f);
    m_enemyHeadTrail.Initialize(24, 0.22f);
    // 床の上面の高さは ARENA_FLOOR_TOP_Y (-0.29) にする
    // 距離感が分かりやすいよう、色はトレーニングステージ風にする
    // デバッグ表示の「撮影・調整用」から石の色合いへ切り替えられる
    // 形は壁の多角形に合わせる(壁の外へはみ出さない)
    m_arenaFloor.Initialize(
        ARENA_RADIUS, ARENA_WALL_SEGMENTS, ARENA_WALL_DEPTH, ARENA_FLOOR_TOP_Y, ArenaFloor::TrainingPalette());
    // 床の見た目(既定は砂+薄い線)。撮影・比較用に dev_settings.ini の floor=sand / grid でも選べる
    {
        const std::string floorSetting = GetDevSetting("floor", "sand_lines");
        if (floorSetting == "sand")
            m_arenaFloor.SetSurface(ArenaFloor::Surface::Sand);
        else if (floorSetting == "grid")
            m_arenaFloor.SetSurface(ArenaFloor::Surface::Grid);
    }

    // 大型の敵は、戦闘カメラを引いて注視点を上げ、頭が画面の上で切れないようにする
    // 倍率2(背丈がプレイヤーの約1.8倍)で距離1.5倍・注視点1.35倍がちょうど頭まで収まった(撮影で確認)ので、
    // その間を倍率に比例させる。倍率1 (Cethiel) では引きも注視点の上げも無い
    {
        const float extra = std::max(Combat::EnemyReachScale() - 1.0f, 0.0f);
        m_camera.SetFramingScale(1.0f + 0.5f * extra, 1.0f + 0.35f * extra);
    }
    m_camera.Init();
    // 壁の内面(円で近似すると多角形の内側に収まる)より手前
    // カメラの手前の描画範囲(ニア面の角まで約1.3)が壁にかからないだけの余白を残す
    m_camera.SetBoundaryRadius(ARENA_RADIUS - ARENA_WALL_DEPTH * 0.5f - 2.0f);
    // ロックオン中に壁を背にしたら横へ回り込むための円。UpdateArenaCameraCollision と同じ円を使う
    // dev_settings.ini の camera_wall_slide=0 で回り込みを切る(壁際でカメラの距離を縮めるだけの動きと見比べる用)
    m_camera.SetWallSafeRadius(GetDevSetting("camera_wall_slide", "1") != "0" ? CAMERA_WALL_SAFE_RADIUS : 0.0f);
    // 攻撃中の寄せは、この基準距離からの相対で決める
    // カメラ側の既定値を正としておくことで、片方だけ書き換えたときのズレを防ぐ
    m_cameraBaseDistance = m_camera.GetLookDistance();
    m_cameraDistanceCurrent = m_cameraBaseDistance;
    m_cameraBaseTargetHeight = m_camera.GetTargetHeight();

    // 古い物理のデバッグ表示で、ローカル軸を描く長さ100の線分
    m_segments[0] = std::make_unique<Segment>(Vector3(0, 0, 0), Vector3(100, 0, 0));
    m_segments[1] = std::make_unique<Segment>(Vector3(0, 0, 0), Vector3(0, 100, 0));
    m_segments[2] = std::make_unique<Segment>(Vector3(0, 0, 0), Vector3(0, 0, 100));

    // 登録済みの名前は登録し直されない(ResourceManager::Register)。登録済みならコンパイルも省く
    // シェーダーのコンパイルは読み込みの中で一番時間がかかる(1組で約0.3秒)
    if (!ShaderManager::Contains("Shader3DSkin") || !ShaderManager::Contains("Shader3D"))
    {
        std::unique_ptr<CShader> shader{};
        shader = std::make_unique<CShader>();
        shader->Create(
            "shader/vertexLightingVS.hlsl",         // 頂点シェーダー
            "shader/vertexLightingPS.hlsl"          // ピクセルシェーダー
        );
        ShaderManager::Register<CShader>("Shader3D", std::move(shader));

        std::unique_ptr<CShader> skinShader = std::make_unique<CShader>();
        // LBS と DQS を組み合わせたスキニング。LBS だけでは捻りで体積が潰れ、攻撃モーションで腕や胴を大きく回すと形が崩れる
        // LBS だけの版と比べる場合は、TitleScene の登録と合わせて vertexLightingOneSkinVSSafe.hlsl を使う
        skinShader->Create(
            "shader/vertexLightingOneSkinVSHybrid.hlsl",
            "shader/vertexLightingSkinPS.hlsl"
        );
        ShaderManager::Register<CShader>("Shader3DSkin", std::move(skinShader));
    }

    // 撮影・調整用の連続保存(dev_settings.ini の capture_dir / capture_start / capture_interval /
    // capture_count / capture_exit)。保存の手順は CaptureFrameIfRequested にある
    {
        const std::string dir = GetDevSetting("capture_dir", "");
        if (!dir.empty())
        {
            m_captureDir.assign(dir.begin(), dir.end()); // 英数字のパスだけを想定している
            m_captureStartSeconds = std::stof(GetDevSetting("capture_start", "0"));
            m_captureIntervalSeconds = std::stof(GetDevSetting("capture_interval", "0.1"));
            m_captureCount = std::stoi(GetDevSetting("capture_count", "30"));
            m_captureExit = GetDevSetting("capture_exit", "0") == "1";
            m_captureIntro = GetDevSetting("capture_intro", "0") == "1";
            m_captureFlight = GetDevSetting("capture_flight", "0") == "1";
            m_captureUi = GetDevSetting("capture_ui", "0") == "1";
            m_captureHitFit = GetDevSetting("capture_hit_fit", "0") == "1";
        }
    }
    // 戦闘記録と、回避中の攻撃入力の自動確認(GameScene.h の OpenCombatLog・UpdateInputProbe を参照)
    OpenCombatLog();
    m_holdAttackBufferDuringDodge = GetDevSetting("dodge_attack_buffer_hold", "1") != "0";
    {
        m_inputProbeEnabled = GetDevSetting("input_probe", "") == "dodge_attack";
        m_inputProbeExit = GetDevSetting("input_probe_exit", "0") == "1";
        m_inputProbeOffsets.clear();
        m_inputProbeIndex = -1;
        m_inputProbeTime = 0.0f;
        m_inputProbeAttackSent = false;
        if (m_inputProbeEnabled)
        {
            // 既定は回避の前半・後半・終わった後。回避は0.50秒、予約は0.30秒
            std::string offsets = GetDevSetting("input_probe_offsets", "0.05,0.10,0.15,0.20,0.25,0.30,0.35,0.40,0.45,0.55");
            size_t begin = 0;
            while (begin < offsets.size())
            {
                const size_t comma = offsets.find(',', begin);
                const std::string item = offsets.substr(begin, comma == std::string::npos ? std::string::npos : comma - begin);
                if (!item.empty())
                    m_inputProbeOffsets.push_back(std::stof(item));
                if (comma == std::string::npos)
                    break;
                begin = comma + 1;
            }
        }
    }
    // 敵の攻撃を1種類に固定する(dev_settings.iniの force_enemy_attack=slam|bite|sweep|spin|fireball|charge)
    // 3種類の構えを見比べるとき、通常の選択では狙った攻撃が出るまで待つことになるため
    // 未指定なら通常どおり敵AIが選ぶ。デバッグ表示のチェックボックスからも切り替えられる
    {
        const std::string forced = GetDevSetting("force_enemy_attack", "");
        if (forced == "slam" || forced == "bite" || forced == "sweep" || forced == "spin" ||
            forced == "fireball" || forced == "charge")
        {
            m_forceEnemyAttack = true;
            m_forcedEnemyAttackIndex =
                forced == "bite" ? 1 : forced == "sweep" ? 2 : forced == "spin" ? 3 :
                forced == "fireball" ? 4 : forced == "charge" ? 5 : 0;
        }
    }
    // 技(コンボの各段・ダッシュ攻撃)のクリップと時間は、攻撃のタイムラインのファイルから読む
    // (assets/data/attack_timeline.txt。ゲーム内のタイムラインエディター(F6)で編集・保存する)
    // ファイルが無ければ Combat::DefaultPlayerAttack() の既定値を使う
    // クリップを替えると判定の時間も見直す必要があるため、クリップの選択もエディターで行い、その場で判定を合わせ直せるようにする
    // 読むのは起動して最初の1回だけ。リトライでこのシーンを作り直すたびに読み直すと、
    // エディターで調整して保存していない値が、ファイルの値で上書きされて消えてしまう
    // 技の既定値とファイルはプレイヤーのモデルごとに分かれている(クリップの骨格が違うため)
    // 騎士は assets/data/attack_timeline_knight.txt(Combat::DefaultKnightAttack)
    static bool attackTimelineLoaded = false;
    if (!attackTimelineLoaded)
    {
        AttackTimelineFile::SelectSetAndLoad(GetPlayerModelProfile().attackSet);
        attackTimelineLoaded = true;
    }
    LogStartup("game: shaders/settings done");
    // 竜の大きさ (境界) は、静的メッシュを別に読まずにアニメーション用メッシュの頂点から求める (下の「敵のローカル境界球とモデル境界」)
    // 同じ頂点のモデルを2回読むと、Wyvern では約2.7秒余計にかかる
    if (g_loadmodel[0].meshid.empty())
        g_loadmodel[0].meshid = getfilename(g_loadmodel[0].filename);

    // タイトル・リザルトの間に裏で読んでおいたものがあれば受け取る(EnemyPreload)。無ければここで読む
    std::unique_ptr<EnemyPreloadData> preloaded = std::move(m_enemyPreloaded);
    if (preloaded && preloaded->mesh && preloaded->clips)
    {
        m_enemyAnimationMesh = std::move(preloaded->mesh);
        m_enemyAnimationMesh->InitRenderResources();
        m_enemyAnimationData = std::move(preloaded->clips);
        LogStartup("game: enemy model taken from preload");
    }
    else
    {
        m_enemyAnimationMesh = std::make_unique<CAnimationMesh>();
        m_enemyAnimationMesh->Load(m_enemyProfile->meshPath, m_enemyProfile->textureDirectory);
        m_enemyAnimationData = std::make_unique<CAnimationData>();
        EnemyPreload::LoadEnemyClips(*m_enemyAnimationData, *m_enemyProfile);
        LogStartup("game: enemy model loaded");
    }
    m_enemyAnimationMesh->SetUseAnimationScaleKeys(m_enemyProfile->useAnimationScaleKeys);
    // 接地の計算(GetAnimatedLowestLocalHeight)は毎フレーム全頂点をスキニングし直す
    // Wyvern は頂点が多い(Cethiel の数十倍)ので、間引いた頂点で最下点を求める
    m_enemyAnimationMesh->SetGroundingSampleBudget(8000);
    m_enemyBoneComb.Create();
    // クリップはモデルの表から EnemyPreload::LoadEnemyClips が決まった名前で読んである
    // ファイルが無かったクリップは読まれていないので nullptr のままにする
    const auto loadEnemyClip = [this](const std::string& path, const char* name) -> aiAnimation*
    {
        if (path.empty() || !m_enemyAnimationData->HasAnimation(name))
            return nullptr;
        return m_enemyAnimationData->GetAnimation(name, 0);
    };
    m_enemyIdleAnimation = loadEnemyClip(m_enemyProfile->idleClip, "idle");
    m_enemyWalkAnimation = loadEnemyClip(m_enemyProfile->walkClip, "walk");
    m_enemyRunAnimation = loadEnemyClip(m_enemyProfile->runClip, "run");
    m_enemyAttackAnimation = loadEnemyClip(m_enemyProfile->attackClip, "attack");
    m_enemyDieAnimation = loadEnemyClip(m_enemyProfile->dieClip, "die");
    m_enemyFlyAnimation = loadEnemyClip(m_enemyProfile->flyClip, "fly");
    m_enemyAttackClipAnimations[0] = loadEnemyClip(m_enemyProfile->slamClip.clipFile, "attack_slam");
    m_enemyAttackClipAnimations[1] = loadEnemyClip(m_enemyProfile->biteClip.clipFile, "attack_bite");
    m_enemyAttackClipAnimations[2] = loadEnemyClip(m_enemyProfile->sweepClip.clipFile, "attack_sweep");
    m_enemyRoarAnimation = loadEnemyClip(m_enemyProfile->roarClip, "roar");
    m_enemyTurnLeftAnimation = loadEnemyClip(m_enemyProfile->turnLeftClip, "turn_left");
    m_enemyTurnRightAnimation = loadEnemyClip(m_enemyProfile->turnRightClip, "turn_right");
    m_enemyTailSpinAnimations[0] = loadEnemyClip(m_enemyProfile->tailSpinLeftClip, "tail_spin_left");
    m_enemyTailSpinAnimations[1] = loadEnemyClip(m_enemyProfile->tailSpinRightClip, "tail_spin_right");
    // 左右どちらかしか無いと片方の向きだけ回り方が変わるので、両方そろったときだけ使う
    if (m_enemyTailSpinAnimations[0] == nullptr || m_enemyTailSpinAnimations[1] == nullptr)
        m_enemyTailSpinAnimations[0] = m_enemyTailSpinAnimations[1] = nullptr;
    enemy::setTailSpinFromClip(m_enemyTailSpinAnimations[0] != nullptr);
    m_enemyTailSpinClipWasActive = false;
    m_enemyDamageAnimation = loadEnemyClip(m_enemyProfile->damageClip, "damage");
    m_enemyThreatAnimation = loadEnemyClip(m_enemyProfile->threatClip, "threat");
    m_enemyWeakWalkAnimation = loadEnemyClip(m_enemyProfile->weakWalkClip, "weak_walk");
    // 怯みをクリップで見せるときは、手続きの前後の傾きを足さない(のけぞりはクリップにある)
    enemy::setFlinchFromClip(m_enemyDamageAnimation != nullptr);
    // 威嚇のクリップが無いモデルは威嚇しない(手続きの姿勢だけでは、ただ止まっているように見える)
    enemy::setThreatEnabled(m_enemyThreatAnimation != nullptr);
    // 弱り具合は瀕死の歩き(crawl)と息づかいで見せる。全身を傾ける古い手続きの姿勢は重ねない
    enemy::setConditionFromClip(m_enemyWeakWalkAnimation != nullptr);
    // 足で立たせるために、足の骨から足の裏までの厚みを測っておく
    MeasureEnemyFootClearance();
    // 足で立たせるモデルで、胸を動かしても前足を地面に残せる(胸の骨と前足首の骨がある)なら、
    // 火球の反る・突き出す傾きを全身ではなく胸で見せる(全身を傾けると片側の2本が床から浮く)
    enemy::setAttackTiltOnChest(m_enemyFootClearance > 0.0f &&
        m_enemyProfile->HasBone(EnemyBone::BreathSpine) &&
        m_enemyProfile->HasBone(EnemyBone::FrontAnkleL) && m_enemyProfile->HasBone(EnemyBone::FrontAnkleR));
    // 咆哮・攻撃の動きをクリップで見せるときは、敵の側で手続きの姿勢(全身の傾き・首やあごの構え)を足さない
    enemy::setClipDrivenPoses(
        m_enemyRoarAnimation != nullptr,
        std::any_of(m_enemyAttackClipAnimations.begin(), m_enemyAttackClipAnimations.end(),
            [](const aiAnimation* clip) { return clip != nullptr; }));
    // 懐の相手には、攻撃ごとのクリップで振る部位が届く距離まで下がってから振る
    // クリップを読み込めなかった攻撃は共通のクリップで頭を振るため、間合いを取り直さない
    for (const Combat::EnemyAttackKind kind :
        { Combat::EnemyAttackKind::Slam, Combat::EnemyAttackKind::Bite, Combat::EnemyAttackKind::Sweep })
    {
        const EnemyAttackClipBinding* binding = EnemyAttackBindingFor(kind);
        enemy::setAttackStandDistance(kind,
            binding != nullptr ? binding->minStandDistance : 0.0f,
            binding != nullptr ? binding->standDistance : 0.0f);
    }
    // 怒っている間の叩き付けの2連は、2発目の左前脚の振り下ろしを右前脚のクリップの左右反転で見せる
    // 叩き付けの専用クリップ、左右の骨の組、左前脚の爪の骨が揃うモデルでだけ出す
    {
        const EnemyAttackClipBinding* slamBinding = EnemyAttackBindingFor(Combat::EnemyAttackKind::Slam);
        enemy::setSlamComboEnabled(slamBinding != nullptr && slamBinding->comboClipStart > 0.0f &&
            slamBinding->strikePart == EnemyStrikePart::RightClaw &&
            m_enemyProfile->HasBone(EnemyBone::LeftClaw) && m_enemyProfile->HasBone(EnemyBone::FrontLowerL) &&
            m_enemyAnimationMesh != nullptr && m_enemyAnimationMesh->CanMirrorPose());
    }
    m_enemyComboMirrored = false;
    m_enemyGenericBlend = false;
    LogStartup("game: enemy clips loaded");
    m_enemyPreviousTimeDrivenClip = nullptr;
    m_enemyLocomotionPreviousValid = false;
    m_enemyLocomotionSpeed = 0.0f;
    // 最初は立ち姿勢(待機の最初のコマ。4本の足がすべて地面に着いた構え)
    if (m_enemyWalkAnimation != nullptr || m_enemyIdleAnimation != nullptr)
    {
        m_enemyAnimationMesh->SetCurentAnimation(
            m_enemyIdleAnimation != nullptr ? m_enemyIdleAnimation : m_enemyWalkAnimation);
        m_enemyAnimationMesh->Update(m_enemyBoneComb, m_enemyAnimationFrame);
    }
    else
    {
        m_enemyAnimationMesh->UpdateManualPose(m_enemyBoneComb, {});
    }
    m_enemyBoneComb.Update();

    // 敵のローカル境界球とモデル境界を作成する
    {
        const CStaticMesh* mesh = m_enemyAnimationMesh.get();
        if (mesh == nullptr || mesh->GetVertices().empty())
        {
            m_localbsenemy = { Vector3(0, 0, 0), 0.0f };
            m_localEnemyMeshBounds = {
                Vector3(0.0f, 0.0f, 0.0f),
                Vector3(0.0f, 0.0f, 0.0f) };
        }
        else
        {
            const std::vector<VERTEX_3D>& vertices = mesh->GetVertices();
            std::vector<Vector3> vs;
            vs.reserve(vertices.size());
            for (const auto& v : vertices) {
                vs.push_back(v.Position);
            }
            SRT srt{};
            m_localbsenemy = GM31::GE::Collision::calcBSphere(vs, srt);
            m_localEnemyMeshBounds =
                GM31::GE::Collision::BuildLocalAABBFromVertices(vs);
        }
        // プレイヤーと押し合う球を胴の大きさにする(モデルの表に胴の球があるとき)
        // モデル全体を包む球のままだと、尾と翼まで含んで半径が100を超え、頭へ近づけない
        if (m_enemyProfile->bodyCollisionRadius > 0.0f)
        {
            m_localbsenemy = {
                Vector3(0.0f, 0.0f, m_enemyProfile->bodyCollisionForward),
                m_enemyProfile->bodyCollisionRadius };
        }
    }
    m_outskirts.Initialize();

    m_flightBackdrop.Initialize();

    // 飛来の場面(ローディング画面)。タイトル・リザルトから来たときだけ流す
    // 本編だけで動かしているとき(gameloop=0・F1)は、調整のたびに待たされないよう流さない
    // 調整・撮影用: dev_settings.ini の flight_intro=1 でいつでも流せる
    const bool playFlight = GameFlow::ConsumeFlightIntroRequest() || GetDevSetting("flight_intro", "0") == "1";
    if (playFlight && GetDevSetting("no_enemy", "0") != "1")
    {
        // ドラゴンが飛んでいる間に、残りを裏のスレッドで読む。終わると UpdateDragonFlight が仕上げを呼ぶ
        m_flightActive = true;
        m_flightTime = 0.0f;
        m_flightDiveTime = 0.0f;
        m_flightFlapPhase = 0.0f;
        UpdateDragonFlight(0.0f);
        LogStartup("game: flight scene started");
        m_loadFuture = std::async(std::launch::async, [this]() { LoadPlayerAssetsOnWorker(); });
        return;
    }
    LoadPlayerAssetsOnWorker();
    FinishSceneInit();
}

//----------------------------------------------------------------------------
//! 裏のスレッドで、シェーダーのコンパイルとモデル・クリップのファイル解析を行う
//! @detail ここで使ってよいのは、描画コンテキスト (ID3D11DeviceContext) に触らない処理だけです。
//!         デバイス (ID3D11Device) はスレッドをまたいで使えますが、描画コンテキストはメインスレッドの描画に使われています。
//!         CShader::Create と、CStaticMesh::Load・CAnimationMesh::LoadWithoutRenderResources はデバイスだけを使います。
//!         CMaterial::Create・CStaticMeshRenderer::Init は描画コンテキストを使うため、ここでは呼ばず FinishSceneInit で呼びます。
//!         AssimpPerse はグローバル変数へ読み込むため、モデルの読み込みは同時に1つだけで、この間メインスレッドではモデルを読みません。
//----------------------------------------------------------------------------
void GameScene::LoadPlayerAssetsOnWorker()
{
    const CharacterModelProfile& playerProfile = GetPlayerModelProfile();
    // クリップのファイル名はモデルごとの表 (CharacterModelProfile) から読み出す。ini のキーで差し替えられる
    const auto locomotionClip = [&playerProfile](LocomotionClipSlot slot) {
        return playerProfile.locomotionClips[static_cast<size_t>(slot)];
    };

    // 読むクリップ(ファイルと名前)を先に決めておく。読むかどうかの条件は、下で使うときと同じものをここで1回だけ見る
    std::vector<std::pair<std::string, std::string>> clipLoads;
    clipLoads.emplace_back(locomotionClip(LocomotionClipSlot::WalkForward), "walk");
    clipLoads.emplace_back(locomotionClip(LocomotionClipSlot::RunForward), "run");
    // 待機モーション。idleクリップは何種類かあるので、これもiniで差し替えられるようにする
    clipLoads.emplace_back(GetDevSetting("idle", playerProfile.idleClip), "idle");
    for (int index = 0; index < 3; ++index)
    {
        clipLoads.emplace_back(Combat::PlayerComboStepOf(false, index + 1).clipFile, "weak_attack_" + std::to_string(index + 1));
        clipLoads.emplace_back(Combat::PlayerComboStepOf(true, index + 1).clipFile, "heavy_attack_" + std::to_string(index + 1));
    }
    // 移動のブレンドツリーの8本(左右が逆に見える場合は dev_settings.ini で差し替えられる。キーは LocomotionClipKey)
    // 無いクリップ(ファイル名が空)は読まない。同じ歩調の前向きクリップで代用される
    std::array<bool, static_cast<size_t>(LocomotionClipSlot::Count)> hasBlendClip{};
    for (size_t index = 0; index < hasBlendClip.size(); ++index)
    {
        const auto slot = static_cast<LocomotionClipSlot>(index);
        const std::string file = GetDevSetting(LocomotionClipKey(slot), locomotionClip(slot));
        hasBlendClip[index] = !file.empty();
        if (hasBlendClip[index])
            clipLoads.emplace_back(file, std::string("blend_") + LocomotionClipKey(slot));
    }
    // 被弾ののけぞり。手持ちのクリップにある「impact」を使う(新規アセットは追加しない)
    const std::string impactFile = GetDevSetting("impact", playerProfile.impactClip);
    if (!impactFile.empty())
        clipLoads.emplace_back(impactFile, "impact");
    // ダッシュ攻撃 (走りながら弱攻撃) は、走りの勢いのまま踏み込んで斬る技
    clipLoads.emplace_back(Combat::PlayerDashAttackStep().clipFile, "dash_attack");
    // 力尽きるモーション(決着の演出)。dev_settings.ini の death で差し替えて見比べられる
    // 騎士には力尽きるクリップが無いので、そのときは設定しない(立ったまま決着の演出になる)
    const std::string deathFile = GetDevSetting("death", playerProfile.deathClip);
    if (!deathFile.empty())
        clipLoads.emplace_back(deathFile, "death");
    // 回避の前転。クリップが無い(読めない)ときはプログラムで組んだ前転になる
    // dev_settings.ini の dodge で差し替えて見比べられる(dodge=none でプログラムの前転)
    const std::string dodgeFile = GetDevSetting("dodge", playerProfile.dodgeClip);
    const bool hasDodgeClip = !dodgeFile.empty() && dodgeFile != "none" && std::filesystem::exists(dodgeFile);
    if (hasDodgeClip)
        clipLoads.emplace_back(dodgeFile, "dodge");

    // シェーダー・クリップ・騎士のモデルは互いに使わないので、3本に分けて同時に読む
    // 保存ファイル (cache/) の無い初回 (別の PC で最初に起動したときなど) は、順に読むと Debug 版で約7秒かかる
    // (シェーダー約1.7秒・モデル約3.7秒・クリップ17本約1.7秒)
    // - クリップは CAnimationData が1つずつ自分の Assimp::Importer で読むので、モデルの読み込み(AssimpPerse の共有の
    //   作業領域を LoadMutex で守っている)と同時に動いてよい(敵の先読み EnemyPreload も同じ形で読んでいる)
    // - m_playerAnimationData はクリップのスレッドだけが触り、受け取るまで(get)ほかからは触らない
    // - シェーダーと光のにじみ・モーションブラーの準備はデバイスしか使わない(ShaderBlobCache は中で排他している)
    std::future<void> clipsLoaded = std::async(std::launch::async, [this, &clipLoads]() {
        for (const auto& [file, name] : clipLoads)
            m_playerAnimationData.LoadAnimation(file, name);
    });
    std::future<void> shadersLoaded = std::async(std::launch::async, [this]() {
        // 影生成パス用の深度専用シェーダー
        // 本描画とは別に、ライトから見た深度だけを書き込むために使う
        m_shadowDepthShader.Create(
            "shader/shadowDepthVS.hlsl",
            "shader/shadowDepthPS.hlsl");
        m_shadowDepthSkinShader.Create(
            "shader/shadowDepthSkinVS.hlsl",
            "shader/shadowDepthPS.hlsl");
        m_motionBlur.Init();
        m_motionBlurEnabled = GetDevSetting("motion_blur", "1") != "0";
        {
            const std::string blurStrength = GetDevSetting("motion_blur_strength", "");
            if (!blurStrength.empty())
                m_motionBlur.SetStrength(std::stof(blurStrength));
        }
        m_motionBlur.SetDebugViewEnabled(GetDevSetting("motion_blur_debug", "0") == "1");
        // エフェクトの光のにじみ。消すと光る板だけになる(見比べ用)
        EffectGlow::Get().Init();
        EffectGlow::Get().SetEnabled(GetDevSetting("effect_glow", "1") != "0");
        {
            const std::string glowIntensity = GetDevSetting("effect_glow_intensity", "");
            if (!glowIntensity.empty())
                EffectGlow::Get().SetIntensity(std::stof(glowIntensity));
        }
        // 咆哮の声の圧を見せる画面の歪み。roar_distortion=0 で消せる(見比べ用)
        m_roarDistortion.Init();
        m_roarDistortion.SetEnabled(GetDevSetting("roar_distortion", "1") != "0");
    });
    // 見た目の石の壁。m_walls と同じ並び・大きさで作る(衝突は m_walls のまま)
    // 2K の画像の展開に約0.13秒かかり、メインスレッドで読むと飛来の場面の途中で画面が止まる (Release 版の実測)
    std::future<void> stoneWallLoaded = std::async(std::launch::async, [this]() {
        m_arenaStoneWall.LoadOnWorker(ARENA_RADIUS, ARENA_WALL_SEGMENTS, ARENA_WALL_HEIGHT, ARENA_WALL_DEPTH);
    });

    m_playerAnimationMesh = std::make_unique<CAnimationMesh>();
    m_playerAnimationMesh->LoadWithoutRenderResources(g_loadmodel[0].filename, g_loadmodel[0].texdirectoryname);
    m_playerAnimationMesh->ApplyModelProfile(playerProfile);
    // 前転中と倒れている間は、接地を頂点の最下点(GetAnimatedLocalMinY)で求めるので、毎フレーム全頂点をCPUで変形する
    // 騎士は頂点が多く、Debug ビルドで全頂点を変形すると前転の間ずっと1フレームに約39ミリ秒かかり、前転のたびに止まる (実測)
    // 敵と同じく、間引いた頂点で最下点を求める (間引いた後は約4.5ミリ秒)
    m_playerAnimationMesh->SetGroundingSampleBudget(8000);
    m_playerAnimator.Initialize(*m_playerAnimationMesh, playerProfile);
    // 部位ごとの受ける形(頭・胴・腕・脚)を作る骨を、モデルの表から選んでおく
    ResolvePlayerJointBones();

    // ここから下はクリップを使うので、読み終わるのを待つ
    clipsLoaded.get();
    m_playerWalkAnimation = m_playerAnimationData.GetAnimation("walk", 0);
    aiAnimation* playerRunAnimation = m_playerAnimationData.GetAnimation("run", 0);
    std::array<aiAnimation*, 3> weakAttackAnimations{};
    std::array<aiAnimation*, 3> heavyAttackAnimations{};
    for (int index = 0; index < 3; ++index)
    {
        const std::string weakName = "weak_attack_" + std::to_string(index + 1);
        const std::string heavyName = "heavy_attack_" + std::to_string(index + 1);
        weakAttackAnimations[index] = m_playerAnimationData.GetAnimation(weakName.c_str(), 0);
        heavyAttackAnimations[index] = m_playerAnimationData.GetAnimation(heavyName.c_str(), 0);
    }
    aiAnimation* playerIdleAnimation = m_playerAnimationData.GetAnimation("idle", 0);
    m_playerAnimator.SetLocomotionAnimations(m_playerWalkAnimation, playerRunAnimation);

    // 移動のブレンドツリー。前後左右 × 歩き/走り の8本を速度で混ぜる
    // どのクリップをどの方向へ使うかはモデルごとの表(CharacterModelProfile::locomotionClips)
    {
        // 並び順は CCharacterAnimator の [方向(前,右,後,左) x 2 + 歩調(歩き,走り)] に合わせる
        std::array<aiAnimation*, 8> blendClips{};
        static_assert(std::tuple_size_v<decltype(blendClips)> == static_cast<size_t>(LocomotionClipSlot::Count));
        for (size_t index = 0; index < blendClips.size(); ++index)
        {
            if (!hasBlendClip[index])
                continue; // 無いクリップは同じ歩調の前向きクリップで代用される
            const auto slot = static_cast<LocomotionClipSlot>(index);
            const std::string name = std::string("blend_") + LocomotionClipKey(slot);
            blendClips[index] = m_playerAnimationData.GetAnimation(name.c_str(), 0);
        }
        m_playerAnimator.SetLocomotionBlendSpace(
            *m_playerAnimationMesh,
            playerProfile.modelScale.y,
            blendClips,
            player::LOCOMOTION_WALK_GAIT_SPEED,
            player::LOCOMOTION_RUN_GAIT_SPEED);
    }
    m_playerAnimator.SetIdleAnimation(playerIdleAnimation);
    m_playerAnimator.SetAttackAnimations(weakAttackAnimations, heavyAttackAnimations);
    if (!impactFile.empty())
        m_playerAnimator.SetImpactAnimation(m_playerAnimationData.GetAnimation("impact", 0));
    m_playerAnimator.SetDashAttackAnimation(m_playerAnimationData.GetAnimation("dash_attack", 0));
    if (!deathFile.empty())
    {
        m_playerAnimator.SetDeathAnimation(m_playerAnimationData.GetAnimation("death", 0));
        m_playerAnimator.SetDeathRootMotionScale(playerProfile.deathRootMotion ? 1.0f : 0.0f);
    }
    else
    {
        m_playerAnimator.SetDeathAnimation(nullptr);
    }
    m_playerAnimator.SetDodgeAnimation(hasDodgeClip ? m_playerAnimationData.GetAnimation("dodge", 0) : nullptr);
    // 比較用: dodge_inertia=0 で、攻撃から前転へのつなぎを止まった姿勢からの補間にする
    m_playerAnimator.GetDodgeInertiaSettings().enabled = GetDevSetting("dodge_inertia", "1") != "0";

    // 攻撃中の腰の回転の取り込み方(調整用)。0=取り込まない / 1=バインド姿勢からの変化 / 2=クリップのまま
    m_playerAnimator.SetAttackHipsRotationMode(std::stoi(GetDevSetting(
        "attack_hips_rotation", std::to_string(playerProfile.attackHipsRotationMode))));
    if (playerIdleAnimation == nullptr)
        std::cout << "[Player] idle animation not loaded" << std::endl;
    if (m_playerWalkAnimation == nullptr)
        std::cout << "[Player] walk animation not loaded" << std::endl;
    if (playerRunAnimation == nullptr)
        std::cout << "[Player] run animation not loaded" << std::endl;
    shadersLoaded.get();
    stoneWallLoaded.get();
    // 飛来の場面の裏で読むときは、ここで読み込みが終わる(ローディングの長さを見るため)
    LogStartup("game: worker assets loaded");
}

//----------------------------------------------------------------------------
//! 読み込みの仕上げとして、描画コンテキストを使う準備と読み込んだものを使う初期化をメインスレッドで行う
//! @detail 飛来の場面の途中で動くため、時間のかかる処理はここへ置かず裏のスレッドで行います。
//----------------------------------------------------------------------------
void GameScene::FinishSceneInit()
{
    const CharacterModelProfile& playerProfile = GetPlayerModelProfile();
    m_playerAnimationMesh->InitRenderResources();

    // 攻撃のタイムラインエディター(F6)。クリップの読み込みとイベントの再生はこのシーンが受け持つ
    m_timelineEditor.Initialize({
        [this](Combat::PlayerAttackSlot slot) { return ReloadAttackClip(slot); },
        [this](const Combat::TimelineEvent& event) { FireTimelineEvent(event); },
    });
    m_playerBoneComb.Create();
    // 最初の描画前に立ち姿を適用する
    // 空の姿勢のままだと、更新が止まったフレームでモデルがTポーズになるためである
    m_playerAnimator.Update(
        *m_playerAnimationMesh,
        m_playerBoneComb,
        CharacterAnimationState{ false, false, false, 0.0f });

    m_player = std::make_unique<player>(this);
    m_player->init();
    SRT playerModelSrt = m_player->getSRT();
    // Fallen Paladinは小さい単位で作られているため、ゲーム内表示の基準倍率を10にする
    // 下で同じ頂点とSRTからOBBを作り直し、表示倍率と衝突寸法を一致させる
    playerModelSrt.scale = playerProfile.modelScale;
    m_player->setSRT(playerModelSrt);

    // 壁パネルを重ねて闘技場の外周を作る
    // 通常のm_wallsへ登録することで、プレイヤー移動、敵AI、回避距離、
    // 衝突デバッグが同じ境界を共有する
    m_walls.clear();
    m_walls.reserve(ARENA_WALL_SEGMENTS);
    for (int i = 0; i < ARENA_WALL_SEGMENTS; ++i)
    {
        const float angle = (2.0f * PI * static_cast<float>(i)) /
            static_cast<float>(ARENA_WALL_SEGMENTS);
        std::unique_ptr<wall> arenaWall = std::make_unique<wall>(this);
        arenaWall->init();
        SRT wallSrt{};
        wallSrt.pos = Vector3(
            std::sinf(angle) * ARENA_RADIUS,
            ARENA_WALL_HEIGHT * 0.5f,
            std::cosf(angle) * ARENA_RADIUS);
        wallSrt.rot.y = angle;
        arenaWall->setSRT(wallSrt);
        arenaWall->setheight(ARENA_WALL_HEIGHT);
        arenaWall->setwidth(ARENA_WALL_WIDTH);
        arenaWall->calcEqation();
        m_walls.push_back(std::move(arenaWall));
    }
    m_arenaStoneWall.FinishOnMainThread();

    m_enemies.reserve(INITIAL_ENEMYNUM);
    for (int ecnt = 0; ecnt < INITIAL_ENEMYNUM; ecnt++) {       Vector3 enemyPos = m_enemyIntroLandingPosition;         float enemyRotY = 0.0f;         m_enemies.push_back(createEnemyObject(this, m_player.get(), enemyPos, enemyRotY, m_enemyModelScale));   }
    // 調整用: dev_settings.ini の no_enemy=1 で敵を置かずに始める(素振りでモーションを確かめるため)
    // 敵の境界の計算にはモデルが要るので、敵は一度作ってから外す
    const bool startWithoutEnemy = GetDevSetting("no_enemy", "0") == "1";
    StartEnemyIntro();
    // プレイヤーのローカル境界球とモデル境界を作成する
    {
        // 大きさは、同じモデルを静的メッシュとしてもう1回読まずに、アニメーション用メッシュの頂点から求める
        // どちらも頂点を変換せずに読むため中身は同じ頂点で、騎士ではもう1回読むと読み込みが約3.5秒 (Debug 版) 長くなる
        const CStaticMesh* mesh = m_playerAnimationMesh.get();
        const std::vector<VERTEX_3D>& vertices = mesh->GetVertices();

        std::vector<Vector3> vs;
        for (auto& v : vertices) {
            vs.push_back(v.Position);
        }

        SRT srt{};
        m_localbsplayer = GM31::GE::Collision::calcBSphere(vs, srt);
        m_localPlayerMeshBounds =
            GM31::GE::Collision::BuildLocalAABBFromVertices(vs);

        // フィールドの高さはy=-0.3である。読み込んだモデルの原点が足元とは
        // 限らないため、実頂点の最小Yから描画専用の持ち上げ量を求める
        // 物理のSRTはy=0のままにし、描画、剣の接続、見た目のOBBだけが
        // getRenderSRT()を使うことで、足をフィールドへ正確に接地させる
        const float playerGroundY = playerProfile.groundY;
        const float playerScaleY = m_player->getSRT().scale.y;
        m_playerGroundY = playerGroundY;
        m_playerStandingGroundOffsetY =
            playerGroundY - m_localPlayerMeshBounds.min.y * playerScaleY;
        m_player->setVisualGroundOffsetY(m_playerStandingGroundOffsetY);
    }

    // 敵は描画時にX軸へ+90度回転させている(ドラゴンのモデルが傾いた姿勢で作られているため)
    // この回転ではローカルの+Zがワールドの-Yへ向くので、「一番低い点」は
    // ローカルAABBのmin.yではなくmax.zで決まる。min.yで計算すると敵が地面から浮いて見える
    {
        const CStaticMesh* enemyMesh = m_enemyAnimationMesh.get();
        if (enemyMesh != nullptr && !enemyMesh->GetVertices().empty())
        {
            const float enemyGroundY = -0.3f;
            m_enemies.front()->setVisualGroundOffsetY(
                enemyGroundY + m_localEnemyMeshBounds.max.z * m_enemyModelScale);
        }
    }
    if (startWithoutEnemy)
        m_enemies.clear();
    // デバッグ表示はまとめて1つのウィンドウへ登録する
    // 個別に登録すると、それぞれが独立したウィンドウとして開いてしまう
    DebugUI::RedistDebugFunction([this]() {
        DrawDebugWindow();
        });
}

//----------------------------------------------------------------------------
//! 調整用の設定があれば、敵を減らした体力から始めて弱り具合の見た目を確かめられるようにする
//----------------------------------------------------------------------------
void GameScene::ApplyDebugEnemyStartHp()
{
    const std::string value = GetDevSetting("enemy_hp", "");
    if (value.empty())
        return;
    try
    {
        m_combat.SetEnemyHpForDebug(std::stof(value));
    }
    catch (const std::exception&)
    {
        // 数値でなければ無視して通常の体力で始める
    }
}

//----------------------------------------------------------------------------
//! デバッグ用のウィンドウと各タブを表示する
//----------------------------------------------------------------------------
void GameScene::DrawDebugWindow()
{
    // マルチビューポートが有効なので、ImGuiのウィンドウ位置は「画面全体の座標」である
    // (10,120)のように小さな値を渡すと、ゲームウィンドウの外側に別のOSウィンドウとして
    // 開いてしまう。ゲーム画面の左上を基準に置くこと
    const ImGuiViewport* mainViewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(
        ImVec2(mainViewport->WorkPos.x + 10.0f, mainViewport->WorkPos.y + 120.0f),
        ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(440.0f, 520.0f), ImGuiCond_FirstUseEver);
    // 位置をimgui.iniへ保存しない。位置は画面全体の座標で保存されるため、
    // 次に起動したときゲームウィンドウが別の場所に開くと、
    // デバッグウィンドウだけが前回の場所(ゲーム画面の外)に取り残される
    // 起動のたびにゲーム画面の左上を基準に置き直す。起動中に動かすのは自由
    if (ImGui::Begin("デバッグ", nullptr, ImGuiWindowFlags_NoSavedSettings))
    {
        // 動きをゆっくり・止めて見る(F7 / F8 / F9 と同じもの)
        ImGui::SetNextItemWidth(160.0f);
        ImGui::SliderFloat("速さ", &m_debugTimeScale, 0.05f, 1.0f, "x%.2f");
        ImGui::SameLine();
        ImGui::Checkbox("止める", &m_debugTimeFrozen);
        ImGui::SameLine();
        if (ImGui::Button("1コマ"))
        {
            m_debugTimeFrozen = true;
            m_debugStepRequested = true;
        }
        ImGui::SameLine();
        if (ImGui::Button("等速"))
        {
            m_debugTimeScale = 1.0f;
            m_debugTimeFrozen = false;
        }
        if (ImGui::BeginTabBar("デバッグタブ"))
        {
            DebugCombat();
            DebugCollision();
            DebugEnemies();
            DebugPlayerSRT();
            DebugCamera();
            DebugAudio();
            DebugWalls();
            ImGui::EndTabBar();
        }
    }
    ImGui::End();

    // 3D空間へ重ねるラベルは、当たり判定タブを開いていなくても描く
    // 見たいのは画面の中のキャラクターであって、タブの中身ではないため
    DrawCollisionWorldLabels();
}

//----------------------------------------------------------------------------
//! シーンを抜けるときに、読み込みの待ち合わせと記録のファイルの後始末をする
//----------------------------------------------------------------------------
void GameScene::dispose()
{
    // 読み込みの途中でシーンを抜けるときは、裏のスレッドが終わるのを待つ
    // 待たないと、このシーンのメンバーへ書き込み続けたまま破棄してしまう
    if (m_loadFuture.valid())
        m_loadFuture.wait();
    m_playerAnimationMesh.reset();
    if (m_captureLog)
    {
        fclose(m_captureLog);
        m_captureLog = nullptr;
    }
    if (m_combatLog)
    {
        fclose(m_combatLog);
        m_combatLog = nullptr;
    }
}


//----------------------------------------------------------------------------
//! デバッグ画面に壁の配置を調整するタブを表示する
//----------------------------------------------------------------------------
void GameScene::DebugWalls()
{
    static int selected_model = 0;

    if (!ImGui::BeginTabItem("壁"))
        return;

    if (ImGui::Button("壁を追加"))
    {
        std::unique_ptr<wall> newWall = std::make_unique<wall>(this);
        newWall->init();
        SRT srt{};
        srt.pos = m_player->getSRT().pos + Vector3(0, 0, 120.0f);
        srt.rot.y = 0.0f;
        newWall->setSRT(srt);
        newWall->setheight(100.0f);
        newWall->setwidth(200.0f);
        newWall->calcEqation();
        m_walls.push_back(std::move(newWall));
        selected_model = static_cast<int>(m_walls.size()) - 1;
    }

    if (m_walls.empty())
    {
        ImGui::Text("壁がありません");
        ImGui::EndTabItem();
        return;
    }

    selected_model = std::clamp(selected_model, 0, static_cast<int>(m_walls.size()) - 1);

    // 壁の名前は Wall_ に3桁の番号を付けた形にし、一覧の並びと番号を対応させる
    std::string preview_str = std::to_string(selected_model);
    if (preview_str.length() < 3) {
        preview_str.insert(0, 3 - preview_str.length(), '0');
    }
    std::string preview_name = "Wall_" + preview_str;

    if (ImGui::BeginCombo("対象の壁", preview_name.c_str()))
    {
        for (int i = 0; i < static_cast<int>(m_walls.size()); ++i)
        {
            const bool is_selected = (selected_model == i);

            // 一覧の各項目の名前は、選んでいる壁ではなく項目の番号 i から作る
            std::string str = std::to_string(i);
            if (str.length() < 3) {
                str.insert(0, 3 - str.length(), '0');
            }

            std::string item_name = std::string("Wall_") + str;

            if (ImGui::Selectable(item_name.c_str(), is_selected))
            {
                selected_model = i;
            }

            // 一覧を開いたときに、選んでいる壁の項目へキーボードの操作が始まるようにする
            if (is_selected)
            {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }

    if (ImGui::Button("この壁を削除") && !m_walls.empty())
    {
        m_walls.erase(m_walls.begin() + selected_model);
        if (m_walls.empty()) {
            selected_model = 0;
        }
        else if (selected_model >= static_cast<int>(m_walls.size())) {
            selected_model = static_cast<int>(m_walls.size()) - 1;
        }
    }

    if (m_walls.empty())
    {
        ImGui::Text("壁がありません");
        ImGui::EndTabItem();
        return;
    }

    selected_model = std::clamp(selected_model, 0, static_cast<int>(m_walls.size()) - 1);

    auto& currentWall = m_walls[selected_model];
    if (!currentWall)
    {
        ImGui::EndTabItem();
        return;
    }

    // スライダーには選んでいる壁の今の値を入れ、操作で変わった値だけを壁へ戻す
    SRT srt = currentWall->getSRT();
    float wallheight = currentWall->getheight();
    float wallwidth = currentWall->getwidth();
    float wallrotationy = srt.rot.y;
    Vector3 wallposition = srt.pos;

    bool isChanged = false;

    isChanged |= ImGui::SliderFloat("高さ", &wallheight, 1.0f, 500.0f);
    isChanged |= ImGui::SliderFloat("幅", &wallwidth, 1.0f, 1000.0f);
    isChanged |= ImGui::SliderFloat("Y軸の回転", &wallrotationy, -PI, PI);
    isChanged |= ImGui::SliderFloat3("位置", &wallposition.x, -1000.0f, 1000.0f);

    if (isChanged)
    {
        srt.pos = wallposition;
        srt.rot.y = wallrotationy;

        currentWall->setSRT(srt);
        currentWall->setwidth(wallwidth);
        currentWall->setheight(wallheight);

        currentWall->calcEqation(); // 当たり判定に使う平面の式を、変えた位置と向きで求め直す
    }

    ImGui::EndTabItem();
}

//----------------------------------------------------------------------------
//! 攻撃ごとの構えの回転を、前のフレームの分を取り消してからクリップの姿勢へ重ねる
//----------------------------------------------------------------------------
void GameScene::ApplyEnemyTellPose(const Combat::EnemyTellPose& tell)
{
    if (!m_enemyAnimationMesh)
        return;
    // 構えが無いときも必ず呼ぶ。前のフレームで重ねた回転を取り消すのは、この呼び出しの中だからである
    // 早く抜けてしまうと、再生中のクリップにキーが無い骨(待機クリップには首の2番目のキーが無い)に
    // 回転が残り続け、次に重ねたときに積み上がってしまう
    std::unordered_map<std::string, Matrix4x4> rotations = BuildEnemyTellRotations(tell);
    // 落下中は翼を広げている(飛来の場面の続き)。構えと翼で同じ骨は使わないので、そのまま足す
    if (m_enemyFallWingOpen > 0.0f)
        rotations.merge(BuildEnemyWingRotations(m_flightFlapPhase, m_enemyFallWingOpen));
    if (m_enemyAnimationMesh->AddBoneLocalRotations(rotations))
        m_enemyAnimationMesh->RefreshBoneMatrices(m_enemyBoneComb);
}

//----------------------------------------------------------------------------
//! 敵の口と下あごの縁の位置を、確定した骨の姿勢から求め直す
//----------------------------------------------------------------------------
void GameScene::UpdateEnemyMouthPosition()
{
    m_enemyMouthValid = false;
    if (!m_enemyAnimationMesh || m_enemies.empty() || !m_enemies.front())
        return;
    // 上あごの骨は口の付け根(あごの蝶番)にあり、鼻先はそれより前にある
    // 首の先(MouthFrom)から上あご(MouthTo)への向きを頭の向きとみなし、その先へ延ばした点を口先とする
    // (延ばす長さはモデルの表の mouthExtend)
    // 骨から求めるので、首を持ち上げる構え(EnemyTellPose)を重ねた後の位置になる
    Vector3 jaw{};
    if (!m_enemyAnimationMesh->GetBoneModelPosition(m_enemyProfile->Bone(EnemyBone::MouthTo), jaw))
        return;
    Vector3 mouthModel = jaw;
    Vector3 neck{};
    if (m_enemyAnimationMesh->GetBoneModelPosition(m_enemyProfile->Bone(EnemyBone::MouthFrom), neck))
        mouthModel = jaw + (jaw - neck) * m_enemyProfile->mouthExtend;
    const Matrix4x4 world = m_enemies.front()->getRenderSRT().GetMatrix();
    m_enemyMouthPosition = Vector3::Transform(mouthModel, world);
    m_enemyMouthValid = true;

    // 口の縁の点(よだれの糸の端を付ける所)。休止姿勢で、蝶番(下あごの骨)から鼻先へ向かう途中の、
    // 左右の縁の点を求め、下あごの点は下あごの骨から、上あごの点は上あごの骨から見た位置として控える
    // 毎回いまの骨で動かすため、口を開ければ上下の点が離れ、頭を振れば一緒に動く
    m_enemyLipValid = false;
    const std::string& jawName = m_enemyProfile->Bone(EnemyBone::JawLower);
    const std::string& upperName = m_enemyProfile->Bone(EnemyBone::MouthTo);
    if (m_enemyLipLocalState == 0)
    {
        m_enemyLipLocalState = -1;
        Matrix4x4 restJaw, restHead, restNeck;
        if (m_enemyProfile->HasBone(EnemyBone::JawLower) &&
            m_enemyAnimationMesh->GetRestBoneModelMatrix(jawName, restJaw) &&
            m_enemyAnimationMesh->GetRestBoneModelMatrix(upperName, restHead) &&
            m_enemyAnimationMesh->GetRestBoneModelMatrix(m_enemyProfile->Bone(EnemyBone::MouthFrom), restNeck))
        {
            // 蝶番から鼻先までを 1 とした、縁の点の前後の位置 (奥から前へ)
            constexpr float LIP_ALONG[EnemyDrool::SLOTS / 2] = { 0.35f, 0.52f, 0.68f };
            // 口の幅の半分 (蝶番から鼻先までの長さに対する割合)。あごは前ほど細くなる
            constexpr float LIP_HALF_WIDTH = 0.22f;
            constexpr float LIP_TAPER = 0.7f;
            // 下あごの点は歯の並びの少し下、上あごの点は少し上に置く
            constexpr float LIP_DROP = 0.04f;
            constexpr float LIP_RISE = 0.0f;
            const Vector3 hinge = restJaw.Translation();
            const Vector3 head = restHead.Translation();
            const Vector3 nose = head + (head - restNeck.Translation()) * m_enemyProfile->mouthExtend;
            const Vector3 reach = nose - hinge;
            const float reachLength = reach.Length();
            // 「下」はモデルの空間の向き。敵のモデルは描画で起こしているので、頭から蝶番へ向かう向きのうち、
            // 鼻先への向きと直交する成分を下とみなす(蝶番は上あごより下にある)
            Vector3 down = hinge - head;
            down -= reach * (down.Dot(reach) / std::max(reach.LengthSquared(), 1e-6f));
            if (down.LengthSquared() > 1e-8f)
                down.Normalize();
            Vector3 side = reach.Cross(down);
            if (side.LengthSquared() > 1e-8f)
                side.Normalize();
            const Matrix4x4 jawInverse = restJaw.Invert();
            const Matrix4x4 headInverse = restHead.Invert();
            for (int k = 0; k < EnemyDrool::SLOTS; ++k)
            {
                const int row = k % (EnemyDrool::SLOTS / 2);
                const float sign = k < EnemyDrool::SLOTS / 2 ? 1.0f : -1.0f;
                const float along = LIP_ALONG[row];
                const float halfWidth = reachLength * LIP_HALF_WIDTH * (1.0f - LIP_TAPER * along);
                const Vector3 edge = hinge + reach * along + side * (sign * halfWidth);
                m_enemyLowerLipLocal[k] = Vector3::Transform(edge + down * (reachLength * LIP_DROP), jawInverse);
                m_enemyUpperLipLocal[k] = Vector3::Transform(edge - down * (reachLength * LIP_RISE), headInverse);
            }
            m_enemyLipLocalState = 1;
        }
    }
    if (m_enemyLipLocalState == 1)
    {
        const auto& bones = m_enemyAnimationMesh->GetDebugBoneMatrices();
        const auto jaw = bones.find(jawName);
        const auto upper = bones.find(upperName);
        if (jaw != bones.end() && upper != bones.end())
        {
            for (int k = 0; k < EnemyDrool::SLOTS; ++k)
            {
                m_enemyLowerLip[k] = Vector3::Transform(Vector3::Transform(m_enemyLowerLipLocal[k], jaw->second), world);
                m_enemyUpperLip[k] = Vector3::Transform(Vector3::Transform(m_enemyUpperLipLocal[k], upper->second), world);
            }
            m_enemyLipValid = true;
        }
    }
}

//----------------------------------------------------------------------------
//! 敵の正面から曲げられる角度の範囲で、プレイヤーの足元へ火球を吐く
//----------------------------------------------------------------------------
void GameScene::LaunchEnemyFireball(const enemy& source)
{
    if (!m_player)
        return;
    const SRT srt = source.getSRT();
    const float yaw = srt.rot.y;
    const Vector3 forward(-std::sinf(yaw), 0.0f, -std::cosf(yaw));
    // 口の位置が取れないとき(モデルが読めていない)は、体の前の高いところから吐く
    const Vector3 mouth = m_enemyMouthValid
        ? m_enemyMouthPosition
        : srt.pos + forward * 28.0f + Vector3(0.0f, 30.0f, 0.0f);

    // 狙いは吐いた瞬間のプレイヤーの足元。飛んでいる間は追いかけない
    // ただし敵の正面から曲げられる角度には限りがある(首より外へ曲がると口と関係ない向きへ飛んで見える)
    // 予兆の終わり際で向き直りを止めているので、そこから横へ動いた分だけ狙いが逸れる
    Vector3 flat = m_player->getSRT().pos - mouth;
    flat.y = 0.0f;
    const float distance = std::max(flat.Length(), 10.0f);
    float aimYaw = std::atan2(-flat.x, -flat.z); // enemy::angleToTarget と同じ向きの取り方
    float diff = aimYaw - yaw;
    while (diff > PI) diff -= PI * 2.0f;
    while (diff < -PI) diff += PI * 2.0f;
    diff = std::clamp(
        diff,
        -Combat::Tuning::ENEMY_FIREBALL_MAX_AIM_ANGLE,
        Combat::Tuning::ENEMY_FIREBALL_MAX_AIM_ANGLE);
    aimYaw = yaw + diff;
    const Vector3 target(
        mouth.x - std::sinf(aimYaw) * distance,
        ARENA_FLOOR_TOP_Y,
        mouth.z - std::cosf(aimYaw) * distance);
    m_enemyFireball.Launch(mouth, target);
}

//----------------------------------------------------------------------------
//! 火球を進め、着弾したら爆発・ダメージ・吹き飛ばしを出す
//----------------------------------------------------------------------------
void GameScene::UpdateEnemyFireballs(float deltaSeconds, bool playerInvincible)
{
    if (!m_player)
        return;
    // 口に溜まる火。予兆の進み具合で大きくなり、吐いたら消える
    float charge = 0.0f;
    if (!m_enemies.empty() && m_enemies.front() && m_enemyMouthValid)
    {
        const enemy& source = *m_enemies.front();
        if (source.getMotionState() == enemy::MotionState::Windup &&
            source.getAttackKind() == Combat::EnemyAttackKind::Fireball)
        {
            charge = source.getStateTime() / Combat::Tuning::ENEMY_FIREBALL_ANTICIPATION;
        }
    }
    m_enemyFireball.SetMouthCharge(m_enemyMouthPosition, charge);

    std::vector<EnemyFireball::Impact> impacts;
    const Vector3 playerFeet = m_player->getSRT().pos;
    m_enemyFireball.Update(
        deltaSeconds,
        playerFeet + Vector3(0.0f, PLAYER_BODY_CENTER_HEIGHT, 0.0f),
        PLAYER_BODY_RADIUS,
        playerInvincible,
        ARENA_FLOOR_TOP_Y,
        impacts);

    for (const EnemyFireball::Impact& impact : impacts)
    {
        // 爆発の火花。上へ向けて大きく散らす
        m_hitEffect.Spawn(impact.position + Vector3(0.0f, 2.0f, 0.0f), Vector3(0.0f, 1.0f, 0.0f), 24, 1.7f,
            HitEffect::Kind::Impact);
        // 地面で爆発したときは、爆風で土煙が輪になって広がる
        if (impact.position.y < ARENA_FLOOR_TOP_Y + 6.0f)
        {
            const Vector3 ground(impact.position.x, ARENA_FLOOR_TOP_Y, impact.position.z);
            m_enemyMotionFx.SpawnGroundRing(ground, 26.0f, 0.40f, 0.40f);
            m_enemyMotionFx.SpawnDust(ground, Vector3(0.0f, 0.0f, 0.0f), 10, 38.0f, 9.0f, 1.0f, 0.35f);
        }
        // 近くで爆発したほど強く揺らす。外れても「すぐそばに落ちた」ことが伝わるように
        const float closeness =
            std::clamp(1.0f - (impact.position - playerFeet).Length() / 120.0f, 0.0f, 1.0f);
        if (closeness > 0.0f)
            m_camera.TriggerShake(0.6f + 1.4f * closeness, 0.25f);

        LogCombatEvent("fireball_impact", impact.hitPlayer ? "hit" : "no_hit",
            (impact.position - playerFeet).Length(), playerInvincible ? "player_invincible" : "");
        if (!impact.hitPlayer ||
            !m_combat.ApplyEnemyProjectileHit(static_cast<float>(Combat::Tuning::ENEMY_FIREBALL_DAMAGE)))
        {
            continue;
        }
        // 被弾の手応えは近接攻撃と同じものを出す。飛ばす向きは爆発の中心から離れる向き
        m_camera.TriggerShake(2.6f, 0.35f);
        m_playerDamageFlashTime = 0.45f;
        Vector3 away = playerFeet - impact.position;
        away.y = 0.0f;
        if (away.LengthSquared() < 1.0f)
            away = impact.direction;
        if (m_combat.IsPlayerAttacking())
            m_combat.CancelPlayerAttack();
        const Combat::KnockbackData knockback =
            Combat::EnemyKnockbackOf(Combat::EnemyAttackKind::Fireball);
        m_player->applyKnockback(away, knockback.speed, knockback.seconds);
        m_playerAnimator.PlayImpactMotion();
    }
}

//----------------------------------------------------------------------------
//! 壁にぶつかった突進をよろめきへ移し、攻撃を取り消して破片と土煙を出す
//----------------------------------------------------------------------------
void GameScene::OnEnemyChargeHitWall(enemy& e, const Vector3& headPosition, const Vector3& forward)
{
    if (!e.notifyChargeBlocked())
        return;
    // 走りを打ち切ったので、戦闘側の攻撃も取り消す(よろめいている敵から当たらないように)
    m_combat.CancelEnemyAttack();
    m_camera.TriggerShake(2.4f, 0.40f);
    // 頭が壁にぶつかった場所から破片を飛ばす
    m_hitEffect.Spawn(
        headPosition + Vector3(0.0f, 14.0f, 0.0f),
        -forward + Vector3(0.0f, 0.6f, 0.0f),
        30,
        1.8f,
        HitEffect::Kind::Impact);
    // 壁の根元から土煙が噴き上がる
    Vector3 wallFoot = headPosition;
    wallFoot.y = ARENA_FLOOR_TOP_Y;
    m_enemyMotionFx.SpawnDust(wallFoot, -forward * 30.0f + Vector3(0.0f, 20.0f, 0.0f),
        22, 40.0f, 13.0f, 1.4f, 0.45f);
}

//----------------------------------------------------------------------------
//! 骨の位置に置いた球の集まりが壁にめり込んでいたら、敵の体ごと内側へ押し戻す
//----------------------------------------------------------------------------
void GameScene::PushEnemyBodyOutOfWalls(float deltaSeconds)
{
    m_enemyWallPush = Vector3(0.0f, 0.0f, 0.0f);
    if (!m_enemyAnimationMesh || m_enemies.empty() || !m_enemies.front() || m_walls.empty())
        return;
    enemy& e = *m_enemies.front();

    // 体の形を、骨の位置を中心にした球の集まりで表す(骨と半径はモデルの表の bodySpheres)
    // 骨から取るので、首を伸ばす・尾を振る・体を回すといった姿勢の変化にもそのまま付いてくる
    // 尾の中ほどから先(Tail2・Tail3 の骨と尾の先)は別に分け、体を押す代わりに尾を曲げて壁から離す
    // 尾の先まで体を押す球に含めると、壁際で向き直ったり尾を振ったりするたびに、尾の先が壁に触れただけで体ごと毎秒100〜700ほど押され、足が床を大きく滑る
    // 3つめの値は、その点を動かす尾の骨の数(Tail2の骨=1: Tail1だけ、Tail3の骨=2、尾の先=3)
    struct TailSphere { Vector3 center; float radius; int bones; };
    const bool bendTail = m_enemyProfile->HasBone(EnemyBone::Tail1) &&
        m_enemyProfile->HasBone(EnemyBone::Tail2) && m_enemyProfile->HasBone(EnemyBone::Tail3);
    const auto tailBonesOf = [&](const std::string& bone)
    {
        if (!bendTail || bone.empty())
            return 0;
        return bone == m_enemyProfile->Bone(EnemyBone::Tail2) ? 1 : bone == m_enemyProfile->Bone(EnemyBone::Tail3) ? 2 : 0;
    };
    const std::vector<EnemyBodySphere>& parts = m_enemyProfile->bodySpheres;
    std::vector<std::pair<Vector3, float>> spheres;
    std::vector<TailSphere> tailSpheres;
    spheres.reserve(parts.size() + 2);
    for (const EnemyBodySphere& part : parts)
    {
        Vector3 position{};
        if (!GetEnemyBoneWorld(part.bone.c_str(), position))
            continue;
        const float radius = part.radius * Combat::EnemyReachScale();
        if (const int bones = tailBonesOf(part.bone); bones > 0)
            tailSpheres.push_back({ position, radius, bones });
        else
            spheres.emplace_back(position, radius);
    }
    // 骨の無い先端(口先・尾の先)も足す。尾の先は最後の骨よりさらに先にある
    if (m_enemyMouthValid)
        spheres.emplace_back(m_enemyMouthPosition, m_enemyProfile->mouthRadius * Combat::EnemyReachScale());
    std::vector<Vector3> tailPoints;
    if (GetEnemyTailPoints(tailPoints))
    {
        const Vector3 tip = tailPoints.back();
        const float radius = m_enemyProfile->tailTipRadius * Combat::EnemyReachScale();
        if (bendTail)
            tailSpheres.push_back({ tip, radius, 3 });
        else
            spheres.emplace_back(tip, radius);
    }
    if (spheres.empty())
        return;

    // 闘技場は凸の多角形なので、壁ごとに「一番深くめり込んだ部分」の分だけ内側へ押せば外に出せる
    // 角では2枚の壁に同時にめり込むので、押した後の位置でもう一度見る
    // 壁の当たり面は見た目の厚み(ARENA_WALL_DEPTH)の内側の面に合わせる
    Vector3 push(0.0f, 0.0f, 0.0f);
    for (int pass = 0; pass < 2; ++pass)
    {
        for (const auto& wallObject : m_walls)
        {
            const PLANEINFO pi = wallObject->getEquation().GetPlaneInfo();
            Vector3 normal(pi.plane.a, 0.0f, pi.plane.c);
            const float length = normal.Length();
            if (length <= 0.0001f)
                continue;
            normal /= length;
            const float planeD = pi.plane.d / length;
            // 闘技場の中心(原点)がある側を内側とする。法線の向きに頼らない
            const float inside = planeD >= 0.0f ? 1.0f : -1.0f;
            float deepest = 0.0f;
            for (const auto& [center, radius] : spheres)
            {
                const float distance = (normal.Dot(center + push) + planeD) * inside -
                    ARENA_WALL_DEPTH * 0.5f;
                deepest = std::max(deepest, radius - distance);
            }
            if (deepest > 0.0f)
                push += normal * (inside * deepest);
        }
    }
    push.y = 0.0f;
    // 竜が自分で壁へ進んだ分は全部戻し、姿勢が変わってめり込んだ分は速さを抑えて戻す。一度に戻すと、足を動かさないまま体が瞬間移動して見える
    // 抑えている間は足先などが壁に入るが、壁は不透明なため、入った部分は見えない
    if (const float required = push.Length(); required > 0.0001f)
    {
        constexpr float BODY_PUSH_SPEED = 120.0f;    // 姿勢の変化の分を戻す速さの上限 (ワールドの長さ/秒)
        const Vector3 direction = push / required;
        const float advanced = std::max(0.0f, -e.getVel().Dot(direction));
        push = direction * std::min(required, advanced + BODY_PUSH_SPEED * deltaSeconds);
    }

    // 尾が壁にめり込んでいたら、めり込んだ分だけ尾を壁から離す向きへ曲げる(次のフレームの姿勢から効く)
    float tailDepth = -1.0e9f;     // 一番深いめり込み(負なら壁から離れている距離)
    Vector3 tailInward{};          // そのときの壁の内向きの法線
    const TailSphere* tailHit = nullptr;
    for (const auto& wallObject : m_walls)
    {
        const PLANEINFO pi = wallObject->getEquation().GetPlaneInfo();
        Vector3 normal(pi.plane.a, 0.0f, pi.plane.c);
        const float length = normal.Length();
        if (length <= 0.0001f)
            continue;
        normal /= length;
        const float planeD = pi.plane.d / length;
        const float inside = planeD >= 0.0f ? 1.0f : -1.0f;
        for (const TailSphere& sphere : tailSpheres)
        {
            const float depth = sphere.radius -
                ((normal.Dot(sphere.center + push) + planeD) * inside - ARENA_WALL_DEPTH * 0.5f);
            if (depth > tailDepth)
            {
                tailDepth = depth;
                tailInward = normal * inside;
                tailHit = &sphere;
            }
        }
    }
    // 壁から少し(尾の先の太さ程度)離れるまでは「触れている」とみなし、曲げを戻さない
    // (戻してはまた当たって曲げる、を毎フレーム繰り返すと尾が震える)
    const float touchMargin = m_enemyProfile->tailTipRadius * Combat::EnemyReachScale();
    m_enemyTailTouchingWall = tailHit != nullptr && tailDepth > -touchMargin;
    if (tailHit != nullptr && tailDepth > 0.0f)
    {
        // tailYaw を1ラジアン増やしたとき、めり込んだ点がワールドでどちらへどれだけ動くか
        // BuildEnemyTellRotations と同じく、尾の骨(Tail1・Tail2・Tail3 へ 4:3.5:2.5 で分ける)を、
        // 骨のローカルで「モデルの上(upModel)」に当たる軸まわりに回したときの動きを、骨の行列から求める
        // 骨の行列や描画の行列に裏返しが入っていても、向きを取り違えない
        const Vector3 upModel(0.0f, 0.0f, -1.0f);
        const Matrix4x4 world = e.getRenderSRT().GetMatrix();
        const Vector3 pointModel = Vector3::Transform(tailHit->center, world.Invert());
        const auto& globals = m_enemyAnimationMesh->GetDebugBoneMatrices();
        const std::pair<EnemyBone, float> shares[] = {
            { EnemyBone::Tail1, 0.40f }, { EnemyBone::Tail2, 0.35f }, { EnemyBone::Tail3, 0.25f } };
        Vector3 motion(0.0f, 0.0f, 0.0f);
        for (int i = 0; i < tailHit->bones; ++i)
        {
            const auto found = globals.find(m_enemyProfile->Bone(shares[i].first));
            if (found == globals.end())
                continue;
            const Matrix4x4& global = found->second;
            Matrix4x4 rotation = global;
            rotation._41 = rotation._42 = rotation._43 = 0.0f;
            Vector3 axisLocal = Vector3::TransformNormal(upModel, rotation.Invert());
            if (axisLocal.LengthSquared() < 0.000001f)
                continue;
            axisLocal.Normalize();
            // 回転の行列(行ベクトル)では、軸 a まわりに少し回すと点 p は a×p の向きへ動く
            const Vector3 pointLocal = Vector3::Transform(pointModel, global.Invert());
            const Vector3 motionModel = Vector3::TransformNormal(axisLocal.Cross(pointLocal), global);
            motion += Vector3::TransformNormal(motionModel, world) * shares[i].second;
        }
        motion.y = 0.0f;
        float gain = motion.Dot(tailInward);
        // 尾がほぼ壁へまっすぐ向いているときは、横へ曲げても壁から離れにくい
        // 曲げると尾の届く長さが縮むので、今曲げている側(なければ壁から離れる側)へ大きめに曲げる
        const float minGain = motion.Length() * 0.3f;
        if (std::abs(gain) < minGain)
        {
            const float side = std::abs(m_enemyTailWallBend) > 0.01f ? (m_enemyTailWallBend > 0.0f ? 1.0f : -1.0f)
                : (gain >= 0.0f ? 1.0f : -1.0f);
            gain = side * minGain;
        }
        // 壁の面ちょうどで止めると、回り込みで体が向きを変えるたびにまためり込むので、少し(尾の先の太さの3割)離す
        constexpr float TAIL_WALL_BEND_LIMIT = 1.4f;
        // 曲げる速さの上限 (ラジアン/秒)。まっすぐから曲げ切るまで約0.2秒。一度に曲げると、構えに入った瞬間に尾が折れて見える
        constexpr float TAIL_WALL_BEND_SPEED = 7.0f;
        if (std::abs(gain) > 0.0001f)
        {
            const float bendStep = TAIL_WALL_BEND_SPEED * deltaSeconds;
            m_enemyTailWallBend = std::clamp(
                m_enemyTailWallBend + std::clamp((tailDepth + touchMargin * 0.3f) / gain, -bendStep, bendStep),
                -TAIL_WALL_BEND_LIMIT, TAIL_WALL_BEND_LIMIT);
        }
        // 曲げ切っても尾の先の太さより深くめり込む間(壁を背にして立ち続けたときなど)は、体をゆっくり壁から離す
        // 尾を振る技では、尾の先が1フレームで約20動く。めり込んだ分をすぐ体で戻すと、壁を背にした竜が前へ飛び、プレイヤーも押される
        constexpr float TAIL_PUSH_RATE = 3.0f;          // めり込み 1 あたりに出す速さ (1/秒)。離れるにつれて遅くなり、急に止まらない
        constexpr float TAIL_PUSH_MAX_SPEED = 30.0f;    // 離れる速さの上限 (ワールドの長さ/秒)。周回の歩き (44) より遅くする
        if (std::abs(m_enemyTailWallBend) >= TAIL_WALL_BEND_LIMIT - 0.0001f && tailDepth > touchMargin)
            push += tailInward * (std::min((tailDepth - touchMargin) * TAIL_PUSH_RATE, TAIL_PUSH_MAX_SPEED) * deltaSeconds);
    }
    if (push.LengthSquared() < 0.0001f)
        return;

    SRT srt = e.getSRT();
    srt.pos += push;
    e.setSRT(srt);
    if (m_enemyMouthValid)
        m_enemyMouthPosition += push;
    m_enemyWallPush = push;

    // 突進の頭が壁に当たって押し戻されたら、壁にぶつかったよろめきに入る
    // 体で押し戻すようになると、位置の球はもう壁に届かず、球だけの判定ではよろめかなくなるため
    // 走る向きへ進んだ量の4割以上を押し返されたときだけにして、壁沿いにかすっただけでは止めない
    if (e.isChargeRunning())
    {
        const float yaw = srt.rot.y;
        const Vector3 forward(-std::sinf(yaw), 0.0f, -std::cosf(yaw));
        const Vector3 velocity = e.getVel();
        const float advanced = std::max(0.0f, velocity.Dot(forward));
        if (advanced > 0.01f && -push.Dot(forward) > advanced * 0.4f)
        {
            const Vector3 head = m_enemyMouthValid ? m_enemyMouthPosition : srt.pos + forward * (26.0f * Combat::EnemyReachScale());
            OnEnemyChargeHitWall(e, head, forward);
        }
    }
}

//----------------------------------------------------------------------------
//! 体が回る間、地面に着いた足を留め、離れすぎた足を持ち上げて踏み替えさせる
//----------------------------------------------------------------------------
void GameScene::ApplyEnemyFootPlant(
    bool active, bool frontAirborne, float hopProgress, bool turnInPlace, float deltaSeconds, unsigned plantMask)
{
    if (!m_enemyAnimationMesh || !m_enemyProfile || m_enemies.empty() || !m_enemies.front())
        return;
    const float dt = std::max(deltaSeconds, 0.0001f);
    const Matrix4x4 modelToWorld = m_enemies.front()->getRenderSRT().GetMatrix();
    const Matrix4x4 prevModelToWorld = m_enemyPrevModelToWorldValid ? m_enemyPrevModelToWorld : modelToWorld;
    m_enemyPrevModelToWorld = modelToWorld;
    m_enemyPrevModelToWorldValid = true;

    // 固定の抜け(足を元の位置へ戻した後)の速さ
    constexpr float PLANT_FADE_OUT_SECONDS = 0.12f;
    // 回り終わって足を戻しきれなくても、これを過ぎたら固定を外す
    constexpr float PLANT_RELEASE_LIMIT_SECONDS = 0.45f;
    struct Leg { EnemyBone upper, lower, ankle, toe; };
    // ENEMY_FOOT_BONES と同じ並び(前左・前右・後左・後右)
    static constexpr Leg LEGS[4] = {
        { EnemyBone::FrontUpperL, EnemyBone::FrontLowerL, EnemyBone::FrontAnkleL, EnemyBone::FrontFootL },
        { EnemyBone::FrontUpperR, EnemyBone::FrontLowerR, EnemyBone::FrontAnkleR, EnemyBone::FrontFootR },
        { EnemyBone::BackUpperL, EnemyBone::BackLowerL, EnemyBone::BackAnkleL, EnemyBone::BackFootL },
        { EnemyBone::BackUpperR, EnemyBone::BackLowerR, EnemyBone::BackAnkleR, EnemyBone::BackFootR },
    };
    // 足の今の位置(ワールド)を控える。固定を始めるときは、この「前の更新で足があった場所」に留める
    // 今の更新の位置で留めると、溜めに入った瞬間に姿勢が切り替わって足が飛んだ分(記録で1更新に約7)がそのまま見えた
    const auto rememberFeet = [&]()
    {
        for (int i = 0; i < 4; ++i)
        {
            Vector3 toeModel{};
            m_enemyFootLastWorldValid[i] = m_enemyProfile->HasBone(LEGS[i].toe) &&
                m_enemyAnimationMesh->GetBoneModelPosition(m_enemyProfile->Bone(LEGS[i].toe), toeModel);
            if (m_enemyFootLastWorldValid[i])
                m_enemyFootLastWorld[i] = Vector3::Transform(toeModel, modelToWorld);
            // 足の向きも控える(固定を始めた更新で向きだけ今の姿勢にすると、かかとが飛んだ。記録で毎秒150)
            m_enemyFootLastRotValid[i] = false;
            if (m_enemyProfile->HasBone(LEGS[i].ankle))
            {
                const auto& globals = m_enemyAnimationMesh->GetDebugBoneMatrices();
                const auto found = globals.find(m_enemyProfile->Bone(LEGS[i].ankle));
                if (found != globals.end())
                {
                    Vector3 scale{}, translation{};
                    m_enemyFootLastRotValid[i] = (found->second * modelToWorld).Decompose(
                        scale, m_enemyFootLastRot[i], translation);
                }
            }
        }
    };

    // 留めるのをやめた後も、足を元の位置へ戻しきるまでは、留めていた間と同じ足の組を扱う
    if (active)
        m_enemyFootPlantMask = plantMask;
    else
        plantMask = m_enemyFootPlantMask;
    // 入りはすぐ効かせる(留める場所が前の更新の足の位置なので、効かせても足は飛ばない)
    const bool starting = active && m_enemyFootPlantWeight <= 0.0f;
    if (active)
    {
        m_enemyFootPlantReleaseTime = 0.0f;
        m_enemyFootPlantWeight = 1.0f;
        m_enemyFootPlantTurnRelease = turnInPlace;
    }
    else if (m_enemyFootPlantWeight > 0.0f)
    {
        m_enemyFootPlantReleaseTime += dt;
    }
    if (m_enemyFootPlantWeight <= 0.0f)
    {
        for (EnemyPlantedFoot& foot : m_enemyPlantedFeet)
            foot = EnemyPlantedFoot{};
        rememberFeet();
        return;
    }
    if (starting)
    {
        // 始めた時に宙にある足(歩きの途中から入ると、運んでいる足が上がっている)は地面に留めず、
        // 踏み出している途中として扱って、そのまま下ろして着かせる
        // 宙の足まで留めると、体の高さは「留めた足のうち一番低い足」で決めるので、地面の足が踏み出した瞬間に
        // 宙の足に合わせて体が約4下がり、次に着いた足でまた上がった(向き直りの入りの記録)
        constexpr float START_AIRBORNE_HEIGHT = 1.5f;
        float lowestFoot = (std::numeric_limits<float>::max)();
        for (int i = 0; i < 4; ++i)
        {
            if (m_enemyFootLastWorldValid[i])
                lowestFoot = std::min(lowestFoot, m_enemyFootLastWorld[i].y);
        }
        for (int i = 0; i < 4; ++i)
        {
            if (!m_enemyFootLastWorldValid[i] || (plantMask & (1u << i)) == 0)
                continue;
            EnemyPlantedFoot& foot = m_enemyPlantedFeet[i];
            foot = EnemyPlantedFoot{};
            foot.plantWorld = m_enemyFootLastWorld[i];
            if (m_enemyFootLastRotValid[i])
            {
                foot.plantRot = m_enemyFootLastRot[i];
                foot.lastRot = m_enemyFootLastRot[i];
                foot.hasRot = true;
            }
            if (m_enemyFootLastWorld[i].y - lowestFoot > START_AIRBORNE_HEIGHT)
            {
                foot.stepping = true;
                foot.stepFrom = m_enemyFootLastWorld[i];
                foot.stepFromRot = foot.plantRot;
                foot.stepTime = 0.0f;
            }
            else
            {
                foot.planted = true;
            }
        }
    }
    // 踏み出すのは、クリップの足の位置から脚の長さのこの割合だけ離れたとき
    // 回っている間は大きめにして、着いた足がしばらく留まって見えるようにする(軸足で踏ん張る)
    // 回り終わった後は小さくして、ずれた足を元の位置まで踏み戻す
    constexpr float STEP_DISTANCE_SPINNING = 0.30f;
    constexpr float STEP_DISTANCE_SETTLING = 0.08f;
    // これより離れたら、ほかの足が踏み出していても踏み出す(脚が伸びきって突っ張らないように)
    constexpr float STEP_DISTANCE_FORCED = 0.60f;
    // 股から留めた場所までがこの割合(脚の長さに対する)を超えたら踏み出す。IKは伸びきる手前(0.985)から
    // 足を届かせなくなるので、その少し手前
    constexpr float STEP_REACH_LIMIT = 0.86f;
    // 同時に持ち上げる足の数(4本のうち2本は必ず地面で体を支える)
    constexpr int MAX_STEPPING_FEET = 2;
    // 足を持ち上げる高さ(脚の長さに対する割合と、上限のワールドの長さ)
    // 前脚(翼の腕)は脚が長く、割合だけだと床から17も上がって、足踏みではなく腕を振り上げて見えた
    // 歩きで足が上がるのは床から約8まで(撮影の記録)なので、それより低く抑える
    // 後脚は短いので割合だけだと約3しか上がらず、床すれすれを運んで滑って見えた。下限も決める
    constexpr float STEP_LIFT = 0.15f;
    constexpr float STEP_LIFT_MIN = 4.0f;
    constexpr float STEP_LIFT_MAX = 5.0f;
    // 着く場所を、体が回り続ける分だけ先へ置く時間(着いた後も長く留まれるように)。上限は脚の長さの割合
    constexpr float STEP_LEAD_SECONDS = 0.10f;
    // 先へ置きすぎると、着いた瞬間から脚が届かず足が引きずられる (着地直後に毎秒100ほど流れる)
    constexpr float STEP_LEAD_LIMIT = 0.2f;
    // 回る間に前足を浮かせる高さ(ワールドの長さ)と、浮かせる・下ろす速さ
    constexpr float FRONT_AIR_HEIGHT = 6.0f;
    constexpr float FRONT_AIR_RISE_SECONDS = 0.07f;
    constexpr float FRONT_AIR_DROP_SECONDS = 0.09f;

    // 足の高さは、クリップ(立ち姿勢)の足の高さのまま使い、留めるのは横の位置だけにする
    // ワールドの床の高さへ合わせると、脚が伸びきりかけたときにIKが足を届かせきれず、
    // そのぶん接地が体を下げ、次の更新でまた届かず…と毎更新少しずつ体が沈み、首や尾が床へ入った
    const Matrix4x4 worldToModel = modelToWorld.Invert();
    // ただし浮かせた前足は床から測って持ち上げる。回り出しで体が前へのめると、立ち姿勢の前足の高さは床より下になり、
    // そこから持ち上げても床の高さにしか来ず、浮かせたつもりの前足が床の上を体と一緒に流れる
    // (床の高さ = 接地の計算で一番低い足の骨を合わせる高さ。地面 -0.3 の上 m_enemyFootClearance)
    const float groundBoneY = -0.3f + (m_enemyFootClearance + 0.01f) * m_enemyModelScale;

    // 足(足首)の向き。クリップのままの向きをワールドで求め、留めた向きをモデル空間へ戻してIKへ渡す
    // クリップの足首の向きはモデル空間のものなので、そのまま使うと体が回った分だけ足も回る
    const auto& boneGlobals = m_enemyAnimationMesh->GetDebugBoneMatrices();
    Matrix4x4 worldToModelRotation = worldToModel;
    worldToModelRotation._41 = 0.0f;
    worldToModelRotation._42 = 0.0f;
    worldToModelRotation._43 = 0.0f;
    const auto footWorldRotation = [&](EnemyBone ankle, Quaternion& rotation, Vector3& scale) -> bool
    {
        const auto found = boneGlobals.find(m_enemyProfile->Bone(ankle));
        if (found == boneGlobals.end())
            return false;
        Matrix4x4 world = found->second * modelToWorld;
        Vector3 translation{};
        return world.Decompose(scale, rotation, translation);
    };
    // 向きの差(ラジアン)
    const auto rotationAngle = [](const Quaternion& a, const Quaternion& b)
    {
        return 2.0f * std::acos(std::clamp(std::abs(a.Dot(b)), 0.0f, 1.0f));
    };
    // 体の向きと足の向きがこれ以上ずれたら踏み替える(足首がねじれすぎないように)
    constexpr float STEP_TWIST_LIMIT = 0.70f; // 約40°
    // 跳んでいる間に後ろ足を体へ引き寄せる高さ(ワールドの長さ)
    constexpr float HOP_TUCK_HEIGHT = 3.0f;

    for (bool& valid : m_enemyFootClipModelValid)
        valid = false;
    // クリップのままの足の高さ(ワールド)。向き直りで、体を支える足が無くなる踏み出しを止めるのに使う
    float clipFootY[4]{};
    bool clipFootValid[4]{};
    float lowestClipFootY = (std::numeric_limits<float>::max)();
    for (int i = 0; i < 4; ++i)
    {
        Vector3 toeModel{};
        clipFootValid[i] = m_enemyProfile->HasBone(LEGS[i].toe) &&
            m_enemyAnimationMesh->GetBoneModelPosition(m_enemyProfile->Bone(LEGS[i].toe), toeModel);
        if (!clipFootValid[i])
            continue;
        clipFootY[i] = Vector3::Transform(toeModel, modelToWorld).y;
        lowestClipFootY = std::min(lowestClipFootY, clipFootY[i]);
    }
    // この高さ(一番低い足から)までの足は、体を支えている(体の高さを決めている)とみなす
    constexpr float SUPPORT_HEIGHT = 1.0f;
    // 踏み替え1歩にかける時間。向き直りは尾回転より遅く回るので、大きくゆっくり踏む
    // 向き直りが終わって固定を外していく間も同じ時間で運ぶ(尾回転の短い時間に戻すと、運んでいる途中の足が
    // 「もう着く時間を過ぎた」ことになって1フレームで下りた。記録で足が1フレームに約4飛んだ)
    const float stepSeconds =
        turnInPlace || m_enemyFootPlantTurnRelease ? m_enemyTurnStepSeconds : ENEMY_FOOT_STEP_SECONDS;
    int steppingCount = 0;
    for (const EnemyPlantedFoot& foot : m_enemyPlantedFeet)
        steppingCount += foot.stepping ? 1 : 0;
    // 前足を浮かせている間は後ろ足2本で立っているので、踏み出すのは1本ずつ(もう1本を軸足に残す)
    const int maxSteppingFeet = frontAirborne && active ? 1 : MAX_STEPPING_FEET;
    bool allHome = true;
    bool solved = false;
    for (int i = 0; i < 4; ++i)
    {
        const Leg& leg = LEGS[i];
        EnemyPlantedFoot& foot = m_enemyPlantedFeet[i];
        if (!m_enemyProfile->HasBone(leg.upper) || !m_enemyProfile->HasBone(leg.lower) ||
            !m_enemyProfile->HasBone(leg.ankle) || !m_enemyProfile->HasBone(leg.toe))
            continue;
        Vector3 upperModel{}, lowerModel{}, ankleModel{}, toeModel{};
        if (!m_enemyAnimationMesh->GetBoneModelPosition(m_enemyProfile->Bone(leg.upper), upperModel) ||
            !m_enemyAnimationMesh->GetBoneModelPosition(m_enemyProfile->Bone(leg.lower), lowerModel) ||
            !m_enemyAnimationMesh->GetBoneModelPosition(m_enemyProfile->Bone(leg.ankle), ankleModel) ||
            !m_enemyAnimationMesh->GetBoneModelPosition(m_enemyProfile->Bone(leg.toe), toeModel))
            continue;
        m_enemyFootClipModel[i] = toeModel;
        m_enemyFootClipModelValid[i] = true;
        // 留めない足はクリップの動きのまま描き、体の高さを決める足にも数えない
        if ((plantMask & (1u << i)) == 0)
        {
            foot = EnemyPlantedFoot{};
            continue;
        }
        // クリップのままの足の位置(ワールド)と、体の回転・移動だけでその位置が動く速さ(クリップの足運びは含めない)
        const Vector3 natural = Vector3::Transform(toeModel, modelToWorld);
        Vector3 carried = (natural - Vector3::Transform(toeModel, prevModelToWorld)) / dt;
        carried.y = 0.0f;
        const float legLength =
            (Vector3::Transform(upperModel, modelToWorld) - Vector3::Transform(lowerModel, modelToWorld)).Length() +
            (Vector3::Transform(lowerModel, modelToWorld) - Vector3::Transform(ankleModel, modelToWorld)).Length();
        if (legLength < 0.001f)
            continue;

        // 前足(並びの0・1)は、勢いよく回っている間は地面から浮かせて体についていかせる
        const bool frontFoot = i < 2;
        Quaternion naturalRot{};
        Vector3 footScale{};
        const bool hasRot = footWorldRotation(leg.ankle, naturalRot, footScale);
        // 前の更新で足に与えた向き(浮かせ始め・跳び始めはここから体についていく向きへ移す)
        const Quaternion previousRot = foot.hasRot ? foot.lastRot : naturalRot;
        // 固定を始めた更新は、足の向きを今の向きで留める
        if (foot.planted && !foot.hasRot && hasRot)
            foot.plantRot = naturalRot;
        // 足を goal(ワールド)へ、向きを rotation(ワールド)にして脚を解く
        const auto solveFoot = [&](const Vector3& goal, const Quaternion& rotation)
        {
            foot.lastGoal = goal;
            foot.hasLastGoal = true;
            CAnimationMesh::LegIKChain chain{
                m_enemyProfile->Bone(leg.upper), m_enemyProfile->Bone(leg.lower),
                m_enemyProfile->Bone(leg.ankle), m_enemyProfile->Bone(leg.toe) };
            if (frontFoot)
                chain.keepOrientation = m_enemyProfile->frontLegKeepOrientation[i];
            Matrix4x4 orientation{};
            const Matrix4x4* orientationPointer = nullptr;
            if (hasRot)
            {
                foot.lastRot = rotation;
                foot.hasRot = true;
                const Quaternion blended = Quaternion::Slerp(naturalRot, rotation, m_enemyFootPlantWeight);
                orientation = Matrix4x4::CreateScale(footScale) * Matrix4x4::CreateFromQuaternion(blended) *
                    worldToModelRotation;
                orientationPointer = &orientation;
            }
            if (m_enemyAnimationMesh->SolveLegIK(
                chain, Vector3::Transform(goal, worldToModel), 0.985f, 1.5f, orientationPointer))
                solved = true;
        };
        const float airTarget = frontFoot && frontAirborne && active ? 1.0f : 0.0f;
        if (airTarget > foot.air)
        {
            if (foot.air <= 0.0f)
            {
                // 浮かせ始め。今いる場所(着いている場所か、運んでいる途中の場所)から体についていく位置へ移す
                foot.airFrom = foot.hasLastGoal ? foot.lastGoal : natural;
                foot.airFromRot = previousRot;
                foot.airReach = 0.0f;
                foot.planted = false;
                foot.stepping = false;
            }
            foot.air = std::min(airTarget, foot.air + dt / FRONT_AIR_RISE_SECONDS);
        }
        else if (airTarget < foot.air)
        {
            foot.air = std::max(airTarget, foot.air - dt / FRONT_AIR_DROP_SECONDS);
        }
        if (foot.air > 0.0f)
        {
            foot.airReach = std::max(foot.airReach, foot.air);
            const float reach = foot.airReach * foot.airReach * (3.0f - 2.0f * foot.airReach);
            const Vector3 carriedTo = foot.airFrom + (natural - foot.airFrom) * reach;
            Vector3 goal(carriedTo.x,
                std::max(natural.y, groundBoneY) + foot.air * FRONT_AIR_HEIGHT,
                carriedTo.z);
            goal = natural + (goal - natural) * m_enemyFootPlantWeight;
            solveFoot(goal, Quaternion::Slerp(foot.airFromRot, naturalRot, reach));
            allHome = false;
            continue;
        }
        // 下ろしきったら、そこで地面に着く(下の処理で今の位置に留める)
        foot.airReach = 0.0f;

        // 尾回転の速い所では後ろ足も地面から離す(軽く跳ぶ)。体は接地の側で持ち上げる
        // 跳び始めの場所から体についていく場所へ運び、跳びの真ん中では体へ少し引き寄せ、下りるときに体の下へ着く
        if (!frontFoot && active && hopProgress >= 0.0f)
        {
            if (!foot.hopping)
            {
                foot.hopping = true;
                foot.airFrom = foot.hasLastGoal ? foot.lastGoal : natural;
                foot.airFromRot = previousRot;
                foot.planted = false;
                foot.stepping = false;
            }
            const float r = std::clamp(hopProgress / 0.6f, 0.0f, 1.0f);
            const float reach = r * r * (3.0f - 2.0f * r);
            // 着く場所は「跳び終わるときの体の下」(今の体の動きのまま進んだ先)
            // 今の体の下へ合わせ続けると、下りてくる間も足が体と一緒に横へ動き、床すれすれで流れた(記録で着地の瞬間に毎秒100)
            const float hopRemainSeconds = (1.0f - hopProgress) *
                (Combat::Tuning::ENEMY_SPIN_HOP_END - Combat::Tuning::ENEMY_SPIN_HOP_START) *
                Combat::Tuning::ENEMY_SPIN_HALF_TURN_SECONDS;
            const Vector3 landing = natural + carried * hopRemainSeconds;
            const Vector3 carriedTo = foot.airFrom + (landing - foot.airFrom) * reach;
            Vector3 goal(carriedTo.x,
                natural.y + HOP_TUCK_HEIGHT * std::sin(hopProgress * 3.14159265f),
                carriedTo.z);
            goal = natural + (goal - natural) * m_enemyFootPlantWeight;
            solveFoot(goal, Quaternion::Slerp(foot.airFromRot, naturalRot, reach));
            allHome = false;
            continue;
        }
        // 跳び終わったら、下りてきた場所にそのまま着く(体の下へ引き直すと着いた瞬間に足が動く)
        if (foot.hopping)
        {
            foot.hopping = false;
            foot.planted = true;
            foot.plantWorld = foot.hasLastGoal ? foot.lastGoal : natural;
            foot.plantRot = foot.hasRot ? foot.lastRot : naturalRot;
        }

        if (!foot.planted && !foot.stepping)
        {
            foot.planted = true;
            foot.plantWorld = natural;
            foot.plantRot = naturalRot;
        }
        const float driftX = natural.x - foot.plantWorld.x;
        const float driftZ = natural.z - foot.plantWorld.z;
        const float drift = std::sqrt(driftX * driftX + driftZ * driftZ);
        const float stepDistance =
            (active ? (turnInPlace ? m_enemyTurnStepDistance : STEP_DISTANCE_SPINNING) : STEP_DISTANCE_SETTLING) *
            legLength;
        // 留めた場所が股から脚の届く長さ近くまで離れたら踏み出す(届かない分は足が引きずられて滑る)
        const Vector3 hipWorld = Vector3::Transform(upperModel, modelToWorld);
        // IKが届かせるのは足首なので、留めた場所に足を置いたときの足首の位置で測る
        const Vector3 ankleOffset = Vector3::Transform(ankleModel, modelToWorld) - natural;
        const Vector3 plantedAnkle = Vector3(foot.plantWorld.x, natural.y, foot.plantWorld.z) + ankleOffset;
        const bool outOfReach = (plantedAnkle - hipWorld).Length() > STEP_REACH_LIMIT * legLength;
        // 足の向きが体の向きからずれすぎた(足首がねじれた)ら、向きを直すために踏み替える
        // 回り終わった後は小さいずれでも踏み直して、元の向きへ戻してから固定を外す(外すときに足が床の上で回らないように)
        const float twistLimit = active ? STEP_TWIST_LIMIT : STEP_TWIST_LIMIT * 0.3f;
        const bool twisted = foot.planted && hasRot &&
            rotationAngle(foot.plantRot, naturalRot) > twistLimit;
        // 向き直りでは、前足どうし・後ろ足どうしを同時に持ち上げない(対角の足で踏み替える)
        // 2本ずつ上げてよいだけだと、前足2本・後ろ足2本がそろって浮くコマが多く(記録で向き直りの59%)、跳ねて見えた
        const bool partnerStepping = turnInPlace && m_enemyPlantedFeet[i ^ 1].stepping;
        // 向き直りでは、着いた足は少しの間地面に置いておく(着いた次のフレームにまた持ち上げると、
        // 床をつま先でたたいたように見えた。記録で足が1フレームに約4上下した)
        constexpr float TURN_MIN_PLANT_SECONDS = 0.12f;
        if (foot.planted)
            foot.plantedTime += dt;
        const bool justLanded = turnInPlace && foot.plantedTime < TURN_MIN_PLANT_SECONDS;
        // 向き直りでは、体を支えている足(一番低い足)は、ほかに地面で支える足があるときだけ踏み出す
        // 向き直りの入りは歩きから立ち姿勢へつないでいる途中で、ほかの足はまだ姿勢の上で宙にある
        // そこで一番低い足を持ち上げると、4本とも床から浮いた(記録で向き直りの15%のコマ)
        bool keepsSupport = false;
        if (turnInPlace && clipFootValid[i] && clipFootY[i] - lowestClipFootY <= SUPPORT_HEIGHT)
        {
            keepsSupport = true;
            for (int j = 0; j < 4; ++j)
            {
                if (j != i && clipFootValid[j] && m_enemyPlantedFeet[j].planted && m_enemyPlantedFeet[j].air <= 0.0f &&
                    clipFootY[j] - lowestClipFootY <= SUPPORT_HEIGHT)
                    keepsSupport = false;
            }
        }
        // 向き直りの終わりは踏み戻さない(固定を外していく間に足を持ち上げると、攻撃の構えの途中で足が浮く)
        const bool releasingTurn = !active && m_enemyFootPlantTurnRelease;
        if (foot.planted && !releasingTurn &&
            (drift > STEP_DISTANCE_FORCED * legLength ||
             ((outOfReach || twisted || drift > stepDistance) && steppingCount < maxSteppingFeet && !partnerStepping &&
                 !keepsSupport && !justLanded)))
        {
            foot.planted = false;
            foot.stepping = true;
            foot.stepFrom = foot.plantWorld;
            foot.stepFromRot = foot.plantRot;
            foot.stepTime = 0.0f;
            ++steppingCount;
        }

        Vector3 target = foot.plantWorld;
        Quaternion rotation = foot.plantRot;
        float lift = 0.0f;
        if (foot.stepping)
        {
            foot.stepTime += dt;
            const float t = std::clamp(foot.stepTime / stepSeconds, 0.0f, 1.0f);
            // 着く場所: 着くまでの残りの時間と、さらに少し先まで体が回る分だけ、クリップの足の位置より先へ置く
            Vector3 lead = active
                ? carried * (stepSeconds * (1.0f - t) + STEP_LEAD_SECONDS)
                : Vector3(0.0f, 0.0f, 0.0f);
            const float leadLength = lead.Length();
            if (leadLength > STEP_LEAD_LIMIT * legLength)
                lead *= STEP_LEAD_LIMIT * legLength / leadLength;
            // 足を素早く上げながら運び始め、運び終えてから下ろす(地面すれすれで足を横へ動かすと滑って見える)
            // 上げきるまで元の場所に置いておくと、脚が届かなくなって踏み出した足は、その間体に引きずられて床の上を流れる
            const float carry = std::clamp((t - 0.05f) / 0.75f, 0.0f, 1.0f);
            // 着く場所は運んでいる間だけ体についていかせ、運び終えたら決める
            // 下ろしている間も体と一緒に動かすと、着地の瞬間に足が床すれすれを流れる (撮影の記録で毎秒200)
            // 向き直りが終わって固定を外していく間は、着く場所を決めたまま動かさない。体はもう回らないため、
            // 回り続ける分だけ先へ置いていた分が急に消え、運んでいる足が1フレームで約4飛ぶ
            if (carry < 1.0f && !releasingTurn)
            {
                foot.landWorld = natural + lead;
                foot.landRot = naturalRot;
            }
            const Vector3 land = foot.landWorld;
            const float s = carry * carry * (3.0f - 2.0f * carry);
            target = foot.stepFrom + (land - foot.stepFrom) * s;
            // 向きも運ぶ間に変える(着いた後は着いた向きのまま留める)
            rotation = Quaternion::Slerp(foot.stepFromRot, foot.landRot, s);
            // 持ち上げは速く、下ろしは運び終えてから(平方根で山の両肩を立てる)
            // 持ち上げる高さは床から測る。溜めで体が前へのめると、クリップの足の高さが床より下になり、
            // そこから持ち上げても床すれすれにしか上がらず、運ぶ足が床の上を流れた(記録で毎秒120)
            lift = std::sqrt(std::max(0.0f, std::sin(t * 3.14159265f))) *
                (std::clamp(STEP_LIFT * legLength, STEP_LIFT_MIN, STEP_LIFT_MAX) +
                    std::max(0.0f, groundBoneY - natural.y));
            if (t >= 1.0f)
            {
                foot.stepping = false;
                foot.planted = true;
                foot.plantedTime = 0.0f;
                foot.plantWorld = land;
                foot.plantRot = foot.landRot;
                ++m_enemyFootStepCount;
            }
        }
        if (foot.stepping || drift > STEP_DISTANCE_SETTLING * legLength * 1.5f ||
            (hasRot && rotationAngle(foot.plantRot, naturalRot) > STEP_TWIST_LIMIT * 0.45f))
            allHome = false;

        Vector3 goal(target.x, natural.y + lift, target.z);
        goal = natural + (goal - natural) * m_enemyFootPlantWeight;
        solveFoot(goal, rotation);
    }
    if (solved)
        m_enemyAnimationMesh->RefreshBoneMatrices(m_enemyBoneComb);
    rememberFeet();
    // 撮影の記録用: 地面に留めた足が、留めた場所からどれだけずれたか(IKが届かなかった分)
    if (!m_captureDir.empty())
    {
        for (int i = 0; i < 4; ++i)
        {
            const EnemyPlantedFoot& foot = m_enemyPlantedFeet[i];
            Vector3 toeModel{};
            if (!foot.planted || foot.air > 0.0f || !m_enemyProfile->HasBone(LEGS[i].toe) ||
                !m_enemyAnimationMesh->GetBoneModelPosition(m_enemyProfile->Bone(LEGS[i].toe), toeModel))
                continue;
            const Vector3 toe = Vector3::Transform(toeModel, modelToWorld);
            const float ex = toe.x - foot.plantWorld.x;
            const float ez = toe.z - foot.plantWorld.z;
            m_enemyFootPlantErrorMax = std::max(m_enemyFootPlantErrorMax,
                std::sqrt(ex * ex + ez * ez) * m_enemyFootPlantWeight);
        }
    }

    // 回り終わったら、足を元の位置まで踏み戻してから固定を外す
    // 向き直りの後は踏み戻しを待たずに、すぐ少しずつ外して次の攻撃のモーションへ足を渡す
    // 踏み戻すまで留めていると、構えで体を起こすモーションと足の固定が引っ張り合い、体が沈みの上限まで
    // 下がったまま0.35秒ほど止まり、外れた瞬間に約2.7落ちた(叩きつけの構えの記録)
    constexpr float TURN_RELEASE_SECONDS = 0.20f;
    if (!active && m_enemyFootPlantTurnRelease)
        m_enemyFootPlantWeight = std::max(0.0f, m_enemyFootPlantWeight - dt / TURN_RELEASE_SECONDS);
    else if (!active && (allHome || m_enemyFootPlantReleaseTime > PLANT_RELEASE_LIMIT_SECONDS))
        m_enemyFootPlantWeight = std::max(0.0f, m_enemyFootPlantWeight - dt / PLANT_FADE_OUT_SECONDS);
    if (m_enemyFootPlantWeight <= 0.0f)
        m_enemyFootPlantTurnRelease = false;
}

//----------------------------------------------------------------------------
//! つなぎを始めるときに、いま画面に出ている姿勢をつなぎ元として控える
//----------------------------------------------------------------------------
void GameScene::CaptureEnemyBlendFromPose()
{
    // 直前に描いた姿勢があれば、それをつなぎ元にする(つなぎの途中なら混ざった姿勢のまま)
    // 無いときと使えないときは、つなぎ元のクリップのコマから作る
    m_enemyAttackBlendFromPoseValid = m_enemyLastPoseUsableAsBlendFrom && m_enemyAnimationMesh &&
        !m_enemyAnimationMesh->GetLastSampledPose().empty();
    if (m_enemyAttackBlendFromPoseValid)
        m_enemyAttackBlendFromPose = m_enemyAnimationMesh->GetLastSampledPose();
    // 尾回転を途中で抜けたつなぎの途中で次のつなぎが始まった。つなぎ元に残っている体の回転の割合を引き継ぐ
    if (m_enemySpinExitBlend)
        m_enemySpinExitYawScale = m_enemyAttackBlendFromPoseValid ? m_enemySpinExitYawWeightLast : 0.0f;
}

//----------------------------------------------------------------------------
//! 撮影の記録用に、地面に着いている足がワールドで動いた速さを測る
//----------------------------------------------------------------------------
void GameScene::MeasureEnemyFootSlide(float deltaSeconds)
{
    if (m_captureDir.empty() || deltaSeconds <= 0.0f)
        return;
    bool valid = true;
    static constexpr EnemyBone ANKLES[4] = {
        EnemyBone::FrontAnkleL, EnemyBone::FrontAnkleR, EnemyBone::BackAnkleL, EnemyBone::BackAnkleR };
    for (int i = 0; i < 4; ++i)
    {
        Vector3 foot{};
        if (!GetEnemyBoneWorld(ENEMY_FOOT_BONES[i], foot))
        {
            valid = false;
            continue;
        }
        // 足首(かかと)も測る。つま先の点だけ留まっていても、足が床の上で向きを変えると足首が横へ動く
        Vector3 ankle = foot;
        GetEnemyBoneWorld(ANKLES[i], ankle);
        // 地面に着いている(前後の更新とも床から踏んだとみなす高さより下)足が、横へ動いた速さ
        const Vector3 previous = m_enemyFootPrevWorld[i];
        const Vector3 previousAnkle = m_enemyAnklePrevWorld[i];
        m_enemyFootPrevWorld[i] = foot;
        m_enemyAnklePrevWorld[i] = ankle;
        if (!m_enemyFootPrevValid)
            continue;
        if (foot.y - ARENA_FLOOR_TOP_Y >= ENEMY_FOOT_CONTACT_HEIGHT ||
            previous.y - ARENA_FLOOR_TOP_Y >= ENEMY_FOOT_CONTACT_HEIGHT)
            continue;
        const float dx = foot.x - previous.x;
        const float dz = foot.z - previous.z;
        const float ax = ankle.x - previousAnkle.x;
        const float az = ankle.z - previousAnkle.z;
        const float speed = std::max(std::sqrt(dx * dx + dz * dz), std::sqrt(ax * ax + az * az)) / deltaSeconds;
        if (speed > m_enemyFootSlideMax)
        {
            m_enemyFootSlideMax = speed;
            m_enemyFootSlideFoot = i;
        }
    }
    m_enemyFootPrevValid = valid;
}

//----------------------------------------------------------------------------
//! 名前で指定した敵の骨の、描画している姿勢でのワールド座標を求める
//----------------------------------------------------------------------------
bool GameScene::GetEnemyBoneWorld(const char* bone, Vector3& out) const
{
    if (!m_enemyAnimationMesh || m_enemies.empty() || !m_enemies.front())
        return false;
    Vector3 model{};
    if (!m_enemyAnimationMesh->GetBoneModelPosition(bone, model))
        return false;
    out = Vector3::Transform(model, m_enemies.front()->getRenderSRT().GetMatrix());
    return true;
}

//----------------------------------------------------------------------------
//! 役割で指定した敵の骨の、描画している姿勢でのワールド座標を求める
//----------------------------------------------------------------------------
bool GameScene::GetEnemyBoneWorld(EnemyBone role, Vector3& out) const
{
    if (!m_enemyProfile->HasBone(role))
        return false;
    return GetEnemyBoneWorld(m_enemyProfile->BoneName(role), out);
}

//----------------------------------------------------------------------------
//! 敵の骨のローカル座標で指定した点の、描画している姿勢でのワールド座標を求める
//----------------------------------------------------------------------------
bool GameScene::GetEnemyBoneLocalPointWorld(const std::string& bone, const Vector3& local, Vector3& out) const
{
    if (!m_enemyAnimationMesh || m_enemies.empty() || !m_enemies.front())
        return false;
    const auto& globals = m_enemyAnimationMesh->GetDebugBoneMatrices();
    const auto found = globals.find(bone);
    if (found == globals.end())
        return false;
    out = Vector3::Transform(Vector3::Transform(local, found->second), m_enemies.front()->getRenderSRT().GetMatrix());
    return true;
}

//----------------------------------------------------------------------------
//! 敵の尾の骨の位置と尾の先を、根元から先へ並べて求める
//----------------------------------------------------------------------------
bool GameScene::GetEnemyTailPoints(std::vector<Vector3>& points) const
{
    points.clear();
    Vector3 position{};
    if (!m_enemyProfile->tailBones.empty())
    {
        for (const std::string& bone : m_enemyProfile->tailBones)
        {
            if (!GetEnemyBoneWorld(bone.c_str(), position))
                return false;
            points.push_back(position);
        }
        if (!GetEnemyBoneLocalPointWorld(m_enemyProfile->tailBones.back(), m_enemyProfile->tailTipLocal, position))
            return false;
        points.push_back(position);
        return true;
    }
    for (const EnemyBone role : { EnemyBone::Tail1, EnemyBone::Tail2, EnemyBone::Tail3 })
    {
        if (!GetEnemyBoneWorld(role, position))
            return false;
        points.push_back(position);
    }
    points.push_back(points[2] + (points[2] - points[1]) * m_enemyProfile->tailTipExtend);
    return true;
}

//----------------------------------------------------------------------------
//! 敵の攻撃に使う部位 (爪・頭・尾) の根元と先端のワールド座標を求める
//----------------------------------------------------------------------------
bool GameScene::GetEnemyStrikeSegment(EnemyStrikePart part, Vector3& root, Vector3& tip) const
{
    switch (part)
    {
    case EnemyStrikePart::RightClaw:
        // 前脚の脛から爪の先まで
        return GetEnemyBoneWorld(EnemyBone::FrontLowerR, root) && GetEnemyBoneWorld(EnemyBone::RightClaw, tip);
    case EnemyStrikePart::LeftClaw:
        return GetEnemyBoneWorld(EnemyBone::FrontLowerL, root) && GetEnemyBoneWorld(EnemyBone::LeftClaw, tip);
    case EnemyStrikePart::Tail:
    {
        // 尾の付け根からの真っすぐな線は、曲がった尾から離れて何も無い所を通る。先端から3区間ぶんなら曲がりが小さく、軌跡の帯が尾に沿う
        constexpr size_t TAIL_SEGMENT_SECTIONS = 3;
        std::vector<Vector3> points;
        if (!GetEnemyTailPoints(points) || points.size() <= TAIL_SEGMENT_SECTIONS)
            return false;
        root = points[points.size() - 1 - TAIL_SEGMENT_SECTIONS];
        tip = points.back();
        return true;
    }
    case EnemyStrikePart::Head:
    default:
        if (!m_enemyMouthValid || !GetEnemyBoneWorld(EnemyBone::Neck3, root))
            return false;
        tip = m_enemyMouthPosition + (m_enemyMouthPosition - root) * m_enemyProfile->headTrailExtend;
        return true;
    }
}

//----------------------------------------------------------------------------
//! 叩き付け・噛みつき・薙ぎ払いで、いま振っている部位を返す
//----------------------------------------------------------------------------
EnemyStrikePart GameScene::GetEnemyAttackStrikePart(const EnemyAttackClipBinding* binding) const
{
    if (binding == nullptr)
        return EnemyStrikePart::Head;
    // 左右反転しているのは叩き付けの2連の2発目だけで、右前脚の爪の通り道が左前脚へ移る
    if (m_enemyComboMirrored && binding->strikePart == EnemyStrikePart::RightClaw)
        return EnemyStrikePart::LeftClaw;
    return binding->strikePart;
}

namespace
{
    //----------------------------------------------------------------------------
    //! 竜の頭を、太い後ろ (頭蓋) と細い前 (鼻先) の2つのカプセルにして足す
    //! @param  [in,out] shapes      カプセルを末尾へ足す一覧
    //! @param  [in]     neckTip     首の先 (頭の根元) のワールド座標
    //! @param  [in]     mouth       口先のワールド座標
    //! @param  [in]     skullRadius 頭蓋のカプセルの半径
    //! @param  [in]     snoutRadius 鼻先のカプセルの半径
    //! @param  [in]     split       首の先から口先までのうち、頭蓋と鼻先を分ける位置の割合 (0〜1)
    //! @param  [in]     snoutReach  鼻先の丸い端を口先から前へ出す長さ。負なら手前で止める
    //! @detail 受ける形と、噛みつきの攻撃する形で共通に使います。
    //!         鼻先の芯は口先から半径の分だけ手前で止め、丸い端がちょうど口先に来るようにします。芯を口先まで伸ばすと、半径の分だけ口の先の何も無い所まで判定が出ます。
    //----------------------------------------------------------------------------
    void AppendEnemyHeadCapsules(
        Combat::HitShapeList& shapes,
        const Vector3& neckTip,
        const Vector3& mouth,
        float skullRadius,
        float snoutRadius,
        float split,
        float snoutReach)
    {
        const Vector3 axis = mouth - neckTip;
        const float length = axis.Length();
        if (length < 0.0001f)
        {
            shapes.push_back({ neckTip, mouth, skullRadius, Combat::HitPart::Head });
            return;
        }
        const Vector3 direction = axis / length;
        const Vector3 middle = neckTip + axis * std::clamp(split, 0.0f, 1.0f);
        // 鼻先の芯の先。丸い端が「口先 + snoutReach」で止まる位置。分け目より手前にはしない(短い頭でも鼻先の形を残す)
        const float snoutEndAlong = (std::max)(length * split, length + snoutReach - snoutRadius);
        shapes.push_back({ neckTip, middle, skullRadius, Combat::HitPart::Head });
        shapes.push_back({ middle, neckTip + direction * snoutEndAlong, snoutRadius, Combat::HitPart::Head });
    }
}    // namespace

//----------------------------------------------------------------------------
//! 敵の受ける形 (頭・首・胴・尾・脚・翼) を骨の位置から作る
//----------------------------------------------------------------------------
Combat::HitShapeList GameScene::BuildEnemyHurtShapes() const
{
    using Combat::HitPart;
    Combat::HitShapeList shapes;
    if (!m_enemyAnimationMesh || m_enemies.empty() || !m_enemies.front())
        return shapes;
    const EnemyHitRadii& radii = m_enemyProfile->hitRadii;
    const float scale = Combat::EnemyReachScale();
    shapes.reserve(24);
    // 役割の骨を順に結んだ線分を、同じ部位のカプセルとして足す。モデルに無い骨は飛ばしてつなぐ
    const auto addChain = [&](std::initializer_list<EnemyBone> chain, float radius, HitPart part)
    {
        bool hasPrevious = false;
        Vector3 previous{};
        for (const EnemyBone role : chain)
        {
            Vector3 position{};
            if (!GetEnemyBoneWorld(role, position))
                continue;
            if (hasPrevious)
                shapes.push_back({ previous, position, radius * scale, part });
            previous = position;
            hasPrevious = true;
        }
    };
    // 頭は首の先から口先まで(口先は骨の無い点なので、UpdateEnemyMouthPosition が求めたものを使う)
    Vector3 neck3{};
    if (m_enemyMouthValid && GetEnemyBoneWorld(EnemyBone::Neck3, neck3))
        AppendEnemyHeadCapsules(shapes, neck3, m_enemyMouthPosition,
            radii.head * scale, radii.headSnout * scale, radii.headSplit, radii.headSnoutReach * scale);
    addChain({ EnemyBone::Neck1, EnemyBone::Neck2, EnemyBone::Neck3 }, radii.neck, HitPart::Neck);
    addChain({ EnemyBone::Neck1, EnemyBone::Body, EnemyBone::Tail1 }, radii.body, HitPart::Body);
    // 尾(Wyvern は先で反り上がるので、骨を1本ずつ結ぶ extraHurtChains で作る)
    if (m_enemyProfile->hurtTailFromRoles)
    {
        addChain({ EnemyBone::Tail1, EnemyBone::Tail2, EnemyBone::Tail3 }, radii.tail, HitPart::Tail);
        // 尾の先は最後の骨よりさらに先にある(壁の押し出し・攻撃の通り道と同じ延ばし方)
        Vector3 tail2{};
        Vector3 tail3{};
        if (GetEnemyBoneWorld(EnemyBone::Tail2, tail2) && GetEnemyBoneWorld(EnemyBone::Tail3, tail3))
            shapes.push_back({ tail3, tail3 + (tail3 - tail2) * m_enemyProfile->tailTipExtend, radii.tailTip * scale, HitPart::Tail });
    }
    // 脚(Wyvern は足首・手首を含めて extraHurtChains で作る)
    if (m_enemyProfile->hurtLegsFromRoles)
    {
        addChain({ EnemyBone::FrontUpperL, EnemyBone::FrontLowerL }, radii.upperLeg, HitPart::FrontLegL);
        addChain({ EnemyBone::FrontLowerL, EnemyBone::FrontFootL }, radii.lowerLeg, HitPart::FrontLegL);
        addChain({ EnemyBone::FrontUpperR, EnemyBone::FrontLowerR }, radii.upperLeg, HitPart::FrontLegR);
        addChain({ EnemyBone::FrontLowerR, EnemyBone::FrontFootR }, radii.lowerLeg, HitPart::FrontLegR);
        addChain({ EnemyBone::BackUpperL, EnemyBone::BackLowerL }, radii.upperLeg, HitPart::BackLegL);
        addChain({ EnemyBone::BackLowerL, EnemyBone::BackFootL }, radii.lowerLeg, HitPart::BackLegL);
        addChain({ EnemyBone::BackUpperR, EnemyBone::BackLowerR }, radii.upperLeg, HitPart::BackLegR);
        addChain({ EnemyBone::BackLowerR, EnemyBone::BackFootR }, radii.lowerLeg, HitPart::BackLegR);
    }
    // 翼(手続きで広げる翼のあるモデル。Wyvern の翼は前脚の手首から出る指なので extraHurtChains で作る)
    addChain({ EnemyBone::WingRootL, EnemyBone::WingTipL }, radii.wing, HitPart::WingL);
    addChain({ EnemyBone::WingRootR, EnemyBone::WingTipR }, radii.wing, HitPart::WingR);
    // 役割の骨では表せない部位(Wyvern の翼など)。骨の名前で結ぶ
    for (const EnemyHitChain& chain : m_enemyProfile->extraHurtChains)
    {
        bool hasPrevious = false;
        Vector3 previous{};
        for (const std::string& boneName : chain.bones)
        {
            Vector3 position{};
            if (!GetEnemyBoneWorld(boneName.c_str(), position))
                continue;
            if (hasPrevious)
                shapes.push_back({ previous, position, chain.radius * scale, chain.part });
            previous = position;
            hasPrevious = true;
        }
        // 最後の骨より先にある体(尾の棘など)は、骨の線とは向きが違うので別のカプセルにする
        Vector3 tip{};
        if (hasPrevious && chain.tipLocal.LengthSquared() > 0.0f &&
            GetEnemyBoneLocalPointWorld(chain.bones.back(), chain.tipLocal, tip))
            shapes.push_back({ previous, tip, chain.radius * scale, chain.part });
    }
    return shapes;
}

//----------------------------------------------------------------------------
//! 受ける形がモデルの実際の太さに合っているかを測り、部位ごとの表の文字列にする
//----------------------------------------------------------------------------
std::string GameScene::MeasureEnemyHurtShapeFit() const
{
    if (!m_enemyAnimationMesh || m_enemies.empty() || !m_enemies.front())
        return "敵がいない";
    const Combat::HitShapeList shapes = BuildEnemyHurtShapes();
    if (shapes.empty())
        return "受ける形が無い";
    std::vector<Vector3> vertices;
    m_enemyAnimationMesh->GetAnimatedVertexPositions(vertices, 60000);
    const Matrix4x4 world = m_enemies.front()->getRenderSRT().GetMatrix();

    // 形ごとに、割り当てた頂点の「芯からの距離」と「芯の両端からのはみ出し」を集める
    struct Fit
    {
        std::vector<float> radial;
        std::array<std::vector<float>, 4> radialBySection; ///< 芯を4つに分けた区間ごと(始点側から)
        float beyondA = 0.0f; ///< 芯の始点より手前へ出た長さの最大
        float beyondB = 0.0f; ///< 芯の終点より先へ出た長さの最大
        size_t total = 0;     ///< 割り当てた頂点の数(両端の外も含む)
        size_t inside = 0;    ///< そのうち、どれかのカプセルの内側にある数(重なった別の形の内側でもよい)
        Vector3 outsideSum{}; ///< どのカプセルにも入らない頂点の位置の和(敵から見た 右/前/上)
        float outsideGap = 0.0f; ///< どのカプセルにも入らない頂点の、一番近い面からの距離の最大
    };
    // 外れた頂点の場所を、敵から見た向き(右/前/上)で示す
    const SRT enemySrt = m_enemies.front()->getRenderSRT();
    const Vector3 enemyForward(-std::sin(enemySrt.rot.y), 0.0f, -std::cos(enemySrt.rot.y));
    const Vector3 enemyRight(std::cos(enemySrt.rot.y), 0.0f, -std::sin(enemySrt.rot.y));
    std::vector<Fit> fits(shapes.size());
    for (const Vector3& local : vertices)
    {
        const Vector3 point = Vector3::Transform(local, world);
        size_t best = 0;
        float bestDistance = (std::numeric_limits<float>::max)();
        float bestAlong = 0.0f;
        float bestLength = 0.0f;
        float nearestSurface = (std::numeric_limits<float>::max)(); // 負なら内側
        for (size_t index = 0; index < shapes.size(); ++index)
        {
            const Vector3 axis = shapes[index].b - shapes[index].a;
            const float length = axis.Length();
            const float along = length > 0.0001f ? (point - shapes[index].a).Dot(axis) / length : 0.0f;
            const float clamped = (std::clamp)(along, 0.0f, length);
            const Vector3 nearest = length > 0.0001f ? shapes[index].a + axis * (clamped / length) : shapes[index].a;
            const float distance = (point - nearest).Length();
            nearestSurface = (std::min)(nearestSurface, distance - shapes[index].radius);
            if (distance < bestDistance)
            {
                bestDistance = distance;
                best = index;
                bestAlong = along;
                bestLength = length;
            }
        }
        Fit& fit = fits[best];
        ++fit.total;
        if (nearestSurface <= 0.0f)
        {
            ++fit.inside;
        }
        else
        {
            const Vector3 offset = point - enemySrt.pos;
            fit.outsideSum += Vector3(offset.Dot(enemyRight), offset.Dot(enemyForward), offset.y);
            fit.outsideGap = (std::max)(fit.outsideGap, nearestSurface);
        }
        // 芯の横方向の距離(両端の外にある頂点は、はみ出しとして別に数える)
        if (bestAlong >= 0.0f && bestAlong <= bestLength)
        {
            fit.radial.push_back(bestDistance);
            const size_t section = bestLength > 0.0001f
                ? (std::min)(static_cast<size_t>(3), static_cast<size_t>(bestAlong / bestLength * 4.0f))
                : 0;
            fit.radialBySection[section].push_back(bestDistance);
        }
        fit.beyondA = (std::max)(fit.beyondA, -bestAlong);
        fit.beyondB = (std::max)(fit.beyondB, bestAlong - bestLength);
    }

    const auto percentile = [](std::vector<float>& values, float ratio)
    {
        if (values.empty())
            return 0.0f;
        const size_t index = (std::min)(values.size() - 1, static_cast<size_t>(ratio * static_cast<float>(values.size() - 1)));
        return values[index];
    };
    std::string report = "部位  頂点数  内側の割合  今の半径  芯の長さ  芯からの距離(50%/90%/最大)  始点の外/終点の外  区間ごとの75%(始点側から)  外れた頂点(面からの最大・中心の右/前/上)\n";
    char line[400];
    size_t allInside = 0;
    for (size_t index = 0; index < shapes.size(); ++index)
    {
        Fit& fit = fits[index];
        std::sort(fit.radial.begin(), fit.radial.end());
        float sectionP75[4]{};
        for (size_t section = 0; section < 4; ++section)
        {
            std::sort(fit.radialBySection[section].begin(), fit.radialBySection[section].end());
            sectionP75[section] = percentile(fit.radialBySection[section], 0.75f);
        }
        const float length = (shapes[index].b - shapes[index].a).Length();
        allInside += fit.inside;
        const size_t outsideCount = fit.total - fit.inside;
        const Vector3 outsideCenter = outsideCount > 0 ? fit.outsideSum / static_cast<float>(outsideCount) : Vector3(0.0f, 0.0f, 0.0f);
        snprintf(line, sizeof(line), "%2zu %-6s 頂点%5zu  内側%3.0f%%  半径%5.1f  長さ%5.1f  距離%5.1f/%5.1f/%5.1f  外%5.1f/%5.1f  区間%5.1f/%5.1f/%5.1f/%5.1f  外れ%5.1f (%6.1f/%6.1f/%6.1f)\n",
            index,
            Combat::HitPartDebugName(shapes[index].part),
            fit.total,
            fit.total > 0 ? 100.0f * static_cast<float>(fit.inside) / static_cast<float>(fit.total) : 0.0f,
            shapes[index].radius,
            length,
            percentile(fit.radial, 0.5f),
            percentile(fit.radial, 0.9f),
            fit.radial.empty() ? 0.0f : fit.radial.back(),
            fit.beyondA,
            fit.beyondB,
            sectionP75[0], sectionP75[1], sectionP75[2], sectionP75[3],
            fit.outsideGap, outsideCenter.x, outsideCenter.y, outsideCenter.z);
        report += line;
    }
    snprintf(line, sizeof(line), "全体: 頂点 %zu のうち %.0f%% がどれかの形の内側\n",
        vertices.size(), vertices.empty() ? 0.0f : 100.0f * static_cast<float>(allInside) / static_cast<float>(vertices.size()));
    report += line;
    return report;
}

//----------------------------------------------------------------------------
//! 敵の今の攻撃で振っている部位の形を、前のフレームからの先端の通り道も含めて作る
//----------------------------------------------------------------------------
Combat::HitShapeList GameScene::BuildEnemyAttackShapes()
{
    using Combat::HitPart;
    Combat::HitShapeList shapes;
    if (!m_enemyAnimationMesh || m_enemies.empty() || !m_enemies.front())
    {
        m_enemyStrikePreviousTipValid.fill(false);
        return shapes;
    }
    const EnemyHitRadii& radii = m_enemyProfile->hitRadii;
    const float scale = Combat::EnemyReachScale();

    // 攻撃に使う部位(頭・左右の前脚の爪・尾)の根元と先端。並びは EnemyStrikePart と同じ
    // 先端は前のフレームの位置を覚えておき、その間の通り道もカプセルにする
    // (速く振ったとき、1フレームの間にプレイヤーの体を飛び越して当たらないことがないように)
    constexpr size_t PART_COUNT = static_cast<size_t>(EnemyStrikePart::Count);
    std::array<Vector3, PART_COUNT> roots{};
    std::array<Vector3, PART_COUNT> tips{};
    std::array<bool, PART_COUNT> valid{};
    constexpr size_t HEAD = static_cast<size_t>(EnemyStrikePart::Head);
    constexpr size_t CLAW = static_cast<size_t>(EnemyStrikePart::RightClaw);
    constexpr size_t LEFT_CLAW = static_cast<size_t>(EnemyStrikePart::LeftClaw);
    constexpr size_t TAIL = static_cast<size_t>(EnemyStrikePart::Tail);
    // 頭は首の先から口先まで(軌跡用の延長 headTrailExtend は見た目のためのものなので使わない)
    valid[HEAD] = m_enemyMouthValid && GetEnemyBoneWorld(EnemyBone::Neck3, roots[HEAD]);
    tips[HEAD] = m_enemyMouthPosition;
    valid[CLAW] = GetEnemyStrikeSegment(EnemyStrikePart::RightClaw, roots[CLAW], tips[CLAW]);
    valid[LEFT_CLAW] = GetEnemyStrikeSegment(EnemyStrikePart::LeftClaw, roots[LEFT_CLAW], tips[LEFT_CLAW]);
    valid[TAIL] = GetEnemyStrikeSegment(EnemyStrikePart::Tail, roots[TAIL], tips[TAIL]);

    const auto addSweep = [&](size_t index, float radius, HitPart part)
    {
        if (valid[index] && m_enemyStrikePreviousTipValid[index] &&
            (tips[index] - m_enemyStrikePreviousTip[index]).LengthSquared() > 0.01f)
            shapes.push_back({ m_enemyStrikePreviousTip[index], tips[index], radius, part });
    };
    const auto addPart = [&](EnemyStrikePart part)
    {
        const size_t index = static_cast<size_t>(part);
        if (!valid[index])
            return;
        switch (part)
        {
        case EnemyStrikePart::RightClaw:
        case EnemyStrikePart::LeftClaw:
        {
            // 前脚の脛から爪の先まで。上腕は含めない(振り下ろす爪の内側=懐は安全にする)
            const float radius = radii.strikeClaw * scale;
            shapes.push_back({ roots[index], tips[index], radius, HitPart::Claw });
            addSweep(index, radius, HitPart::Claw);
            break;
        }
        case EnemyStrikePart::Tail:
        {
            // 尾は曲がるので、骨を1本ずつ結ぶ。根元から先端までを1本で結ぶと、曲がった内側の何も無い所まで当たる
            const float radius = radii.strikeTail * scale;
            std::vector<Vector3> points;
            GetEnemyTailPoints(points);
            for (size_t i = 0; i + 1 < points.size(); ++i)
                shapes.push_back({ points[i], points[i + 1], radius, HitPart::Tail });
            addSweep(index, radius, HitPart::Tail);
            break;
        }
        case EnemyStrikePart::Head:
        default:
        {
            // 受ける形と同じく、太い後ろと細い前(噛みつく口先)に分ける。通り道は口先なので細い方の半径
            const float snoutRadius = radii.strikeHeadSnout * scale;
            AppendEnemyHeadCapsules(shapes, roots[index], tips[index],
                radii.strikeHead * scale, snoutRadius, radii.headSplit, radii.headSnoutReach * scale);
            addSweep(index, snoutRadius, HitPart::Head);
            break;
        }
        }
    };

    switch (m_enemies.front()->getAttackKind())
    {
    case Combat::EnemyAttackKind::Slam:
    case Combat::EnemyAttackKind::Bite:
    case Combat::EnemyAttackKind::Sweep:
    {
        // 専用のクリップがあるモデル(Wyvern)は、そのクリップで振る部位(爪・頭・尾)
        // Cethiel のドラゴンは1本の攻撃クリップで頭を振り下ろすので頭(軌跡と同じ決め方)
        const EnemyAttackClipBinding* binding = EnemyAttackBindingFor(m_enemies.front()->getAttackKind());
        addPart(GetEnemyAttackStrikePart(binding));
        break;
    }
    case Combat::EnemyAttackKind::TailSpin:
        addPart(EnemyStrikePart::Tail);
        break;
    case Combat::EnemyAttackKind::Charge:
    {
        // 突進は体ごとぶつかる。頭・首・胴・前脚で当てる(尾と後脚は体の後ろを付いてくるだけ)
        for (const Combat::HitCapsule& shape : BuildEnemyHurtShapes())
        {
            if (shape.part == HitPart::Head || shape.part == HitPart::Neck || shape.part == HitPart::Body ||
                shape.part == HitPart::FrontLegL || shape.part == HitPart::FrontLegR)
                shapes.push_back(shape);
        }
        break;
    }
    case Combat::EnemyAttackKind::Fireball:
    default:
        // 火球は飛んでいく火球が当たり判定を持つ(体では当てない)
        break;
    }

    for (size_t i = 0; i < tips.size(); ++i)
    {
        m_enemyStrikePreviousTipValid[i] = valid[i];
        if (valid[i])
            m_enemyStrikePreviousTip[i] = tips[i];
    }
    return shapes;
}

//----------------------------------------------------------------------------
//! モデルの表の別名から、読み込んだモデルにあるプレイヤーの骨の名前を選ぶ
//----------------------------------------------------------------------------
void GameScene::ResolvePlayerJointBones()
{
    m_playerJointBones = {};
    if (!m_playerAnimationMesh)
        return;
    const std::vector<std::string> names = m_playerAnimationMesh->GetBoneNames();
    const auto lower = [](std::string text)
    {
        std::transform(text.begin(), text.end(), text.begin(),
            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return text;
    };
    const CharacterModelProfile& profile = GetPlayerModelProfile();
    for (size_t joint = 0; joint < m_playerJointBones.size(); ++joint)
    {
        for (const std::string& alias : profile.canonicalAliases[joint])
        {
            const auto found = std::find_if(names.begin(), names.end(),
                [&](const std::string& name) { return name == alias || lower(name) == lower(alias); });
            if (found != names.end())
            {
                m_playerJointBones[joint] = *found;
                break;
            }
        }
    }
}

//----------------------------------------------------------------------------
//! プレイヤーの受ける形 (頭・胴・腕・脚) を骨の位置から作る
//----------------------------------------------------------------------------
Combat::HitShapeList GameScene::BuildPlayerHurtShapes(
    const GM31::GE::Collision::BoundingBoxOBB& playerObb) const
{
    using Combat::HitPart;
    Combat::HitShapeList shapes;
    if (!m_player)
        return shapes;
    const Matrix4x4 world = m_player->getRenderSRT().GetMatrix();
    const auto joint = [&](CanonicalJoint which, Vector3& out)
    {
        const std::string& name = m_playerJointBones[static_cast<size_t>(which)];
        Vector3 model{};
        if (name.empty() || !m_playerAnimationMesh || !m_playerAnimationMesh->GetBoneModelPosition(name, model))
            return false;
        out = Vector3::Transform(model, world);
        return true;
    };
    const auto addBone = [&](CanonicalJoint from, CanonicalJoint to, float radius, HitPart part)
    {
        Vector3 a{};
        Vector3 b{};
        if (joint(from, a) && joint(to, b))
            shapes.push_back({ a, b, radius, part });
    };
    // 太さは身長約18(騎士・Sword and Shield Pack とも)に合わせた値
    // 骨から作るので、前転で体を丸める・攻撃で踏み込むといった姿勢がそのまま判定になる
    addBone(CanonicalJoint::Hips, CanonicalJoint::Neck, 2.8f, HitPart::Body);
    Vector3 neck{};
    Vector3 head{};
    if (joint(CanonicalJoint::Neck, neck) && joint(CanonicalJoint::Head, head))
    {
        // 頭の骨は頭の付け根にあるので、首→頭の向きへ頭の大きさ分だけ延ばす
        Vector3 up = head - neck;
        if (up.LengthSquared() > 0.0001f)
            up.Normalize();
        else
            up = Vector3(0.0f, 1.0f, 0.0f);
        shapes.push_back({ head, head + up * 1.6f, 1.6f, HitPart::Head });
    }
    addBone(CanonicalJoint::LeftUpperArm, CanonicalJoint::LeftLowerArm, 1.1f, HitPart::ArmL);
    addBone(CanonicalJoint::LeftLowerArm, CanonicalJoint::LeftHand, 1.0f, HitPart::ArmL);
    addBone(CanonicalJoint::RightUpperArm, CanonicalJoint::RightLowerArm, 1.1f, HitPart::ArmR);
    addBone(CanonicalJoint::RightLowerArm, CanonicalJoint::RightHand, 1.0f, HitPart::ArmR);
    addBone(CanonicalJoint::LeftUpperLeg, CanonicalJoint::LeftLowerLeg, 1.5f, HitPart::LegL);
    addBone(CanonicalJoint::LeftLowerLeg, CanonicalJoint::LeftFoot, 1.2f, HitPart::LegL);
    addBone(CanonicalJoint::RightUpperLeg, CanonicalJoint::RightLowerLeg, 1.5f, HitPart::LegR);
    addBone(CanonicalJoint::RightLowerLeg, CanonicalJoint::RightFoot, 1.2f, HitPart::LegR);

    // 胴の骨が取れないモデルでは、体を包む箱から縦長のカプセルを1つ作る (体を包む箱とほぼ同じ広さ)
    const bool hasBody = std::any_of(shapes.begin(), shapes.end(),
        [](const Combat::HitCapsule& shape) { return shape.part == HitPart::Body; });
    if (!hasBody)
    {
        shapes.clear();
        const float radius = std::max(0.5f, std::min(playerObb.lengthx, playerObb.lengthz) * 0.5f);
        const float halfCore = std::max(0.0f, playerObb.lengthy * 0.5f - radius);
        shapes.push_back({
            playerObb.worldcenter - playerObb.axisY * halfCore,
            playerObb.worldcenter + playerObb.axisY * halfCore,
            radius, HitPart::Body });
    }
    return shapes;
}

//----------------------------------------------------------------------------
//! 咆哮のクリップの再生位置 (クリップの秒) を返す。咆哮でなければ負
//----------------------------------------------------------------------------
float GameScene::EnemyRoarClipTime(enemy::MotionState state) const
{
    if (m_enemyRoarAnimation == nullptr || m_enemies.empty() || !m_enemies.front())
        return -1.0f;
    const EnemyModelProfile& p = *m_enemyProfile;
    const auto lerp = [](float a, float b, float t) { return a + (b - a) * std::clamp(t, 0.0f, 1.0f); };
    if (m_enemyIntroActive || m_enemyIntroRoarTail)
    {
        // 登場: 着地してから声までの間に、頭を低く下げてうなり、首を持ち上げ始める(クリップの0〜roarSoundStart)
        // 声が大きい間(鳴り始めから INTRO_ROAR_HOLD_END 秒)は口を開けたまま吠え続け(〜roarHoldEnd)、
        // 声が弱まったら口を閉じて元の姿勢へ戻る(クリップ本来の速さ)
        const float sinceLanding = m_enemyIntroTime - p.introFallSeconds;
        if (sinceLanding < 0.0f)
            return -1.0f;
        const float sinceSound = sinceLanding - p.introRoarDelay;
        if (sinceSound < 0.0f)
            return p.introRoarDelay > 0.0f ? lerp(0.0f, p.roarSoundStart, sinceLanding / p.introRoarDelay) : p.roarSoundStart;
        const float holdSeconds = Combat::PoseTuning::INTRO_ROAR_HOLD_END;
        if (sinceSound < holdSeconds)
            return lerp(p.roarSoundStart, p.roarHoldEnd, sinceSound / holdSeconds);
        return std::min(p.roarHoldEnd + (sinceSound - holdSeconds), p.roarClipEnd);
    }
    if (state == enemy::MotionState::Roar)
    {
        // 戦闘中の咆哮(怒り・勝ち誇り)は短い(ENEMY_RAGE_ROAR_SECONDS)
        // うなりは飛ばし、すぐ口を開け(0.25秒で開き切る)、開けたまま吠えて、終わり際に閉じる
        const float t = m_enemies.front()->getStateTime();
        const float duration = Combat::Tuning::ENEMY_RAGE_ROAR_SECONDS;
        const float openEnd = p.roarOpenStart + 0.65f;
        constexpr float OPEN_SECONDS = 0.25f;
        constexpr float CLOSE_SECONDS = 0.30f;
        if (t < OPEN_SECONDS)
            return lerp(p.roarOpenStart, openEnd, t / OPEN_SECONDS);
        if (t < duration - CLOSE_SECONDS)
            return lerp(openEnd, p.roarHoldEnd, (t - OPEN_SECONDS) / (duration - CLOSE_SECONDS - OPEN_SECONDS));
        return lerp(p.roarHoldEnd, p.roarClipEnd, (t - (duration - CLOSE_SECONDS)) / CLOSE_SECONDS);
    }
    return -1.0f;
}

//----------------------------------------------------------------------------
//! 攻撃の種類に対応する専用クリップの割り当てを返す。専用クリップが使えなければ nullptr
//----------------------------------------------------------------------------
const EnemyAttackClipBinding* GameScene::EnemyAttackBindingFor(Combat::EnemyAttackKind kind) const
{
    const EnemyAttackClipBinding* binding = m_enemyProfile->AttackClipFor(kind);
    // クリップの読み込みに失敗していたら、共通の攻撃クリップ(と元の再生区間)へ戻す
    return binding != nullptr && EnemyAttackAnimationFor(kind) != m_enemyAttackAnimation ? binding : nullptr;
}

//----------------------------------------------------------------------------
//! 攻撃の種類に対応するクリップを返す。専用クリップが無ければ共通の攻撃クリップ
//----------------------------------------------------------------------------
aiAnimation* GameScene::EnemyAttackAnimationFor(Combat::EnemyAttackKind kind) const
{
    size_t index = m_enemyAttackClipAnimations.size();
    switch (kind)
    {
    case Combat::EnemyAttackKind::Slam:  index = 0; break;
    case Combat::EnemyAttackKind::Bite:  index = 1; break;
    case Combat::EnemyAttackKind::Sweep: index = 2; break;
    default: break;
    }
    if (index < m_enemyAttackClipAnimations.size() && m_enemyAttackClipAnimations[index] != nullptr)
        return m_enemyAttackClipAnimations[index];
    return m_enemyAttackAnimation;
}

//----------------------------------------------------------------------------
//! 出ている敵の動きの演出と攻撃の通り道を消す
//----------------------------------------------------------------------------
void GameScene::ClearEnemyMotionEffects()
{
    m_enemyMotionFx.Clear();
    m_enemyDrool.Clear();
    m_enemyTailTrail.Clear();
    m_enemyHeadTrail.Clear();
    m_enemyRoarFxSeconds = 0.0f;
    m_roarDistortion.Clear();
}

//----------------------------------------------------------------------------
//! 咆哮の衝撃波を、指定した秒数のあいだ出し続ける
//----------------------------------------------------------------------------
void GameScene::StartEnemyRoarEffect(float seconds)
{
    m_enemyRoarFxSeconds = std::max(m_enemyRoarFxSeconds, seconds);
    m_enemyRoarRingTimer = 0.0f;
    // 声の圧で画面を歪ませる。吠えた瞬間に強く打ち、吠えている間は震わせる
    m_roarDistortion.Start(seconds);
    // 吠えた瞬間の声の圧で、足元の土が輪になって吹き飛ぶ
    if (!m_enemies.empty() && m_enemies.front())
    {
        Vector3 ground = m_enemies.front()->getSRT().pos;
        ground.y = ARENA_FLOOR_TOP_Y;
        m_enemyMotionFx.SpawnGroundRing(ground, 95.0f, 0.75f, 0.35f);
        m_enemyMotionFx.SpawnDust(ground, Vector3(0.0f, 0.0f, 0.0f), 10, 70.0f, 11.0f, 1.1f, 0.20f);
    }
}

//----------------------------------------------------------------------------
//! 確定した骨の姿勢から、敵の動きに付ける演出を出して進める
//----------------------------------------------------------------------------
void GameScene::UpdateEnemyMotionEffects(float deltaSeconds)
{
    if (!m_enemies.empty() && m_enemies.front())
    {
        UpdateEnemyFootDust(deltaSeconds);
        UpdateEnemyAttackEffects();

        const enemy& e = *m_enemies.front();
        const float yaw = e.getSRT().rot.y;
        const Vector3 forward(-std::sinf(yaw), 0.0f, -std::cosf(yaw));

        // 突進。走っている間は後脚から土煙を後ろへ蹴り上げ、通った跡に煙の帯を残す
        // 滑って止まる間は前脚が地面を削り、前と横へ土を押し出す
        const bool running = e.isChargeRunning();
        const bool skidding = e.isChargeSkidding();
        if (running || skidding)
        {
            m_enemyChargeDustTimer -= deltaSeconds;
            if (m_enemyChargeDustTimer <= 0.0f)
            {
                m_enemyChargeDustTimer += running ? ENEMY_CHARGE_DUST_INTERVAL : ENEMY_SKID_DUST_INTERVAL;
                const int first = running ? 2 : 0;   // 走る間は後脚、滑る間は前脚
                for (int i = first; i < first + 2; ++i)
                {
                    Vector3 foot{};
                    if (!GetEnemyBoneWorld(ENEMY_FOOT_BONES[i], foot))
                        continue;
                    foot.y = ARENA_FLOOR_TOP_Y;
                    if (running)
                        m_enemyMotionFx.SpawnDust(foot, -forward * 35.0f, 1, 14.0f, 9.0f, 0.9f, 0.30f);
                    else
                        m_enemyMotionFx.SpawnDust(foot, forward * 30.0f, 2, 22.0f, 8.0f, 0.8f, 0.34f);
                }
            }
        }
        else
        {
            m_enemyChargeDustTimer = 0.0f;
        }

        // 咆哮の衝撃波。口元から一定の間隔で輪を出し続ける
        if (m_enemyRoarFxSeconds > 0.0f)
        {
            m_enemyRoarFxSeconds -= deltaSeconds;
            m_enemyRoarRingTimer -= deltaSeconds;
            if (m_enemyRoarRingTimer <= 0.0f && m_enemyMouthValid)
            {
                m_enemyRoarRingTimer += ENEMY_ROAR_RING_INTERVAL;
                m_enemyMotionFx.SpawnRoarRing(m_enemyMouthPosition, ENEMY_ROAR_RING_RADIUS, 0.55f, 0.30f);
                // 画面の上でも、口から衝撃波の輪を広げて背景を押し出す
                m_roarDistortion.SpawnWave();
            }
        }
    }

    m_enemyMotionFx.Update(deltaSeconds);
    m_roarDistortion.Update(deltaSeconds);
    m_enemyTailTrail.Update(deltaSeconds);
    m_enemyHeadTrail.Update(deltaSeconds);
}

//----------------------------------------------------------------------------
//! 敵の足が地面を踏んだ瞬間と、突進で走る・滑る間に土煙を出す
//----------------------------------------------------------------------------
void GameScene::UpdateEnemyFootDust(float deltaSeconds)
{
    // 落ちてくる間は足が地面から遠く、高さの記録が意味を持たないので見ない
    // 着地した後で記録し直す(UpdateEnemyIntro で着地の瞬間に記録を消している)
    if (m_enemyIntroActive && m_enemyIntroTime < m_enemyProfile->introFallSeconds)
        return;
    if (deltaSeconds <= 0.0f)
        return;
    const enemy& e = *m_enemies.front();
    const float yaw = e.getSRT().rot.y;
    const Vector3 forward(-std::sinf(yaw), 0.0f, -std::cosf(yaw));
    for (int i = 0; i < 4; ++i)
    {
        EnemyFootTracker& foot = m_enemyFeet[i];
        foot.bone = m_enemyProfile->BoneName(ENEMY_FOOT_BONES[i]);
        Vector3 position{};
        if (!GetEnemyBoneWorld(foot.bone, position))
            continue;
        const float height = position.y - ARENA_FLOOR_TOP_Y;
        if (!foot.valid)
        {
            foot.previousHeight = height;
            foot.liftedHeight = height;
            foot.valid = true;
            continue;
        }
        foot.liftedHeight = std::max(foot.liftedHeight, height);
        const float descent = (foot.previousHeight - height) / deltaSeconds;
        if (descent > 0.0f)
            foot.descentSpeed = std::max(foot.descentSpeed * 0.8f, descent);

        if (foot.liftedHeight >= ENEMY_FOOT_CONTACT_HEIGHT + ENEMY_FOOT_LIFT_MIN &&
            foot.previousHeight > ENEMY_FOOT_CONTACT_HEIGHT && height <= ENEMY_FOOT_CONTACT_HEIGHT)
        {
            // 強く踏み下ろしたほど、多く・速く散らす。歩きは控えめ、突進や叩き付けは大きく
            const float strength = std::clamp(foot.descentSpeed / 60.0f, 0.0f, 1.0f);
            Vector3 ground = position;
            ground.y = ARENA_FLOOR_TOP_Y;
            // 前脚の足踏み(突進の構え)は土を後ろへ蹴る
            const bool pawing = i < 2 && e.getMotionState() == enemy::MotionState::Windup &&
                e.getAttackKind() == Combat::EnemyAttackKind::Charge;
            const Vector3 push = pawing ? -forward * 25.0f : Vector3(0.0f, 0.0f, 0.0f);
            m_enemyMotionFx.SpawnDust(ground, push,
                3 + static_cast<int>(5.0f * strength),
                8.0f + 18.0f * strength,
                6.0f + 4.0f * strength,
                0.8f + 0.4f * strength,
                0.22f + 0.14f * strength);
            foot.liftedHeight = height;
            foot.descentSpeed = 0.0f;
        }
        foot.previousHeight = height;
    }
}

//----------------------------------------------------------------------------
//! 攻撃の通り道 (尾・爪・あご) と、叩き付けが地面を打った瞬間の土煙を出す
//----------------------------------------------------------------------------
void GameScene::UpdateEnemyAttackEffects()
{
    const enemy& e = *m_enemies.front();
    const enemy::MotionState state = e.getMotionState();
    const Combat::EnemyAttackKind kind = e.getAttackKind();
    const float stateTime = e.getStateTime();
    const bool active = state == enemy::MotionState::Active;

    // 突進の溜め: 体重を後ろへ揺すり戻すたびに、後ろ足で土を後ろへ蹴り上げる(左右交互)
    // 構え(胸の上下)と同じ拍子(EnemyChargeRockPhase)で出すので、揺すりと土煙がずれない
    if (state == enemy::MotionState::Windup && kind == Combat::EnemyAttackKind::Charge)
    {
        const float windupSeconds = Combat::EnemyAttackOf(kind).frames.anticipationSeconds;
        const int kick = static_cast<int>(
            Combat::EnemyChargeRockPhase(stateTime, windupSeconds) / (2.0f * PI) + 0.25f);
        if (kick != m_enemyChargeKickCount && stateTime > 0.15f)
        {
            m_enemyChargeKickCount = kick;
            const EnemyBone hindFoot = (kick % 2 == 0) ? EnemyBone::BackFootL : EnemyBone::BackFootR;
            Vector3 foot{};
            if (GetEnemyBoneWorld(hindFoot, foot))
            {
                const float yaw = e.getSRT().rot.y;
                const Vector3 forward(-std::sinf(yaw), 0.0f, -std::cosf(yaw));
                foot.y = ARENA_FLOOR_TOP_Y;
                const float strength = std::clamp(stateTime / windupSeconds, 0.3f, 1.0f);
                m_enemyMotionFx.SpawnDust(foot, -forward * (30.0f + 30.0f * strength),
                    4 + static_cast<int>(5.0f * strength), 10.0f + 10.0f * strength,
                    6.0f + 3.0f * strength, 0.8f, 0.25f + 0.12f * strength);
            }
        }
    }
    else
    {
        m_enemyChargeKickCount = -1;
    }

    // 攻撃の通り道。判定が出ている間だけ描く(剣の軌跡と同じく「危ない時間」がそのまま見える)
    if (active && kind == Combat::EnemyAttackKind::TailSpin && e.isTailSpinning())
    {
        Vector3 root{}, tip{};
        if (GetEnemyStrikeSegment(EnemyStrikePart::Tail, root, tip))
            m_enemyTailTrail.Push(root, tip);
    }
    // 叩き付け・噛みつき・薙ぎ払い。Cethiel のドラゴンは、どれも同じクリップ(頭を振り下ろす動き)を
    // 速さと構えを変えて使っていて、当てているのは頭なので、首の先から口先までを通り道として描く
    // (前脚は振り下ろしの間むしろ上がっている。ログで確認)
    // 攻撃ごとに専用のクリップがあるモデル(Wyvern)は、そのクリップで当てる部位(爪・頭・尾)を描く
    // 叩き付けの2連で、右の判定が消えてから左の判定が出るまでの間は当たらないため描かない
    const bool comboPausing = kind == Combat::EnemyAttackKind::Slam && e.isSlamCombo() &&
        Combat::EnemySlamComboPhaseAt(stateTime).pausing;
    if (active && Combat::EnemyAttackUsesAttackClip(kind) && !comboPausing)
    {
        const EnemyAttackClipBinding* binding = EnemyAttackBindingFor(kind);
        const EnemyStrikePart part = GetEnemyAttackStrikePart(binding);
        Vector3 root{}, tip{};
        if (GetEnemyStrikeSegment(part, root, tip))
        {
            if (part == EnemyStrikePart::Tail)
                m_enemyTailTrail.Push(root, tip);
            else
                m_enemyHeadTrail.Push(root, tip);
        }
    }

    // 叩き付けが地面を打った瞬間(判定が出る瞬間)。頭が打ちつけた地面から土煙と衝撃の輪を出す
    const float slamHitTime = Combat::EnemyFirstHitTimeOf(Combat::EnemyAttackKind::Slam);
    const bool sameActive = m_enemyFxPreviousState == enemy::MotionState::Active;
    const float previousTime = sameActive ? m_enemyFxPreviousStateTime : -1.0f;
    const auto crossesTime = [&](float time) { return previousTime < time && stateTime >= time; };
    // 叩き付けの2連では、左前脚が地面を打つ瞬間にも出す
    const bool slamComboSecondHit = e.isSlamCombo() &&
        crossesTime(Combat::EnemySlamComboSecondStartSeconds() + slamHitTime);
    if (active && kind == Combat::EnemyAttackKind::Slam &&
        (crossesTime(slamHitTime) || slamComboSecondHit))
    {
        Vector3 center = m_enemyMouthValid ? m_enemyMouthPosition : e.getSRT().pos;
        // 頭以外(Wyvern は左右の前脚の爪)で打つクリップなら、その先端の真下から出す
        const EnemyAttackClipBinding* binding = EnemyAttackBindingFor(kind);
        const EnemyStrikePart part = GetEnemyAttackStrikePart(binding);
        if (part != EnemyStrikePart::Head)
        {
            Vector3 root{}, tip{};
            if (GetEnemyStrikeSegment(part, root, tip))
                center = tip;
        }
        center.y = ARENA_FLOOR_TOP_Y;
        m_enemyMotionFx.SpawnGroundRing(center, 48.0f, 0.45f, 0.50f);
        m_enemyMotionFx.SpawnDust(center, Vector3(0.0f, 0.0f, 0.0f), 18, 48.0f, 11.0f, 1.2f, 0.42f);
    }

    m_enemyFxPreviousState = state;
    m_enemyFxPreviousStateTime = stateTime;
}

//----------------------------------------------------------------------------
//! 構えから、骨の名前ごとに重ねる回転を作る
//----------------------------------------------------------------------------
std::unordered_map<std::string, Matrix4x4> GameScene::BuildEnemyTellRotations(
    const Combat::EnemyTellPose& tell) const
{
    if (!m_enemyAnimationMesh)
        return {};
    constexpr float EPSILON = 0.0005f;
    if (std::abs(tell.neckPitch) < EPSILON && std::abs(tell.neckYaw) < EPSILON &&
        std::abs(tell.jawOpen) < EPSILON && std::abs(tell.tailYaw) < EPSILON &&
        std::abs(tell.tailWhip) < EPSILON && std::abs(tell.frontLegLift) < EPSILON &&
        std::abs(tell.tailLift) < EPSILON && std::abs(tell.chestHeave) < EPSILON &&
        std::abs(tell.chestYaw) < EPSILON)
    {
        return {};
    }

    // 回す軸は骨のローカル軸を決め打ちせず、今の姿勢から求める
    // (最初はBlenderの慣習どおり「長さ方向が+Y、上下の曲げはX軸」と決め打ちしたが、
    //  このドラゴンでは首が上下ではなく前後へ動いた。実測で分かったので計算で求める方式にした)
    //
    // ドラゴンは描画時にX軸へ+90度起こすので、モデル空間の-Zがワールドの上になる
    //   持ち上げる軸 = (骨の向き × 上)   … この軸で正の回転をすると骨の先が上を向く
    //   左右へ振る軸 = 上
    // 求めた軸は骨自身のローカル空間へ直してから渡す
    // モデル空間の軸(実測): 上 = -Z(足のZは+0.31、頭のZは-0.18)、前 = -Y、左右 = X
    // 上下の曲げは「体の左右の軸(X)」まわりで行う
    // 骨の向きと上の外積で軸を作ると、首はほぼ真上を向いているため外積がほぼ0になり、軸が定まらず首が前後へ流れる
    const Vector3 upModel(0.0f, 0.0f, -1.0f);
    const Vector3 lateralModel(1.0f, 0.0f, 0.0f);
    const auto& boneGlobals = m_enemyAnimationMesh->GetDebugBoneMatrices();
    // モデル空間の軸を、その骨のローカル空間へ直す
    const auto toBoneLocal = [&](const char* boneName, const Vector3& modelAxis, Vector3& out)
    {
        const auto found = boneGlobals.find(boneName);
        if (found == boneGlobals.end())
            return false;
        Matrix4x4 rotation = found->second;
        rotation._41 = rotation._42 = rotation._43 = 0.0f;
        out = Vector3::TransformNormal(modelAxis, rotation.Invert());
        if (out.LengthSquared() < 0.000001f)
            return false;
        out.Normalize();
        return true;
    };

    std::unordered_map<std::string, Matrix4x4> offsets;
    // 首は立っている(頭は根元より0.32高い)ので、左右へ振るには「上まわり」ではなく
    // 「前後の軸まわり」に倒す。水平に伸びる尾は「上まわり」で横へ振れる
    const Vector3 forwardModel(0.0f, -1.0f, 0.0f);
    // boneName に、bend(前後へ倒す。正で後ろへ振りかぶる)とswing(左右へ振る)を足す
    const auto add = [&](EnemyBone role, float bend, float swing, const Vector3& swingAxis)
    {
        if (std::abs(bend) < EPSILON && std::abs(swing) < EPSILON)
            return;
        if (!m_enemyProfile->HasBone(role))
            return;
        const char* boneName = m_enemyProfile->BoneName(role);
        Matrix4x4 rotation = Matrix4x4::Identity;
        Vector3 axisLocal{};
        if (std::abs(bend) >= EPSILON && toBoneLocal(boneName, lateralModel, axisLocal))
            rotation = rotation * Matrix4x4::CreateFromAxisAngle(axisLocal, bend);
        if (std::abs(swing) >= EPSILON && toBoneLocal(boneName, swingAxis, axisLocal))
            rotation = rotation * Matrix4x4::CreateFromAxisAngle(axisLocal, swing);
        offsets[boneName] = rotation;
    };
    // 首を左右へ振る軸は、首の伸びている向きから求める
    // Cethiel の首はほぼ真上を向いているので「前後の軸」まわりで倒せば横へ振れるが、
    // Wyvern の首はほぼ水平に前へ伸びているので、同じ軸で回すと首がねじれるだけで横を向かない
    // 「首の向き × 左右の軸」は、どちらの首でも首を横へ振る軸になる(真上の首なら前後の軸と同じ)
    // 向きは、正の回転で頭がモデルの +X へ振れるようにそろえる(尾の左右と同じ向き)
    Vector3 neckSwingAxis = forwardModel;
    {
        Vector3 neckRoot{};
        Vector3 neckTip{};
        if (m_enemyProfile->HasBone(EnemyBone::Neck1) && m_enemyProfile->HasBone(EnemyBone::Neck3) &&
            m_enemyAnimationMesh->GetBoneModelPosition(m_enemyProfile->Bone(EnemyBone::Neck1), neckRoot) &&
            m_enemyAnimationMesh->GetBoneModelPosition(m_enemyProfile->Bone(EnemyBone::Neck3), neckTip))
        {
            Vector3 neckDir = neckTip - neckRoot;
            if (neckDir.LengthSquared() > 0.000001f)
            {
                neckDir.Normalize();
                Vector3 axis = neckDir.Cross(lateralModel);
                if (axis.LengthSquared() > 0.0001f)
                {
                    axis.Normalize();
                    if (axis.Cross(neckDir).Dot(lateralModel) < 0.0f)
                        axis = -axis;
                    neckSwingAxis = axis;
                }
            }
        }
    }
    // 首は3本へ分けて曲げる。1本だけ曲げると、そこだけ折れたように見える
    add(EnemyBone::Neck1, tell.neckPitch * 0.40f, tell.neckYaw * 0.40f, neckSwingAxis);
    add(EnemyBone::Neck2, tell.neckPitch * 0.35f, tell.neckYaw * 0.35f, neckSwingAxis);
    add(EnemyBone::Neck3, tell.neckPitch * 0.25f, tell.neckYaw * 0.25f, neckSwingAxis);
    // あごは下へ開く
    add(EnemyBone::JawLower, -tell.jawOpen, 0.0f, upModel);
    // 尾は水平に伸びているので、上まわりで横へ振る
    // tailYawは根元から先まで同じ割合で曲げ(尾全体が弓なりになる)、
    // tailWhipは先へ行くほど強く掛ける(根元1割・中3割・先6割)
    // 1本の棒のように曲げると体と一緒に回っているようにしか見えないので、
    // 先ほど大きく遅れて・大きく追い越す形にして「振り回している」ことを見せる
    // tailLift は尾を持ち上げる。後ろへ伸びる尾は、左右の軸まわりの正の回転で先が下がるので符号を反転する
    // 根元で多く持ち上げ(5割)、先へ行くほど少なく足す(先だけ反り返らないように)
    add(EnemyBone::Tail1, -tell.tailLift * 0.50f, tell.tailYaw * 0.40f + tell.tailWhip * 0.10f, upModel);
    add(EnemyBone::Tail2, -tell.tailLift * 0.30f, tell.tailYaw * 0.35f + tell.tailWhip * 0.30f, upModel);
    add(EnemyBone::Tail3, -tell.tailLift * 0.20f, tell.tailYaw * 0.25f + tell.tailWhip * 0.60f, upModel);
    // 前脚は前へ振り上げる(叩き付けの溜めで浮かせる)
    add(EnemyBone::FrontUpperL, tell.frontLegLift, 0.0f, upModel);
    add(EnemyBone::FrontUpperR, tell.frontLegLift, 0.0f, upModel);
    // 息づかいで胸を持ち上げる。腰寄りの背骨を左右の軸まわりに回すと、そこから前(胸・肩・首・頭)が上下する
    // 前に伸びる背骨は、左右の軸まわりの正の回転で先が上がる。前足は UpdateEnemyAnimation でIKにより地面へ戻す
    add(EnemyBone::BreathSpine, tell.chestHeave, 0.0f, upModel);
    // 背骨のしなり。胸から前を上まわりにひねる。前へ伸びる背骨は、上まわりの正の回転で先がモデルの -X へ振れるので、
    // 首・尾と同じ「正で +X」にそろえるため符号を反転する
    add(EnemyBone::ChestTwist, 0.0f, -tell.chestYaw, upModel);
    return offsets;
}

//----------------------------------------------------------------------------
//! 動かない・攻撃しない・倒れない練習台の敵をプレイヤーの正面へ置く
//----------------------------------------------------------------------------
void GameScene::PlaceTrainingDummy()
{
    if (!m_player)
        return;
    // プレイヤーの正面、少し離れた位置に置き、プレイヤーの方を向かせる
    // 正面は(-sin, -cos)。敵の向きをプレイヤーの向き+PIにすると、敵の正面がプレイヤーを向く
    constexpr float DUMMY_DISTANCE = 70.0f;
    const SRT playerSrt = m_player->getSRT();
    const Vector3 forward(-std::sinf(playerSrt.rot.y), 0.0f, -std::cosf(playerSrt.rot.y));
    const Vector3 dummyPosition = playerSrt.pos + forward * DUMMY_DISTANCE;
    if (m_enemies.empty())
    {
        m_enemies.push_back(createEnemyObject(
            this, m_player.get(), dummyPosition, playerSrt.rot.y + PI, m_enemyModelScale));
    }
    else
    {
        // 戦闘の相手は先頭の敵なので、先頭の敵を練習台にして目の前へ移す
        SRT enemySrt = m_enemies.front()->getSRT();
        enemySrt.pos = dummyPosition;
        enemySrt.rot = Vector3(0.0f, playerSrt.rot.y + PI, 0.0f);
        m_enemies.front()->setSRT(enemySrt);
        m_enemies.front()->setVel(Vector3(0.0f, 0.0f, 0.0f));
    }
    m_enemies.front()->resetEncounter();
    m_enemies.front()->setPassive(true);
    m_combat.CancelEnemyAttack();
    m_combat.SetEnemyDebugInvincible(true);
    m_combat.SetEnemyHpForDebug(m_combat.GetEnemyMaxHp());
    // 敵がいない状態から置いた場合、弱り具合も体力に合わせて戻す
    m_enemies.front()->setHealthRatio(1.0f);
}

//----------------------------------------------------------------------------
//! デバッグ画面に敵の配置と状態を調整するタブを表示する
//----------------------------------------------------------------------------
void GameScene::DebugEnemies()
{
    static int selected_model = 0;

    if (!ImGui::BeginTabItem("敵"))
        return;


    if (ImGui::Button("敵を追加"))
    {
        Vector3 enemyPos = m_player->getSRT().pos + Vector3(120.0f, 0, 0);
        m_enemies.push_back(createEnemyObject(this, m_player.get(), enemyPos, 0.0f, m_enemyModelScale));
        selected_model = static_cast<int>(m_enemies.size()) - 1;
    }
    ImGui::SameLine();
    // 素振りでモーションを確かめるための近道。敵がいなくても攻撃・コンボ・ダッシュ攻撃は出せる
    // 起動時から敵なしにしたい場合は dev_settings.ini に no_enemy=1 を書く
    if (ImGui::Button("敵を全員消す(素振り)") && !m_enemies.empty())
    {
        m_enemies.clear();
        m_combat.ClearEnemyCollisionDebug();
        m_combat.CancelEnemyAttack();
        m_lockOnTarget = false;
        selected_model = 0;
    }

    if (m_enemies.empty())
    {
        ImGui::Text("敵がいません");
        ImGui::EndTabItem();
        return;
    }

    selected_model = std::clamp(selected_model, 0, static_cast<int>(m_enemies.size()) - 1);

    std::string preview_str = std::to_string(selected_model);
    if (preview_str.length() < 3) {
        preview_str.insert(0, 3 - preview_str.length(), '0');
    }
    std::string preview_name = "Enemy_" + preview_str;

    if (ImGui::BeginCombo("対象の敵", preview_name.c_str()))
    {
        for (int i = 0; i < static_cast<int>(m_enemies.size()); ++i)
        {
            const bool is_selected = (selected_model == i);

            std::string str = std::to_string(i);
            if (str.length() < 3) {
                str.insert(0, 3 - str.length(), '0');
            }

            std::string item_name = std::string("Enemy_") + str;
            if (ImGui::Selectable(item_name.c_str(), is_selected))
            {
                selected_model = i;
            }
            if (is_selected)
            {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }

    if (ImGui::Button("この敵を削除") && !m_enemies.empty())
    {
        m_enemies.erase(m_enemies.begin() + selected_model);
        m_combat.ClearEnemyCollisionDebug();
        m_combat.CancelEnemyAttack();
        if (m_enemies.empty()) {
            selected_model = 0;
        }
        else if (selected_model >= static_cast<int>(m_enemies.size())) {
            selected_model = static_cast<int>(m_enemies.size()) - 1;
        }
    }

    if (m_enemies.empty())
    {
        ImGui::Text("敵がいません");
        ImGui::EndTabItem();
        return;
    }

    selected_model = std::clamp(selected_model, 0, static_cast<int>(m_enemies.size()) - 1);

    auto& currentEnemy = m_enemies[selected_model];
    SRT srt = currentEnemy->getSRT();
    Vector3 enemyposition = srt.pos;
    float enemyrotationy = srt.rot.y;
    float enemyscale = srt.scale.x;

    bool isChanged = false;
    isChanged |= ImGui::SliderFloat3("位置", &enemyposition.x, -1000.0f, 1000.0f);
    isChanged |= ImGui::SliderFloat("Y軸の回転", &enemyrotationy, -PI, PI);
    isChanged |= ImGui::SliderFloat("大きさ", &enemyscale, 0.2f, 3.0f);

    if (isChanged)
    {
        srt.pos = enemyposition;
        srt.rot.y = enemyrotationy;
        srt.scale = Vector3(enemyscale, enemyscale, enemyscale);
        currentEnemy->setSRT(srt);
    }

    ImGui::EndTabItem();
}

//----------------------------------------------------------------------------
//! デバッグ画面にプレイヤーの位置・回転・拡大率を調整するタブを表示する
//----------------------------------------------------------------------------
void GameScene::DebugPlayerSRT()
{
    if (!ImGui::BeginTabItem("プレイヤー"))
        return;

    ImGui::SeparatorText("足の接地(フットロック)");
    ImGui::Checkbox("接地した足をその場へ固定する", &m_footLockEnabled);
    ImGui::Text("左足: %s (速さ %.0f)  /  右足: %s (速さ %.0f)",
        m_footLockLeft.locked ? "接地" : "離れている", m_footLockLeft.speed,
        m_footLockRight.locked ? "接地" : "離れている", m_footLockRight.speed);
    ImGui::SliderFloat("固定する速さの上限", &m_footLockSettings.lockSpeed, 1.0f, 30.0f, "%.0f");
    ImGui::SliderFloat("解除する速さ", &m_footLockSettings.unlockSpeed, 4.0f, 60.0f, "%.0f");
    ImGui::SliderFloat("解除する距離", &m_footLockSettings.unlockDistance, 4.0f, 60.0f, "%.0f");
    ImGui::SliderFloat("接地とみなす高さ", &m_footLockSettings.groundContactHeight, 0.5f, 12.0f, "%.1f");

    ImGui::SeparatorText("攻撃から前転へのつなぎ(慣性化)");
    DodgeInertia::Settings& dodgeInertia = m_playerAnimator.GetDodgeInertiaSettings();
    ImGui::Checkbox("胴体の回転の勢いを前転へ残す", &dodgeInertia.enabled);
    ImGui::SliderFloat("勢いが減る時間(秒)", &dodgeInertia.decaySeconds, 0.01f, 0.15f, "%.3f");
    ImGui::SliderFloat("骨1本で残す角度の上限(ラジアン)", &dodgeInertia.maxAngle, 0.0f, 0.6f, "%.2f");
    ImGui::Separator();

    SRT playercurrentsrt = m_player->getSRT();
    Vector3 scale = playercurrentsrt.scale;
    Vector3 rot = playercurrentsrt.rot;
    Vector3 position = playercurrentsrt.pos;

    bool isChanged = false;

    // スライダーが操作されて値が変わった場合、isChanged ぁEtrue になめE
    isChanged |= ImGui::SliderFloat3("回転", &rot.x, -PI, PI);
    isChanged |= ImGui::SliderFloat3("大きさ", &scale.x, 0.01f, 10.0f);
    isChanged |= ImGui::SliderFloat3("位置", &position.x, -1000.0f, 1000.0f);
    if (ImGui::Button("位置と姿勢を初期値へ戻す"))
    {
        position = Vector3(0.0f, 0.0f, 0.0f);
        rot = Vector3(0.0f, 0.0f, 0.0f);
        scale = Vector3(1.0f, 1.0f, 1.0f);
        isChanged = true;
    }

    if (isChanged)
    {
        playercurrentsrt.pos = position;
        playercurrentsrt.rot = rot;
        playercurrentsrt.scale = scale;

        m_player->setSRT(playercurrentsrt);
    }

    ImGui::EndTabItem();
}

//----------------------------------------------------------------------------
//! カメラが闘技場の壁や敵の体の向こうへ入らないよう、カメラの距離の上限を決める
//----------------------------------------------------------------------------
void GameScene::UpdateArenaCameraCollision()
{
    if (!m_player)
        return;

    // 闘技場は正多角形なので、少し内側へ縮めた円で16枚の壁を近似する
    // プレイヤーは壁まで近づけるが、カメラには少し内側の余白を残す
    // 壁際ではプレイヤーがこの円の外へ出るので、円をプレイヤーより少し外まで広げる
    // プレイヤーが円の外にいる場合を別扱いすると、カメラの腕が壁と平行に近い向きを通る間だけ腕の直線が円に当たらず、距離の制限が外れる
    // ロックオンでカメラが回るときにその向きを通るため、0.1〜0.2秒だけカメラが壁の中へ入る
    constexpr float CAMERA_ROOM_BEYOND_PLAYER = 6.0f;
    const Vector3 playerPosition = m_player->getSRT().pos;
    const float playerRadius = std::sqrt(
        playerPosition.x * playerPosition.x + playerPosition.z * playerPosition.z);
    const float cameraSafeRadius = std::max(
        CAMERA_WALL_SAFE_RADIUS, playerRadius + CAMERA_ROOM_BEYOND_PLAYER);
    const float yaw = m_camera.GetYaw();
    const float cosPitch = std::cos(m_camera.GetPitch());
    const Vector3 boomDirection(
        std::sinf(yaw),
        0.0f,
        -std::cosf(yaw));
    // 通常時とロックオン中で取りたい距離が違う(ロックオンは最大112)ので、カメラが今取りたい距離を使う
    const float desiredDistance = m_camera.GetDesiredDistance();
    const float desiredHorizontalDistance = desiredDistance * cosPitch;

    // |playerXZ + boomDirectionXZ * distance| <= safeRadiusを解く
    // これにより別の衝突システムを追加せず、カメラの軌道と安全円の
    // 交点からカメラの許容距離を求められる
    const float dot = playerPosition.x * boomDirection.x +
        playerPosition.z * boomDirection.z;
    const float constant = playerPosition.x * playerPosition.x +
        playerPosition.z * playerPosition.z -
        cameraSafeRadius * cameraSafeRadius;
    // プレイヤーは必ず円の内側にいる(constant < 0)ので、腕の直線は必ず円と交わり、
    // プレイヤーより後ろ側の交点は1つに決まる。向きが変わっても値は滑らかに変わる
    const float farIntersection = -dot + std::sqrt(dot * dot - constant);
    const float allowedHorizontalDistance = std::min(desiredHorizontalDistance, farIntersection);

    float safeDistance = allowedHorizontalDistance / std::max(cosPitch, 0.001f);

    // 敵の体がカメラとプレイヤーの間へ入る場合も引き寄せる
    // 引き寄せないと、大型の敵に密着したときにプレイヤーが竜の体でほぼ隠れ、予兆どころか自分の位置すら分からなくなる
    safeDistance = std::min(safeDistance, CalcEnemyOccludedCameraDistance(desiredDistance));

    if (safeDistance < desiredDistance - 0.01f)
        m_camera.SetCollisionDistance(std::max(3.0f, safeDistance));
    else
        m_camera.SetCollisionDistance(-1.0f);
}

//----------------------------------------------------------------------------
//! 描画されている敵の足元の高さと見た目の高さ (ワールドの長さ) を求める
//----------------------------------------------------------------------------
void GameScene::GetEnemyVisualVerticalExtent(float& bottomY, float& height) const
{
    bottomY = 0.0f;
    height = 40.0f;
    if (m_enemies.empty() || !m_enemies.front())
        return;
    const Matrix4x4 world = m_enemies.front()->getRenderSRT().GetMatrix();
    float minY = std::numeric_limits<float>::max();
    float maxY = std::numeric_limits<float>::lowest();
    for (int corner = 0; corner < 8; ++corner)
    {
        const Vector3 local(
            (corner & 1) ? m_localEnemyMeshBounds.max.x : m_localEnemyMeshBounds.min.x,
            (corner & 2) ? m_localEnemyMeshBounds.max.y : m_localEnemyMeshBounds.min.y,
            (corner & 4) ? m_localEnemyMeshBounds.max.z : m_localEnemyMeshBounds.min.z);
        const float y = Vector3::Transform(local, world).y;
        minY = std::min(minY, y);
        maxY = std::max(maxY, y);
    }
    bottomY = minY;
    height = std::max(maxY - minY, 1.0f);
}

//----------------------------------------------------------------------------
//! 敵の体がカメラとプレイヤーの間に入る場合の、許容できるカメラの距離を返す
//----------------------------------------------------------------------------
float GameScene::CalcEnemyOccludedCameraDistance(float desiredDistance) const
{
    if (m_enemies.empty() || !m_enemies.front())
        return desiredDistance;

    // 実際に使われているカメラ位置と注視点から、今のブームの向きを求める
    // ロックオン時は注視点がプレイヤーと敵の中間寄りになるため、
    // 理想的なブームを再計算すると実際の構図とずれてしまう
    const Vector3 lookat = m_camera.GetLookat();
    Vector3 boom = m_camera.GetPosition() - lookat;
    const float boomLength = boom.Length();
    if (boomLength < 0.001f)
        return desiredDistance;
    boom /= boomLength;

    // 敵を球で近似する。実頂点から作った境界球を使うので、
    // モデルを差し替えても大きさが自動で追従する
    const SRT enemySrt = m_enemies.front()->getRenderSRT();
    float enemyBottomY = 0.0f;
    float enemyHeight = 40.0f;
    GetEnemyVisualVerticalExtent(enemyBottomY, enemyHeight);
    Vector3 enemyCenter = m_enemies.front()->getSRT().pos;
    enemyCenter.y = enemyBottomY + enemyHeight * 0.45f;
    // 境界球そのものだと尻尾や翼まで含んで大きすぎ、少し離れただけで
    // カメラが寄ってしまう。胴体の太さに近い範囲へ絞る
    const float enemyRadius = std::max(
        (m_localEnemyMeshBounds.max.x - m_localEnemyMeshBounds.min.x) *
        std::abs(enemySrt.scale.x) * 0.40f,
        1.0f);

    // 注視点から後方(カメラ側)へ伸ばした線分と、敵の球との交差を解く
    const Vector3 toCenter = enemyCenter - lookat;
    const float projection = toCenter.Dot(boom);
    const float centerDistanceSq = toCenter.LengthSquared();
    const float perpendicularSq =
        centerDistanceSq - projection * projection;
    const float radiusSq = enemyRadius * enemyRadius;
    if (perpendicularSq > radiusSq)
        return desiredDistance; // ブームの軸から離れており、視界を塞がない

    const float halfChord = std::sqrt(std::max(radiusSq - perpendicularSq, 0.0f));
    const float entry = projection - halfChord;
    if (entry <= 0.0f || entry >= desiredDistance)
    {
        // 注視点が既に敵の内側にある場合や、敵がカメラより後ろにいる場合は
        // 引き寄せても改善しないため、通常の距離のままにする
        return desiredDistance;
    }

    // 敵の手前へ少し余白を取って収める
    constexpr float MARGIN = 6.0f;
    return std::max(entry - MARGIN, 12.0f);
}

//----------------------------------------------------------------------------
//! 影を作る平行光源のビュー射影行列を、キャラクターを囲む範囲で作る
//----------------------------------------------------------------------------
Matrix4x4 GameScene::BuildLightViewProjection(float* outOrthoSize) const
{
    // 平行光源なので、ライトの位置そのものには意味が無く「向き」と
    // 「影を掛ける範囲」だけが効く。闘技場全体を覆う正射影を作る
    LIGHT light = Renderer::GetLight();
    Vector3 direction(light.Direction.x, light.Direction.y, light.Direction.z);
    if (direction.LengthSquared() < 0.0001f)
        direction = Vector3(0.5f, -1.0f, 0.8f);
    direction.Normalize();

    // 影を掛けたい範囲の中心。戦闘はプレイヤー周辺で起きるので、
    // 闘技場全体ではなくプレイヤーを中心にすることで、
    // 限られた解像度を必要な場所へ集中させ、影の輪郭を細かく保つ
    Vector3 center(0.0f, 0.0f, 0.0f);
    // 影を掛ける範囲。広げるほど影が粗くなるので、
    // プレイヤーと敵が収まる程度に絞る
    float orthoSize = 260.0f;
    // 登場カットシーンの間はカメラがドラゴンを映しており、プレイヤーは画面外にいる
    // プレイヤー中心のままだと、着地地点(z=-120付近)のドラゴンが範囲の縁へ来て
    // 影が切れる。さらに落下中は高い位置にいるため、平行光源の向きの分だけ
    // 影の落ちる位置が本体から大きく離れ、範囲外へ出てしまう
    // カットシーン中はドラゴンを中心にし、範囲も広げて影を収める
    if (m_enemyIntroActive && !m_enemies.empty() && m_enemies.front())
    {
        const Vector3 enemyPos = m_enemies.front()->getSRT().pos;
        center = Vector3(enemyPos.x, 0.0f, enemyPos.z);
        orthoSize = 460.0f;
    }
    else if (m_player)
    {
        const Vector3 playerPos = m_player->getSRT().pos;
        center = Vector3(playerPos.x, 0.0f, playerPos.z);
    }

    // 光の来る方向へ十分離れた位置から中心を見る
    constexpr float LIGHT_DISTANCE = 400.0f;
    const Vector3 eye = center - direction * LIGHT_DISTANCE;

    // 見上げ・見下ろしが真上に近いと上方向ベクトルが縮退するため、
    // 光の向きとほぼ平行でない軸を上方向に選ぶ
    Vector3 up(0.0f, 1.0f, 0.0f);
    if (std::abs(direction.y) > 0.95f)
        up = Vector3(0.0f, 0.0f, 1.0f);

    const Matrix4x4 view = Matrix4x4::CreateLookAt(eye, center, up);

    const Matrix4x4 projection = Matrix4x4::CreateOrthographic(
        orthoSize, orthoSize, 1.0f, LIGHT_DISTANCE * 2.0f);

    if (outOrthoSize)
        *outOrthoSize = orthoSize;
    return view * projection;
}

//----------------------------------------------------------------------------
//! 平行光源から見た深度を書き込み、キャラクターの形をした影を作る
//----------------------------------------------------------------------------
void GameScene::RenderShadowMap()
{
    if (!m_shadowEnabled)
    {
        Renderer::SetLightViewProjection(Matrix4x4::Identity, false);
        return;
    }

    float orthoSize = 0.0f;
    const Matrix4x4 lightViewProjection = BuildLightViewProjection(&orthoSize);
    // キャラクターが自分の影を調べる位置を、法線の向きへ1テクセル分ずらす
    // 範囲を広げる登場演出ではテクセルも大きくなるので、範囲に合わせて変える
    constexpr float SHADOW_NORMAL_OFFSET_TEXELS = 1.0f;
    const float normalOffset =
        orthoSize / static_cast<float>(Renderer::SHADOW_MAP_SIZE) * SHADOW_NORMAL_OFFSET_TEXELS;
    Renderer::SetLightViewProjection(lightViewProjection, true, normalOffset);

    Renderer::BeginShadowPass();

    // 体と、手に持たせた剣を影の深度へ描く
    // CAnimationMesh::Draw() は剣を本描画用のシェーダー(カメラの行列で変換する)で描くため、
    // 影パスで使うと剣だけライトの視点で描かれず、剣の影が出なかった。剣も影用のシェーダーで描く
    auto drawCharacterDepth = [this](CAnimationMesh& mesh, const Matrix4x4& world, BoneCombMatrix& bones)
    {
        Matrix4x4 bodyWorld = world;
        Renderer::SetWorldMatrix(&bodyWorld);
        m_shadowDepthSkinShader.SetGPU();
        bones.Update();
        bones.SetGPU();
        mesh.DrawSkinnedBody();

        Matrix4x4 swordWorld{};
        if (mesh.GetAttachedSwordWorldMatrix(swordWorld))
        {
            Renderer::SetWorldMatrix(&swordWorld);
            m_shadowDepthShader.SetGPU();
            mesh.DrawAttachedSwordGeometry();
        }
    };

    // 影を落とす対象だけを描く。地面や壁は影の受け手であって落とし手ではないので
    // ここでは描かない(自分自身の影で暗くなるのを避ける)
    if (m_playerAnimationMesh && m_player)
        drawCharacterDepth(*m_playerAnimationMesh, m_player->getRenderSRT().GetMatrix(), m_playerBoneComb);

    if (m_enemyAnimationMesh)
    {
        for (const auto& e : m_enemies)
        {
            if (!e) continue;
            drawCharacterDepth(*m_enemyAnimationMesh, e->getRenderSRT().GetMatrix(), m_enemyBoneComb);
        }
    }

    Renderer::EndShadowPass();
}

//----------------------------------------------------------------------------
//! キャラクターの動きを速度バッファへ描き、今の画面へモーションブラーを掛ける
//----------------------------------------------------------------------------
void GameScene::RenderCharacterMotionBlur()
{
    // タイムラインエディターは姿勢を飛ばして確認する画面なので、ブラーを掛けない
    if (!m_motionBlurEnabled || m_timelineEditor.IsOpen())
    {
        m_motionBlur.ResetHistory();
        return;
    }

    // 前のフレームの記録を区別する番号。描くものごとに固定する
    constexpr int PLAYER_TRACK = 0;
    constexpr int PLAYER_SWORD_TRACK = 1;
    constexpr int FIRST_ENEMY_TRACK = 2;
    // 剣のブラーの上限(ピクセル)。刃は細いので、体と同じ上限まで伸ばすと薄まって振りの途中で消えて見えた
    // (弱攻撃を連続で撮影して確認)
    constexpr float SWORD_MAX_BLUR_PIXELS = 10.0f;

    m_motionBlur.BeginVelocityPass(
        m_camera.GetViewMatrix(), m_camera.GetProjMatrix(), m_camera.GetFollowAnchor());

    if (m_player && m_playerAnimationMesh)
    {
        SRT srt = m_player->getRenderSRT();
        m_motionBlur.DrawSkinned(PLAYER_TRACK, srt.GetMatrix(), m_playerBoneComb, false,
            [this] { m_playerAnimationMesh->DrawSkinnedBody(); });

        // 剣は本体とは別のメッシュで、骨を使わずにワールド行列だけで動く
        Matrix4x4 swordWorld{};
        if (m_playerAnimationMesh->GetAttachedSwordWorldMatrix(swordWorld))
        {
            m_motionBlur.DrawRigid(PLAYER_SWORD_TRACK, swordWorld, SWORD_MAX_BLUR_PIXELS,
                [this] { m_playerAnimationMesh->DrawAttachedSwordGeometry(); });
        }
    }

    if (m_enemyAnimationMesh)
    {
        int track = FIRST_ENEMY_TRACK;
        for (const auto& e : m_enemies)
        {
            if (!e)
                continue;
            SRT srt = e->getRenderSRT();
            // 本描画で翼の膜の両面を描いているため、速度も両面に書き込む
            m_motionBlur.DrawSkinned(track++, srt.GetMatrix(), m_enemyBoneComb, true,
                [this] { m_enemyAnimationMesh->DrawSkinnedBody(); });
        }
    }

    m_motionBlur.Apply();
}

//----------------------------------------------------------------------------
//! 攻撃中のカメラの寄りと、大型の敵に密着したときの引きを、基準の距離へ反映する
//----------------------------------------------------------------------------
void GameScene::UpdateCombatCameraDistance(float deltaSeconds)
{
    // 攻撃中はカメラをわずかに寄せる
    // 大きく寄せると攻撃のたびにカメラが前後し、足元や敵の予兆が画面から切れるため、迫力の手掛かりとしてごく少しだけ寄せる
    constexpr float ATTACK_DISTANCE_RATE = 0.90f;   // 通常時に対する攻撃中の距離比
    constexpr float APPROACH_SPEED = 3.0f;          // 寄る速さ
    constexpr float RETURN_SPEED = 2.0f;            // 戻る速さ(戻りは緩やかにする)
    // 注視点(m_targetHeight)は動かさない
    // 一度は「キャラクターが画面下寄りになるので注視点も下げる」を試したが、
    // 実機で確認すると地面寄りを見る構図になり、近づいた敵に視界を塞がれて
    // かえって見づらくなったため取りやめた。距離だけを変える
    const bool attacking = m_combat.IsPlayerAttacking();
    const float targetDistance = attacking
        ? m_cameraBaseDistance * ATTACK_DISTANCE_RATE
        : m_cameraBaseDistance;
    const float speed = attacking ? APPROACH_SPEED : RETURN_SPEED;
    const float blend = std::clamp(speed * deltaSeconds, 0.0f, 1.0f);
    m_cameraDistanceCurrent += (targetDistance - m_cameraDistanceCurrent) * blend;
    m_camera.SetLookDistance(m_cameraDistanceCurrent);
}

//----------------------------------------------------------------------------
//! 戦闘中のカメラをプレイヤーとロックオン中の敵に合わせて動かす
//----------------------------------------------------------------------------
void GameScene::UpdateGameplayCamera(float deltaSeconds)
{
    if (m_player == nullptr || m_enemyIntroActive)
        return;

    if (m_lockOnTarget && !m_enemies.empty())
    {
        float targetBottomY = 0.0f;
        float targetHeight = 40.0f;
        GetEnemyVisualVerticalExtent(targetBottomY, targetHeight);
        Vector3 targetFeet = m_enemies.front()->getSRT().pos;
        targetFeet.y = targetBottomY;
        m_camera.UpdateLockOn(
            m_player->getSRT().pos,
            targetFeet,
            targetHeight,
            deltaSeconds);
    }
    else
    {
        // マウスの移動量(DirectInputの相対値)。カーソルを閉じ込めている間だけ視点に使う
        // カーソルを出しているときにマウスで視点が回ると、デバッグ表示を触れない
        CameraLookInput look{};
        look.active = DebugUI::IsCursorLocked();
        if (look.active)
        {
            look.deltaX = static_cast<float>(CDirectInput::GetInstance().GetMouseDeltaX());
            look.deltaY = static_cast<float>(CDirectInput::GetInstance().GetMouseDeltaY());
        }
        // ゲームパッドの右スティック。倒した量はカメラ側で「回る速さ」として扱う
        // スティックは倒している間ずっと回るので、カーソルを出していても効かせる
        const Vector2 lookStick = GameInput::Get().GetLookStick();
        look.stickX = lookStick.x;
        look.stickY = lookStick.y;
        m_camera.Update(
            m_player->getSRT().pos,
            m_playerWorldVelocity,
            look,
            deltaSeconds);
    }
}

//----------------------------------------------------------------------------
//! デバッグ画面にカメラとモーションブラーを調整するタブを表示する
//----------------------------------------------------------------------------
void GameScene::DebugCamera()
{
    if (!ImGui::BeginTabItem("カメラ"))
        return;

    ImGui::Text("マウス: 視点  /  左Alt: カーソルの表示切り替え");
    ImGui::Text("Tab: ロックオン(相手がいないときはカメラを背後へ回す)");
    ImGui::Text("視点を %s", DebugUI::IsCursorLocked() ? "マウスで操作中" : "操作していない(カーソル表示中)");

    float sensitivity = m_camera.GetMouseSensitivity() * 1000.0f;
    if (ImGui::SliderFloat("マウス感度", &sensitivity, 0.05f, 4.0f, "%.2f"))
        m_camera.SetMouseSensitivity(sensitivity / 1000.0f);
    // 既定は0(慣らしなし)。上げると滑らかになるが、手を止めてもその分だけ遅れて止まる
    float smoothMs = m_camera.GetMouseSmoothSeconds() * 1000.0f;
    if (ImGui::SliderFloat("マウスの慣らし(ミリ秒)", &smoothMs, 0.0f, 60.0f, "%.0f"))
        m_camera.SetMouseSmoothSeconds(smoothMs / 1000.0f);
    bool autoFollow = m_camera.IsAutoFollowEnabled();
    if (ImGui::Checkbox("横へ走るとカメラが背後へ回り込む(自動追従)", &autoFollow))
        m_camera.SetAutoFollowEnabled(autoFollow);
    ImGui::Text("向き %.0f度 / 高さ %.0f度 / 距離 %.0f",
        m_camera.GetYaw() * 180.0f / PI,
        m_camera.GetPitch() * 180.0f / PI,
        m_camera.GetDesiredDistance());

    if (ImGui::Button("カメラを初期位置へ戻す"))
    {
        m_camera.Reset(m_player->getSRT().pos, m_player->getSRT().rot.y);
    }

    ImGui::SeparatorText("モーションブラー(キャラクターだけ)");
    ImGui::Checkbox("ブラーを掛ける", &m_motionBlurEnabled);
    float blurStrength = m_motionBlur.GetStrength();
    if (ImGui::SliderFloat("強さ(1フレームの移動量に対する片側の長さ)", &blurStrength, 0.0f, 1.5f, "%.2f"))
        m_motionBlur.SetStrength(blurStrength);
    bool blurDebugView = m_motionBlur.IsDebugViewEnabled();
    if (ImGui::Checkbox("速度を色で見る(赤が横、緑が縦)", &blurDebugView))
        m_motionBlur.SetDebugViewEnabled(blurDebugView);
    ImGui::EndTabItem();
}

//----------------------------------------------------------------------------
//! デバッグ画面に戦闘の数値と敵の攻撃の固定を調整するタブを表示する
//----------------------------------------------------------------------------
void GameScene::DebugCombat()
{
    if (!ImGui::BeginTabItem("戦闘"))
        return;

    ImGui::Text("戦闘の状態: %s", m_combat.GetStateName().data());
    ImGui::Text("プレイヤーの動作: %s", m_player->getMotionStateName());
    if (!m_enemies.empty())
    {
        ImGui::Text("敵AIの状態: %s (%.2f秒)",
            m_enemies.front()->getMotionStateName(),
            m_enemies.front()->getStateTime());
        if (m_enemies.front()->getAttackKind() == Combat::EnemyAttackKind::TailSpin)
        {
            // 尾回転は回転数(半回転1回か2回)と回る向きで危険な範囲が変わるため、そこまで出す
            ImGui::Text("敵の攻撃: %s (半回転%d回・%s回り、進み %.0f%%)",
                Combat::EnemyAttackDebugName(m_enemies.front()->getAttackKind()),
                m_enemies.front()->getSpinHalfTurns(),
                m_enemies.front()->getSpinSign() >= 0.0f ? "右" : "左", // 正 = 向きが増える = 上から見て時計回り
                100.0f * m_enemies.front()->getSpinProgress());
        }
        else if (m_enemies.front()->isChargeStunned())
        {
            ImGui::Text("敵の攻撃: %s (壁にぶつかってよろめき中)",
                Combat::EnemyAttackDebugName(m_enemies.front()->getAttackKind()));
        }
        else
        {
            ImGui::Text("敵の攻撃: %s",
                Combat::EnemyAttackDebugName(m_enemies.front()->getAttackKind()));
        }
        ImGui::Text("敵の弱り具合: %s (体力 %.0f%%)",
            m_enemies.front()->getConditionName(),
            100.0f * m_combat.GetEnemyHp() / m_combat.GetEnemyMaxHp());
        // 怯み値の溜まり具合。バーが満ちると怯む。怯むたびにしきい値が上がる
        // 怒り。溜まり具合と、怒っている残り時間
        if (m_enemies.front()->isEnraged())
        {
            ImGui::Text("敵の怒り: 怒り中 (残り %.1f秒、%d回目)",
                m_enemies.front()->getRageSecondsLeft(),
                m_enemies.front()->getRageCount());
        }
        else
        {
            ImGui::Text("敵の怒り: 通常 (%.0f / %.0f、怒った回数 %d)",
                m_enemies.front()->getRageDamage(),
                m_enemies.front()->getRageThreshold(),
                m_enemies.front()->getRageCount());
        }
        ImGui::Text("敵の怯み値 (%.0f / %.0f、怯んだ回数 %d)",
            m_enemies.front()->getPosture(),
            m_enemies.front()->getFlinchThreshold(),
            m_enemies.front()->getFlinchCount());
        ImGui::ProgressBar(
            m_enemies.front()->getPosture() / m_enemies.front()->getFlinchThreshold(),
            ImVec2(-1.0f, 0.0f));
        // 3種類の構えを見比べるための調整用。通常は距離と直前の攻撃で選ばれるため、
        // 狙った攻撃が出るまで待つことになり、予兆の形を詰めにくい
        ImGui::Checkbox("敵の攻撃を固定する", &m_forceEnemyAttack);
        if (m_forceEnemyAttack)
        {
            ImGui::Indent();
            ImGui::RadioButton("叩き付け", &m_forcedEnemyAttackIndex, 0);
            ImGui::RadioButton("噛みつき", &m_forcedEnemyAttackIndex, 1);
            ImGui::RadioButton("薙ぎ払い", &m_forcedEnemyAttackIndex, 2);
            ImGui::RadioButton("尾回転", &m_forcedEnemyAttackIndex, 3);
            ImGui::RadioButton("火球", &m_forcedEnemyAttackIndex, 4);
            ImGui::RadioButton("突進", &m_forcedEnemyAttackIndex, 5);
            ImGui::Unindent();
        }
        // 敵への反映は update() で毎フレーム行う(ここはタブを開いているときしか通らない)
    }

    // 撮影・調整用。動画を撮るときに、倒れない的を置いたり、自分が倒れないようにしたりする
    ImGui::SeparatorText("撮影・調整用");
    {
        // 床の見た目。目盛りの大きさはどれも同じ(1マス10単位=約1m、太線は4マスごと)
        ImGui::TextUnformatted("床");
        ImGui::SameLine();
        if (ImGui::RadioButton("砂+薄い線", m_arenaFloor.GetSurface() == ArenaFloor::Surface::SandWithLines))
            m_arenaFloor.SetSurface(ArenaFloor::Surface::SandWithLines);
        ImGui::SameLine();
        if (ImGui::RadioButton("砂だけ", m_arenaFloor.GetSurface() == ArenaFloor::Surface::Sand))
            m_arenaFloor.SetSurface(ArenaFloor::Surface::Sand);
        ImGui::SameLine();
        if (ImGui::RadioButton("マス目(トレーニングステージ風)", false))
        {
            m_arenaFloor.SetPalette(ArenaFloor::TrainingPalette());
            m_arenaFloor.SetSurface(ArenaFloor::Surface::Grid);
        }
        ImGui::SameLine();
        if (ImGui::RadioButton("マス目(石)", false))
        {
            m_arenaFloor.SetPalette(ArenaFloor::StonePalette());
            m_arenaFloor.SetSurface(ArenaFloor::Surface::Grid);
        }
        ImGui::Checkbox("操作説明を画面の右下に出す", &m_showControlGuide);
        const GameInput& gameInput = GameInput::Get();
        ImGui::Text("ゲームパッド: %s / 操作説明: %s",
            gameInput.IsGamepadConnected() ? "接続中" : "未接続",
            gameInput.GetDisplayDevice() == InputDevice::Gamepad ? "ゲームパッド用" : "キーボード・マウス用");
    }
    {
        bool useLoop = GameFlow::useGameLoop;
        if (ImGui::Checkbox("ゲームループを使う(タイトル→ゲーム→リザルト)", &useLoop))
            GameFlow::useGameLoop = useLoop;
        ImGui::SameLine();
        ImGui::TextDisabled(useLoop ? "(決着でリザルトへ)" : "(決着で戦いをやり直す)");
    }
    if (ImGui::Button("練習台の敵を置く(動かない・攻撃しない・倒れない)"))
        PlaceTrainingDummy();
    // 決着の演出を、戦い切らずに確かめるボタン。Rで仕切り直せる(ゲームループでは最後にリザルトへ移る)
    if (!m_enemies.empty() && m_battleFinish == BattleFinish::None && !m_enemyIntroActive)
    {
        if (ImGui::Button("討伐の演出を見る"))
            m_combat.ForceDefeatForDebug(true);
        ImGui::SameLine();
        if (ImGui::Button("力尽きる演出を見る"))
            m_combat.ForceDefeatForDebug(false);
    }
    // 飛来の場面(ローディング画面)を、タイトルへ戻らずに確かめるボタン。シーンを作り直す
    if (ImGui::Button("飛来の場面を見る"))
    {
        GameFlow::RequestFlightIntro();
        GameFlow::RequestRestart();
    }
    // 怒り状態の見た目と動きを、殴らずに確かめるためのボタン
    if (!m_enemies.empty() && ImGui::Button("敵を怒らせる(咆哮して怒り状態へ)"))
        m_enemies.front()->forceRage();
    if (!m_enemies.empty())
    {
        bool passive = m_enemies.front()->isPassive();
        if (ImGui::Checkbox("敵を動かさない(攻撃もしない)", &passive))
        {
            m_enemies.front()->setPassive(passive);
            if (passive)
                m_combat.CancelEnemyAttack();
        }
    }
    bool enemyInvincible = m_combat.IsEnemyDebugInvincible();
    if (ImGui::Checkbox("敵を無敵にする(当たるが体力は減らない)", &enemyInvincible))
        m_combat.SetEnemyDebugInvincible(enemyInvincible);
    bool playerInvincible = m_combat.IsPlayerDebugInvincible();
    if (ImGui::Checkbox("プレイヤーを無敵にする(当たるが体力は減らない)", &playerInvincible))
        m_combat.SetPlayerDebugInvincible(playerInvincible);
    ImGui::SeparatorText("操作");
    ImGui::Text("WASD: 移動  /  左Shift: ダッシュ  /  Space: 回避");
    ImGui::Text("左クリック: 通常攻撃  /  右クリック: 強攻撃");
    ImGui::Text("マウス: 視点  /  左Alt: カーソルを出す(デバッグ表示を触るとき)");
    ImGui::Text("Tab: %s", m_lockOnTarget ? "ロックオン中" : "ロックオン解除中");
    ImGui::Text("R: 仕切り直し");
    ImGui::SeparatorText("回避の無敵時間 (60フレーム/秒)");
    ImGui::SliderInt("無敵の開始", &m_dodgeInvincibleStartFrame, 0, 24);
    ImGui::SliderInt("無敵の終了", &m_dodgeInvincibleEndFrame, 0, 24);
    if (m_dodgeInvincibleEndFrame < m_dodgeInvincibleStartFrame)
        m_dodgeInvincibleEndFrame = m_dodgeInvincibleStartFrame;
    ImGui::Text("無敵の区間: %d 〜 %d フレーム目",
        m_dodgeInvincibleStartFrame, m_dodgeInvincibleEndFrame);
    ImGui::Checkbox("回避中に押した攻撃を、回避の終わりまで覚えておく", &m_holdAttackBufferDuringDodge);
    ImGui::TextDisabled("切ると以前の扱い(押してから0.3秒で消える。回避の前半に押すと出ない)");
    ImGui::SeparatorText("ジャスト回避 (60フレーム/秒)");
    ImGui::Checkbox("ジャスト回避の後の反撃で敵を怯ませる", &m_justDodgeCounterEnabled);
    ImGui::SliderInt("ジャストの受付", &m_justDodgeWindowFrames, 0, 24);
    ImGui::Text("回避を始めて 0 〜 %d フレーム目に攻撃が届けばジャスト", m_justDodgeWindowFrames);
    ImGui::SliderFloat("反撃の受付 (秒)", &m_justDodgeCounterSeconds, 0.0f, 1.5f, "%.2f");
    ImGui::TextDisabled("転がり終わってからこの秒数以内に攻撃を始め、それが当たれば怯む(回避中の先行入力も可)");
    if (m_counterAttackActive)
        ImGui::Text("反撃: 攻撃中(当たれば怯む)");
    else if (m_justDodgeCounterTimer > 0.0f)
        ImGui::Text("反撃: 受付中 残り %.2f 秒", m_justDodgeCounterTimer);
    else
        ImGui::TextDisabled("反撃: 受付なし");
    if (m_justDodgeWindowFrames > m_dodgeInvincibleEndFrame)
        ImGui::TextDisabled("無敵の終了 (%d) より後は無敵でないため、実際は %d までになる",
            m_dodgeInvincibleEndFrame, m_dodgeInvincibleEndFrame);
    if (m_lastDodgeThroughFrame >= 0)
        ImGui::Text("直前にくぐり抜けた一撃: %d フレーム目 (%s)", m_lastDodgeThroughFrame,
            m_lastDodgeThroughJust ? "ジャスト" : "早い");
    else
        ImGui::TextDisabled("直前にくぐり抜けた一撃: まだ無い");
    ImGui::SeparatorText("ジャスト回避の合図");
    ImGui::Checkbox("合図を出す(体が光り、反撃の受付の間は剣が光る)", &m_justDodgeCueEnabled);
    ImGui::ColorEdit3("合図の色", m_justDodgeCueColor);
    ImGui::SliderFloat("体が光る秒数", &m_justDodgeFlashSeconds, 0.0f, 0.6f, "%.2f");
    ImGui::SliderFloat("体が光る強さ", &m_justDodgeFlashStrength, 0.0f, 1.0f, "%.2f");
    ImGui::SliderFloat("剣の光の太さ (刃の長さに対する割合)", &m_counterSwordGlowWidth, 0.02f, 0.4f, "%.2f");
    ImGui::SliderFloat("剣の光の強さ", &m_counterSwordGlowStrength, 0.0f, 1.0f, "%.2f");
    // 敵の攻撃を待たずに見た目を確かめるためのボタン。体を光らせ、反撃の受付を開く
    // 受付の0.4秒では剣の光をよく見られないため、1.5秒開く(この間の攻撃は本当に反撃になる)
    if (ImGui::Button("合図を試す(反撃の受付を1.5秒開く)"))
    {
        m_justDodgeFlashTime = m_justDodgeFlashSeconds;
        m_justDodgeCounterTimer = std::max(m_justDodgeCounterSeconds, 1.5f);
    }
    ImGui::SeparatorText("攻撃中の移動・回避キャンセル (60フレーム/秒)");
    ImGui::SliderInt("強攻撃の回避キャンセルの終了", &m_attackCancelEndFrame, 0, 60);
    ImGui::Text("攻撃中の移動: 不可  /  強攻撃の回避キャンセル: 振りかぶりの 0 〜 %d フレーム目",
        m_attackCancelEndFrame);
    ImGui::TextUnformatted("弱攻撃: 判定が出てから当たるまで以外は回避キャンセルできる");
    ImGui::Separator();
    ImGui::Text("プレイヤーの体力");
    ImGui::ProgressBar(m_combat.GetPlayerHp() / m_combat.GetPlayerMaxHp(), ImVec2(-1.0f, 0.0f));
    // 体力バーの赤い部分(時間で戻る体力)の調整。ゲームを終えると元に戻るので、
    // 決まった値はコードの初期値(CombatAttackTable.h の PLAYER_RECOVERY_*)へ書き写す
    ImGui::Text("赤(戻る分): %.1f", m_combat.GetPlayerRecoverableHp());
    ImGui::SliderFloat("被ダメージのうち赤になる割合", &m_combat.PlayerRecoverableRatio, 0.0f, 1.0f, "%.2f");
    ImGui::SliderFloat("赤が戻り始めるまで(秒)", &m_combat.PlayerRecoveryDelaySeconds, 0.0f, 5.0f, "%.2f");
    // 遅い側を細かく合わせられるよう、対数の目盛りにする
    ImGui::SliderFloat("赤が戻る速さ(体力/秒)", &m_combat.PlayerRecoveryPerSecond, 0.1f, 30.0f, "%.2f",
        ImGuiSliderFlags_Logarithmic);
    // 敵の体力はゲーム画面には出さない(弱り具合は体の動きで伝える)。ここは開発者向け
    ImGui::Text("敵の体力 (%.0f / %.0f)", m_combat.GetEnemyHp(), m_combat.GetEnemyMaxHp());
    ImGui::ProgressBar(m_combat.GetEnemyHp() / m_combat.GetEnemyMaxHp(), ImVec2(-1.0f, 0.0f));
    if (!m_enemies.empty())
    {
        ImGui::Text("敵の弱り具合: %s", m_enemies.front()->getConditionName());
        // 弱り具合の見た目を確かめるための調整用。体力を直接書き換える
        // 一度悪くなった弱り具合は戻らないので、戻したいときはRで仕切り直す
        float enemyHp = m_combat.GetEnemyHp();
        if (ImGui::SliderFloat("敵の体力を設定", &enemyHp, 1.0f, m_combat.GetEnemyMaxHp(), "%.0f"))
            m_combat.SetEnemyHpForDebug(enemyHp);
    }
    ImGui::EndTabItem();
}

//----------------------------------------------------------------------------
//! デバッグ画面に当たり判定の表示を切り替えるタブを表示する
//----------------------------------------------------------------------------
void GameScene::DebugCollision()
{
    if (!ImGui::BeginTabItem("当たり判定"))
        return;

    ImGui::Checkbox("当たり判定の形を描く", &m_drawAttackCollisionDebug);
    if (m_drawAttackCollisionDebug)
    {
        ImGui::Indent();
        ImGui::Checkbox("物陰でも透けて見せる", &m_drawAttackCollisionXray);
        ImGui::SeparatorText("表示する判定");
        ImGui::Checkbox("敵の部位(受ける形・緑)", &m_drawEnemyHurtShapes);
        ImGui::Checkbox("プレイヤーの部位(受ける形・水色)", &m_drawPlayerHurtShapes);
        ImGui::Checkbox("敵の攻撃する部位(橙)", &m_drawEnemyAttackShapes);
        ImGui::Checkbox("プレイヤーの剣(攻撃する形・黄。攻撃中だけ)", &m_drawSwordShapes);
        ImGui::Checkbox("プレイヤーのOBB", &m_drawPlayerObb);
        ImGui::Checkbox("敵のOBB", &m_drawEnemyObb);
        ImGui::Checkbox("敵のAABB(粗い判定)", &m_drawEnemyAabb);
        ImGui::Checkbox("剣のOBB", &m_drawSwordObb);
        ImGui::Checkbox("攻撃のAABB(粗い判定)", &m_drawAttackAabb);
        ImGui::Checkbox("3D上の名前表示", &m_drawAttackCollisionLabels);
        ImGui::Unindent();
    }
    ImGui::Checkbox("旧デバッグ表示(球・座標軸)", &m_drawLegacyPhysicsDebug);
    ImGui::Separator();
    const auto& collision = m_combat.GetCollisionDebugState();
    ImGui::Text("判定の流れ: AABBで粗く絞る → %s",
        collision.partShapesUsed ? "部位ごとのカプセルで正確に判定" : "OBBで正確に判定(部位の骨が取れない)");
    ImGui::Text("敵の攻撃の判定: %s",
        collision.enemyAttackUsesShapes ? "振っている部位の形 × プレイヤーの部位" : "距離と角度(従来)");
    // どの部位どうしが当たったか(当たったフレームだけ出る。部位の形で判定したとき)
    static std::string lastSwordHit = "-";
    static std::string lastEnemyHit = "-";
    if (collision.narrowPhaseHit && collision.enemyHurtHitIndex >= 0 &&
        collision.enemyHurtHitIndex < static_cast<int>(collision.enemyHurtShapes.size()))
        lastSwordHit = Combat::HitPartDebugName(collision.enemyHurtShapes[static_cast<size_t>(collision.enemyHurtHitIndex)].part);
    if (collision.enemyAttackHitIndex >= 0 && collision.playerHurtHitIndex >= 0 &&
        collision.enemyAttackHitIndex < static_cast<int>(collision.enemyAttackShapes.size()) &&
        collision.playerHurtHitIndex < static_cast<int>(collision.playerHurtShapes.size()))
    {
        lastEnemyHit = std::string(Combat::HitPartDebugName(collision.enemyAttackShapes[static_cast<size_t>(collision.enemyAttackHitIndex)].part)) +
            " → " + Combat::HitPartDebugName(collision.playerHurtShapes[static_cast<size_t>(collision.playerHurtHitIndex)].part);
    }
    ImGui::Text("最後に剣が触れた敵の部位: %s", lastSwordHit.c_str());
    ImGui::Text("最後に敵の攻撃が触れた部位: %s", lastEnemyHit.c_str());
    ImGui::Text("部位の数: 敵 %d / プレイヤー %d / 敵の攻撃 %d",
        static_cast<int>(collision.enemyHurtShapes.size()),
        static_cast<int>(collision.playerHurtShapes.size()),
        static_cast<int>(collision.enemyAttackShapes.size()));
    // 受ける形の太さが、モデルの実際の太さと合っているかを今の姿勢で測る
    if (ImGui::Button("敵の部位の太さをモデルと比べる"))
        m_hitFitReport = MeasureEnemyHurtShapeFit();
    if (!m_hitFitReport.empty())
        ImGui::TextUnformatted(m_hitFitReport.c_str());
    ImGui::Text("攻撃判定: %s", m_combat.IsPlayerAttackActive() ? "出ている" : "出ていない");
    ImGui::Text("剣の姿勢: %s", collision.swordTransformValid ? "取得できている" : "取得できていない");
    ImGui::Text("プレイヤーのOBB: %.1f x %.1f x %.1f",
        collision.playerObb.lengthx,
        collision.playerObb.lengthy,
        collision.playerObb.lengthz);
    ImGui::Text("敵のOBB: %.1f x %.1f x %.1f",
        collision.enemyObb.lengthx,
        collision.enemyObb.lengthy,
        collision.enemyObb.lengthz);
    ImGui::Separator();
    ImGui::TextColored(
        collision.broadPhaseOverlap
            ? ImVec4(1.0f, 0.85f, 0.10f, 1.0f)
            : ImVec4(0.25f, 0.80f, 1.0f, 1.0f),
        "1. 粗い判定(AABB): %s",
        collision.broadPhaseOverlap ? "通過" : "除外");
    ImGui::TextColored(
        collision.narrowPhaseHit
            ? ImVec4(1.0f, 0.15f, 0.05f, 1.0f)
            : ImVec4(0.75f, 0.45f, 1.0f, 1.0f),
        "2. 正確な判定(OBB): %s",
        collision.narrowPhaseHit
            ? "命中"
            : (collision.narrowPhaseTested ? "外れ" : "判定せず"));
    ImGui::Text("与ダメージ: %.1f", 25.0f);
    ImGui::Separator();
    ImGui::SeparatorText("画面に描く色の意味");
    ImGui::TextColored(ImVec4(0.15f, 0.85f, 1.0f, 1.0f), "水色・青: AABB(粗い判定)");
    ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.10f, 1.0f), "黄: AABBが重なっている");
    ImGui::TextColored(ImVec4(0.20f, 0.75f, 1.0f, 1.0f), "明るい青: プレイヤーのOBB");
    ImGui::TextColored(ImVec4(0.25f, 1.0f, 0.35f, 1.0f), "緑: 敵のOBB");
    ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.05f, 1.0f), "橙・紫: 剣のOBB");
    ImGui::TextColored(ImVec4(1.0f, 0.08f, 0.04f, 1.0f), "赤: 正確な判定で命中(当たった部位)");
    ImGui::TextColored(ImVec4(0.20f, 1.0f, 0.40f, 1.0f), "緑のカプセル: 敵の部位(剣が当たる)");
    ImGui::TextColored(ImVec4(0.15f, 0.75f, 1.0f, 1.0f), "水色のカプセル: プレイヤーの部位(敵の攻撃が当たる)");
    ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.05f, 1.0f), "橙のカプセル: 敵の攻撃している部位(判定中)");
    ImGui::EndTabItem();
}

//----------------------------------------------------------------------------
//! 当たり判定の形の位置に、3D 上の名前の札を描く
//----------------------------------------------------------------------------
void GameScene::DrawCollisionWorldLabels()
{
    if (!m_drawAttackCollisionDebug || !m_drawAttackCollisionLabels)
        return;

    const auto& collision = m_combat.GetCollisionDebugState();
    const Matrix4x4 view = m_camera.GetViewMatrix();
    const Matrix4x4 projection = m_camera.GetProjMatrix();
    const bool showSwordSweep = collision.swordTransformValid &&
        m_combat.IsPlayerAttackActive();
    if (!m_enemies.empty() && m_drawEnemyAabb)
    {
        DrawWorldCollisionLabel(
            view, projection, GetAabbCenter(collision.enemyBroadPhase),
            ImVec2(-135.0f, -72.0f), "ENEMY AABB [BROAD]", IM_COL32(30, 145, 255, 255));
    }
    if (collision.swordTransformValid && m_drawAttackAabb)
    {
        DrawWorldCollisionLabel(
            view, projection, GetAabbCenter(collision.attackBroadPhase),
            ImVec2(-150.0f, 45.0f), "ATTACK AABB [BROAD]", IM_COL32(30, 230, 255, 255));
    }
    if (m_drawPlayerObb || m_drawEnemyObb || m_drawSwordObb)
    {
        if (m_drawPlayerObb)
        {
            DrawWorldCollisionLabel(
                view, projection, collision.playerObb.worldcenter,
                ImVec2(-180.0f, 4.0f), "PLAYER OBB [AUTO]", IM_COL32(40, 190, 255, 255));
        }
        if (!m_enemies.empty() && m_drawEnemyObb)
        {
            DrawWorldCollisionLabel(
                view, projection, collision.enemyObb.worldcenter,
                ImVec2(-180.0f, -34.0f), "ENEMY OBB [NARROW]", IM_COL32(45, 255, 75, 255));
        }
        if (collision.swordTransformValid && m_drawSwordObb)
        {
            DrawWorldCollisionLabel(
                view, projection, collision.bladeObb.worldcenter,
                ImVec2(45.0f, -10.0f), "BLADE OBB", IM_COL32(255, 95, 10, 255));
            if (showSwordSweep)
            {
                DrawWorldCollisionLabel(
                    view, projection, collision.tipSweepObb.worldcenter,
                    ImVec2(45.0f, 28.0f), "SWEEP OBB", IM_COL32(220, 45, 255, 255));
            }
        }
    }
}
