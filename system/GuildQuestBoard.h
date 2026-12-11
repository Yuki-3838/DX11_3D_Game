//----------------------------------------------------------------------------
//! @file   GuildQuestBoard.h
//! @brief  タイトルとリザルトで使う、ギルドの壁の依頼掲示板と部屋の描画
//----------------------------------------------------------------------------
#pragma once

#include "C3DShape.h"
#include "CIndexBuffer.h"
#include "CMaterial.h"
#include "CShader.h"
#include "CStaticMesh.h"
#include "CStaticMeshRenderer.h"
#include "CVertexBuffer.h"
#include "GuildOutdoor.h"
#include "QuestPaper.h"
#include "TorchFire.h"
#include "camera.h"
#include "renderer.h"

#include <algorithm>
#include <array>
#include <vector>

struct ImDrawList;

//============================================================================
//! ギルドの壁の依頼掲示板と部屋
//! @detail 奥の壁の中央に掲示板を掛け、依頼書を画鋲で留めます。掲示板の両脇には松明を掛け、左の壁には外へ出る扉を付けます。
//!         壁と床には Poly Haven の写真を貼り、細かく分けた板の形で作って、頂点ごとに松明からの距離で明るさを計算し、
//!         松明の周りだけが明るい部屋に見せます。扉を開くと、外の光も同じ計算で部屋へ入ります。
//!         掲示板の中央の飛竜の討伐依頼書は、タイトルとリザルトで動かすため、DrawRoom では描かずに DrawMainSheet で描きます。
//============================================================================
class GuildQuestBoard
{
public:
    //--------------------------------------------------------------
    //! 依頼書に押す判の種類
    //--------------------------------------------------------------
    enum class Stamp
    {
        Accepted,    //!< 受注
        Cleared,     //!< 達成
        Failed,      //!< 失敗
        Count        //!< 判の種類の数
    };

    //--------------------------------------------------------------
    //! 依頼書の位置と向き。依頼書の表の面はローカルの -Z の向き
    //--------------------------------------------------------------
    struct SheetPose
    {
        Vector3 position{};                       //!< 依頼書の中心（ワールド座標）
        Quaternion rotation = Quaternion::Identity;
    };

    //--------------------------------------------------------------
    //! @name 初期化と解放
    //--------------------------------------------------------------
    //!@{

    //  部屋のモデル、掲示板の画像、依頼書の画像を作る
    //! @param [in] mainSheet 中央の飛竜の討伐依頼書に書く文字
    //! @detail Renderer のライトをこの部屋の照明へ変えます。元のライトは Dispose で戻します。
    void Init(const QuestPaper::SheetText& mainSheet);

    //  画像とモデルを解放し、Init の前の Renderer のライトへ戻す
    void Dispose();

    //!@}
    //--------------------------------------------------------------
    //! @name 毎フレームの処理
    //--------------------------------------------------------------
    //!@{

    //  松明の炎の揺れを進め、壁と床の頂点の明るさを計算し直す
    //! @param [in] deltaSeconds 前のフレームからの経過時間（秒）
    void Update(float deltaSeconds);

    //  左の壁の扉の開き具合を決める。開くほど外の光が部屋へ入る
    //! @param [in] amount 開き具合。0 で閉じ、1 で開ききる
    void SetDoorOpen(float amount) { m_doorOpen = amount; }

    //  今の開き具合の扉の板の、部屋の側の面の上の点を返す。騎士が扉を押す手の位置に使う
    //! @param  [in] height     床からの高さ
    //! @param  [in] fromHinge  蝶番の辺からの距離。扉の幅より小さい値にする
    //! @return 扉の板の部屋の側の面の上の点（ワールド座標）
    Vector3 GetDoorPushPoint(float height, float fromHinge) const;

    //  部屋、掲示板、中央の依頼書以外の依頼書、看板を描く
    //! @param [in] drawMainSheetPin true の場合、中央の依頼書を留めている画鋲も描く
    void DrawRoom(bool drawMainSheetPin);

    //  中央の飛竜の討伐依頼書を描く
    //! @param [in] pose       依頼書の位置と向き
    //! @param [in] brightness 依頼書の色に掛ける明るさ。松明の光の色を含む
    //! @param [in] roll       右の端から巻いた割合。0 で平らなまま、1 で左の端まで巻ききった筒
    //! @detail 巻いた紙は、表の面を外側にして紙の裏の側へ巻きます。巻いている間は裏の面も見えるため、裏には文字の無い紙を貼ります。
    void DrawMainSheet(const SheetPose& pose, const Color& brightness, float roll = 0.0f);

    //  依頼書の右寄りの中ほどに判を描く
    //! @param [in] stamp      判の種類
    //! @param [in] pose       判を押す依頼書の位置と向き
    //! @param [in] scale      判の大きさの倍率。押した後は 1
    //! @param [in] alpha      判の不透明度（0〜1）
    //! @param [in] brightness 判の色に掛ける明るさ
    void DrawStamp(Stamp stamp, const SheetPose& pose, float scale, float alpha, const Color& brightness);

    //  松明の炎と火の粉を加算合成で描く
    //! @param [in] camera 部屋を写しているカメラ。炎の面をカメラの側へ向けるために使う
    //! @detail 炎は光を足すだけの半透明の面のため、不透明な物を全て描いた後に呼びます。
    //!         手前の物に隠れるように奥行きの判定は行い、奥行きの書き込みは行いません。
    void DrawFlames(const Camera& camera);

    //  松明の周りの光のにじみと、画面の四隅の暗がりを ImGui で画面の手前に描く
    //! @param [in] camera   部屋を写しているカメラ
    //! @param [in] drawList 描画先
    void DrawAtmosphere(const Camera& camera, ImDrawList* drawList) const;

    //!@}
    //--------------------------------------------------------------
    //! @name 配置の取得
    //--------------------------------------------------------------
    //!@{

    //  掲示板に留めてある中央の依頼書の位置と向きを返す
    SheetPose GetPinnedMainSheetPose() const;

    //  中央の依頼書を留めている画鋲の位置（ワールド座標）を返す
    Vector3 GetMainSheetPinPosition() const;

    //  中央の依頼書の幅と高さ（ワールドの単位）を返す
    Vector2 GetMainSheetSize() const { return MAIN_SHEET_SIZE; }

    //  巻いている依頼書の筒の、高さの中央での軸の位置を返す
    //! @param  [in] roll 右の端から巻いた割合（0〜1）
    //! @return 筒の軸の位置（依頼書のローカル座標）。1 では左の端の裏側に来る
    static Vector3 GetRollAxisOnSheet(float roll);

    //  指定の位置での松明の光の明るさと色を返す
    //! @param [in] position 明るさを調べる位置（ワールド座標）
    Color LightAt(const Vector3& position) const;

    //  左の壁の扉の、床の高さでの出入り口の中心（ワールド座標）を返す
    static Vector3 GetDoorwayPosition() { return Vector3(-ROOM_HALF_WIDTH, 0.0f, DOOR_Z); }

    //  位置を、左右の壁と手前の壁と掲示板の板から指定の距離だけ内側へ収める。カメラが壁の外へ出ないようにするために使う
    //! @param  [in] position 収める位置（ワールド座標）
    //! @param  [in] margin   壁と板から離す距離
    //! @return 部屋の内側へ収めた位置
    static Vector3 ClampInsideRoom(Vector3 position, float margin)
    {
        position.x = std::clamp(position.x, -ROOM_HALF_WIDTH + margin, ROOM_HALF_WIDTH - margin);
        position.z = std::clamp(position.z, FRONT_Z + margin, BOARD_CENTER.z - margin);
        return position;
    }

    //  中央の飛竜の討伐依頼書に書く文字を返す。結果の欄は空
    static QuestPaper::SheetText MakeDragonQuestText();

    //  カメラの前に持った依頼書の位置と向きを返す
    //! @param [in] camera   依頼書を見るカメラ
    //! @param [in] distance カメラから依頼書までの距離（ワールドの単位）
    //! @param [in] offset   画面の右と上の向きへずらす長さ（ワールドの単位）
    //! @param [in] roll     画面の奥の向きを軸にした傾き（ラジアン）
    static SheetPose HeldSheetPose(const Camera& camera, float distance, const Vector2& offset, float roll);

    //!@}

private:
    //--------------------------------------------------------------
    //! 細かく分けた板の形と、頂点ごとの明るさの計算に使う元の頂点
    //--------------------------------------------------------------
    struct LitPanel
    {
        std::vector<VERTEX_3D> vertices;          //!< 頂点の色を 1 にした元の頂点
        std::vector<Vector3> worldPositions;      //!< 頂点のワールド座標。明るさの計算に使う
        std::vector<VERTEX_3D> litVertices;       //!< 明るさを頂点の色へ入れた頂点。毎フレーム書き換える
        CVertexBuffer<VERTEX_3D> vertexBuffer;
        CIndexBuffer indexBuffer;
        unsigned int indexCount = 0;
        Matrix4x4 world = Matrix4x4::Identity;
        ComPtr<ID3D11ShaderResourceView> texture;
    };

    //--------------------------------------------------------------
    //! Poly Haven のモデル。読み込んだ頂点の範囲から、指定の高さに合う拡大率を決める
    //--------------------------------------------------------------
    struct FittedProp
    {
        CStaticMesh mesh;
        CStaticMeshRenderer renderer;
        Vector3 baseCenter{};    //!< 底の面の中心（モデル空間）
        float height = 1.0f;     //!< 高さ（モデル空間）
        bool loaded = false;     //!< 読み込めたか
    };

    //--------------------------------------------------------------
    //! 掲示板に留めた中央以外の依頼書
    //--------------------------------------------------------------
    struct SideSheet
    {
        Vector3 center{};    //!< 依頼書の中心（ワールド座標）
        Vector2 size{};      //!< 幅と高さ
        float roll = 0.0f;   //!< 画面の奥の向きを軸にした傾き（ラジアン）
        ComPtr<ID3D11ShaderResourceView> texture;
    };

    //--------------------------------------------------------------
    //! @name 配置
    //--------------------------------------------------------------
    //!@{

    static constexpr float WALL_Z = 26.0f;                              //!< 奥の壁の面の Z 座標
    static constexpr float FRONT_Z = -60.0f;                            //!< 手前の壁の面の Z 座標
    static constexpr float ROOM_HALF_WIDTH = 42.0f;                     //!< 部屋の中心から左右の壁の面までの距離
    static constexpr float ROOM_HEIGHT = 60.0f;                         //!< 壁の高さ
    static constexpr float DOOR_Z = 2.0f;                               //!< 左の壁の扉の中心の Z 座標
    static constexpr float DOOR_WIDTH = 12.0f;                          //!< 扉の幅
    static constexpr float DOOR_HEIGHT = 22.0f;                         //!< 扉の高さ
    static constexpr float DOOR_OPEN_ANGLE = 1.45f;                     //!< 開ききった扉の板の、閉じた位置からの角度（ラジアン）。壁と直角より少し手前で止める
    static inline const Vector3 BOARD_CENTER{ 0.0f, 17.0f, 25.4f };     //!< 掲示板の板の中心
    static inline const Vector2 BOARD_SIZE{ 28.0f, 17.0f };             //!< 掲示板の板の幅と高さ
    static constexpr float BOARD_DEPTH = 0.8f;                          //!< 掲示板の板の厚さ
    static inline const Vector2 MAIN_SHEET_SIZE{ 3.9f, 5.2f };          //!< 中央の依頼書の幅と高さ。騎士の手に持たせて自然に見える大きさ
    static constexpr float ROLL_RADIUS = 0.3f;                          //!< 巻いた依頼書の筒の外側の半径。騎士の拳に収まる太さ
    static constexpr float ROLL_LAYER_GAP = 0.04f;                      //!< 巻いた紙の重なりの、1周ごとの間隔。重なった紙がちらつかないように離す
    static constexpr int ROLL_COLUMNS = 64;                             //!< 巻く紙を縦に分ける数。曲がりが角張らない細かさ

    //! 2本の松明の炎の位置
    static inline const std::array<Vector3, 2> TORCH_FLAMES{ Vector3(-19.5f, 23.6f, 24.6f), Vector3(19.5f, 23.6f, 24.6f) };

    //!@}
    //--------------------------------------------------------------
    //! @name 描画の補助
    //--------------------------------------------------------------
    //!@{

    //  板の形を作る。ローカルの XY 平面に置き、表の面は -Z の向き
    //! @param [out] panel     作る板
    //! @param [in]  size      幅と高さ
    //! @param [in]  divisionsX 横に分ける数
    //! @param [in]  divisionsY 縦に分ける数
    //! @param [in]  uvRepeat   画像を横と縦に繰り返す回数
    //! @param [in]  world      板のワールド行列
    static void BuildPanel(LitPanel& panel, const Vector2& size, int divisionsX, int divisionsY,
        const Vector2& uvRepeat, const Matrix4x4& world);

    //  頂点ごとの明るさを計算し、頂点バッファーへ書き込む
    void RelightPanel(LitPanel& panel) const;

    //  板を描く
    void DrawPanel(LitPanel& panel);

    //  テクスチャを貼るマテリアルの値を書き込み、b3 へ設定する
    //! @param [in] color 画像の色に掛ける色。アルファは不透明度
    void SetTexturedMaterial(const Color& color);

    //  照明に関係なく、画像の色に指定の色を掛けただけの色で描くマテリアルを、b3 へ設定する
    //! @param [in] color 画像の色に掛ける色。アルファは加算合成で足す強さ
    void SetGlowingMaterial(const Color& color);

    //  1×1 の四角形に画像を貼って描く
    //! @param [in] texture 貼る画像
    //! @param [in] world   四角形のワールド行列。拡大率で幅と高さを決める
    //! @param [in] color   画像の色に掛ける色。アルファは不透明度
    void DrawQuad(ID3D11ShaderResourceView* texture, const Matrix4x4& world, const Color& color);

    //  KayKit のモデルを照明付きで描く
    void DrawProp(CStaticMeshRenderer& renderer, const Vector3& position, float scale, float yaw);

    //  Poly Haven のモデルを読み込み、頂点の範囲を測る
    //! @param [out] prop 読み込む先
    //! @param [in]  id   Poly Haven のアセットの名前。assets/model/PolyHaven/<id>/<id>_1k.fbx を読む
    static void LoadFittedProp(FittedProp& prop, const std::string& id);

    //  Poly Haven のモデルを、底の面の中心を指定の位置に置き、指定の高さへ拡大して描く
    //! @param [in] prop     描くモデル
    //! @param [in] position 底の面の中心（ワールド座標）
    //! @param [in] height   高さ（ワールドの単位）
    //! @param [in] yaw      Y 軸の周りの回転（ラジアン）
    void DrawFittedProp(FittedProp& prop, const Vector3& position, float height, float yaw);

    //  左の壁の扉と、扉の外の明るい景色を描く
    void DrawDoor();

    //  巻いた依頼書の頂点を、巻いた割合に合わせて書き換える
    //! @param [in] roll 右の端から巻いた割合（0〜1）
    void BuildRolledSheet(float roll);

    //!@}
    //--------------------------------------------------------------
    //! @name 描画のリソース
    //--------------------------------------------------------------
    //!@{

    CShader m_shader;                                  //!< 照明付きのシェーダー
    CMaterial m_material;                              //!< テクスチャを貼る板と四角形のマテリアル
    CVertexBuffer<VERTEX_3D> m_quadVertexBuffer;       //!< 1×1 の四角形
    CIndexBuffer m_quadIndexBuffer;

    LitPanel m_backWall;          //!< 奥の壁
    LitPanel m_frontWall;         //!< 手前の壁
    LitPanel m_floor;             //!< 床
    LitPanel m_ceiling;           //!< 天井
    LitPanel m_leftWallBack;      //!< 左の壁の、扉より奥の部分
    LitPanel m_leftWallFront;     //!< 左の壁の、扉より手前の部分
    LitPanel m_leftWallAbove;     //!< 左の壁の、扉の上の部分
    LitPanel m_rightWall;         //!< 右の壁
    LitPanel m_boardFace;         //!< 掲示板の板の表の面
    ComPtr<ID3D11ShaderResourceView> m_doorTexture;     //!< 扉の板の写真
    ComPtr<ID3D11ShaderResourceView> m_beamTexture;     //!< 扉の枠と掲示板の枠の木の写真

    std::vector<SideSheet> m_sideSheets;               //!< 中央以外の依頼書
    ComPtr<ID3D11ShaderResourceView> m_mainSheetTexture;
    ComPtr<ID3D11ShaderResourceView> m_mainSheetBackTexture;    //!< 中央の依頼書の裏の面。文字の無い紙
    std::vector<VERTEX_3D> m_rolledVertices;                    //!< 巻いた依頼書の頂点。巻いた割合に合わせて毎回書き換える
    CVertexBuffer<VERTEX_3D> m_rolledVertexBuffer;
    CIndexBuffer m_rolledIndexBuffer;
    unsigned int m_rolledIndexCount = 0;
    ComPtr<ID3D11RasterizerState> m_cullFrontState;             //!< 表の面を描かない状態。巻いた依頼書の裏の面を描くときに使う
    ComPtr<ID3D11ShaderResourceView> m_signTexture;    //!< 作品名の看板
    std::array<ComPtr<ID3D11ShaderResourceView>, static_cast<size_t>(Stamp::Count)> m_stampTextures;

    Box m_boardBody{ 1.0f, 1.0f, 1.0f };       //!< 掲示板の板の本体。大きさは描くときの拡大率で決める
    Box m_frameBar{ 1.0f, 1.0f, 1.0f };        //!< 掲示板の枠の1本
    Sphere m_pinHead{ 0.32f };                 //!< 画鋲の頭

    //! KayKit の CC0 ライセンスのモデル。松明と旗は Poly Haven に無いため KayKit のものを使う
    CStaticMesh m_torchMesh;
    CStaticMeshRenderer m_torchRenderer;
    std::array<TorchFire, 2> m_fires;                      //!< 2本の松明の炎
    GuildOutdoor m_outdoor;                                //!< 扉の外の町と草原の景色
    ComPtr<ID3D11ShaderResourceView> m_emberTexture;      //!< 火の粉の1粒の、中心ほど明るい丸の画像
    ComPtr<ID3D11DepthStencilState> m_flameDepthState;    //!< 奥行きの判定だけを行い、奥行きを書き込まない状態
    CStaticMesh m_bannerMesh;
    CStaticMeshRenderer m_bannerRenderer;

    //! Poly Haven の CC0 ライセンスのモデル
    FittedProp m_table;           //!< 木のテーブル
    FittedProp m_chair;           //!< 木の椅子
    FittedProp m_barrel;          //!< ワインの樽
    FittedProp m_crate;           //!< 木箱
    FittedProp m_chandelier;      //!< ランタンを吊るしたシャンデリア
    FittedProp m_bucket;          //!< 木のバケツ

    //!@}
    //--------------------------------------------------------------
    //! @name 照明の状態
    //--------------------------------------------------------------
    //!@{

    LIGHT m_savedLight{};             //!< Init の前の Renderer のライト。Dispose で戻す
    float m_timeSeconds = 0.0f;       //!< Init からの経過時間（秒）
    float m_flicker[2] = { 1.0f, 1.0f };    //!< 2本の松明の炎の明るさの倍率
    float m_doorOpen = 0.0f;          //!< 扉の開き具合。0 で閉じ、1 で開ききる
    bool m_initialized = false;

    //!@}
};
