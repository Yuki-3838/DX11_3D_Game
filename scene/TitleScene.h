//----------------------------------------------------------------------------
//! @file   TitleScene.h
//! @brief  ギルドの室内でプレイヤーが契約書を受け取って出発するタイトル画面のシーン
//----------------------------------------------------------------------------
#pragma once

#include "../system/IScene.h"
#include "../system/SceneClassFactory.h"
#include "../system/CAnimationMesh.h"
#include "../system/CCharacterAnimator.h"
#include "../system/BoneCombMatrix.h"
#include "../system/camera.h"
#include "../system/C3DShape.h"
#include "../system/CStaticMesh.h"
#include "../system/CStaticMeshRenderer.h"

#include <memory>

//============================================================================
//! ギルドの室内でプレイヤーが契約書を受け取って出発するタイトル画面のシーン
//! @detail START を選ぶと、プレイヤーが剣を納めてテーブルの契約書を受け取り、画面の外へ歩いて出ます。
//!         その後で画面を暗くし、竜の飛来の場面から始まるゲームシーンへ切り替えます。
//============================================================================
class TitleScene final : public IScene
{
public:
    //--------------------------------------------------------------
    //! @name IScene の継承関数
    //--------------------------------------------------------------
    //!@{

    //  出発の演出を進め、決定の入力で出発の演出を始める
    //! @param [in] deltatime 前のフレームからの経過時間（マイクロ秒）
    void update(uint64_t deltatime) override;

    //  ギルドの室内、プレイヤー、依頼書、タイトルとメニューを描画する
    //! @param [in] deltatime 前のフレームからの経過時間（マイクロ秒）。使わない
    void draw(uint64_t deltatime) override;

    //  シェーダー、プレイヤーのモデルと歩きのクリップ、ギルドの室内のモデルを読み込む
    void init() override;

    //  プレイヤーのモデルを解放し、デバッグ表示を戻す
    void dispose() override;

    //!@}
    //--------------------------------------------------------------
    //! @name 演出の進行
    //--------------------------------------------------------------
    //!@{

private:
    float m_timeSeconds = 0.0f;          //!< シーンの開始からの経過時間（秒）
    bool m_starting = false;             //!< 出発の演出の最中か
    float m_transitionSeconds = 0.0f;    //!< 出発の演出の開始からの経過時間（秒）

    //!@}
    //--------------------------------------------------------------
    //! @name プレイヤーのモデルとアニメーション
    //--------------------------------------------------------------
    //!@{

    //! プレイヤーのモデル。タイトル画面では Sword and Shield Pack のモデルを使う
    std::unique_ptr<CAnimationMesh> m_playerAnimationMesh;

    CCharacterAnimator m_playerAnimator;     //!< 受け渡しの姿勢を作る
    BoneCombMatrix m_playerBoneComb;         //!< 骨の行列の定数バッファー
    CAnimationData m_playerAnimationData;    //!< 歩きのクリップの読み込み先

    //! 画面の外へ歩いて出るときの歩きのクリップ。読み込めなかった場合は nullptr
    aiAnimation* m_playerWalkAnimation = nullptr;

    int m_playerWalkFrame = 0;    //!< 歩きのクリップのキーフレームの番号
    int m_playerWalkTick = 0;     //!< 2回に1回だけキーフレームを進めるための数

    //!@}
    //--------------------------------------------------------------
    //! @name カメラ
    //--------------------------------------------------------------
    //!@{

    Camera m_camera;    //!< テーブルの斜め前から見下ろす固定のカメラ

    //!@}
    //--------------------------------------------------------------
    //! @name プレイヤーの配置
    //--------------------------------------------------------------
    //!@{

    SRT m_playerSrt{};    //!< プレイヤーの位置、向き、拡大率

    //!@}
    //--------------------------------------------------------------
    //! @name ギルドの室内のモデル
    //--------------------------------------------------------------
    //!@{

    //! KayKit の CC0 ライセンスのモデル。メッシュと、その描画に使うレンダラーを対で持つ
    CStaticMesh m_guildFloor;
    CStaticMeshRenderer m_guildFloorRenderer;
    CStaticMesh m_guildBackWall;
    CStaticMeshRenderer m_guildBackWallRenderer;
    CStaticMesh m_guildSideWall;
    CStaticMeshRenderer m_guildSideWallRenderer;
    CStaticMesh m_guildDoorway;
    CStaticMeshRenderer m_guildDoorwayRenderer;
    CStaticMesh m_guildTable;
    CStaticMeshRenderer m_guildTableRenderer;
    CStaticMesh m_guildChair;
    CStaticMeshRenderer m_guildChairRenderer;
    CStaticMesh m_guildBanner;
    CStaticMeshRenderer m_guildBannerRenderer;
    CStaticMesh m_guildTorch;
    CStaticMeshRenderer m_guildTorchRenderer;
    CStaticMesh m_guildBarrel;
    CStaticMeshRenderer m_guildBarrelRenderer;
    CStaticMesh m_guildShelf;
    CStaticMeshRenderer m_guildShelfRenderer;
    CStaticMesh m_guildChest;
    CStaticMeshRenderer m_guildChestRenderer;

    //!@}
    //--------------------------------------------------------------
    //! @name 立体の図形で作る小物
    //--------------------------------------------------------------
    //!@{

    //! 床の下の土台。幅、高さ、奥行きの順の大きさ
    Box m_guildFoundation{ 120.0f, 0.4f, 120.0f };

    //! 奥の壁の後ろの暗い背景
    Box m_guildBackdrop{ 400.0f, 220.0f, 0.5f };

    //! 天井
    Box m_guildCeiling{ 400.0f, 0.5f, 400.0f };

    Cylinder m_sheath{ 0.42f, 7.0f };    //!< 剣の鞘。半径と高さ

    //! 契約書の紙。画像ではなく立体として描画するため、タイトルシーンの照明を受ける
    Box m_questDocument{ 5.0f, 0.40f, 6.0f };

    //! 契約書の紐
    Box m_questDocumentBand{ 0.45f, 0.46f, 4.6f };

    Sphere m_questSeal{ 0.30f };    //!< 契約書の封蝋。半径

    //!@}
    //--------------------------------------------------------------
    //! @name 描画の補助
    //--------------------------------------------------------------
    //!@{

    //  0〜1 に切り詰めた値を、両端で変化が緩やかになる3次式で 0〜1 へ変換する
    //! @param  [in] value 進み具合。範囲外の値は 0〜1 に切り詰める
    //! @return 変換した 0〜1 の値
    static float SmoothStep(float value);

    //  2点の間を線形に補間する
    //! @param  [in] from   amount が 0 のときの位置
    //! @param  [in] to     amount が 1 のときの位置
    //! @param  [in] amount 補間の割合。範囲外の値は 0〜1 に切り詰める
    //! @return 補間した位置
    static Vector3 Lerp(const Vector3& from, const Vector3& to, float amount);

    //  ギルドの室内のモデルを、ライティングありのシェーダーで描画する
    //! @param [in] renderer  描画するモデルのレンダラー
    //! @param [in] transform モデルの位置、回転、拡大率
    static void DrawStaticMesh(CStaticMeshRenderer& renderer, const SRT& transform);

    //  契約書と紐と封蝋を、テーブルの上からプレイヤーの手へ移る位置に描画する
    void DrawQuestDocument();

    //!@}
};

// シーン名 "TitleScene" で生成できるように、シーンのクラスの一覧へ登録する
REGISTER_CLASS(TitleScene)
