//----------------------------------------------------------------------------
//! @file   TitleScene.h
//! @brief  ギルドの依頼掲示板から騎士が飛竜の討伐依頼書を取り、ギルドから出ていくタイトル画面のシーン
//----------------------------------------------------------------------------
#pragma once

#include "../system/IScene.h"
#include "../system/SceneClassFactory.h"
#include "../system/C3DShape.h"
#include "../system/GuildKnight.h"
#include "../system/GuildQuestBoard.h"
#include "../system/camera.h"

#include <array>

struct ImDrawList;

//============================================================================
//! ギルドの依頼掲示板から騎士が飛竜の討伐依頼書を取り、ギルドから出ていくタイトル画面のシーン
//! @detail 掲示板を騎士の目の高さから見せ、看板の作品名とメニューを出します。
//!         「依頼を受ける」を選ぶと、カメラが騎士の目の位置まで寄り、騎士の左手が依頼書を掲示板からはがして目の前で読みます。
//!         その後でカメラが騎士の後ろへ引き、騎士が左の壁の扉からギルドの外へ歩いて出ていきます。
//!         外の光で画面が白くなったら、竜の飛来の場面から始まるゲームシーンへ切り替えます。
//!         騎士のモデルが無い環境では、依頼書が目の前まで飛んできて受注の判が押される演出にします。
//============================================================================
class TitleScene final : public IScene
{
public:
    //--------------------------------------------------------------
    //! @name IScene の継承関数
    //--------------------------------------------------------------
    //!@{

    //  メニューの選択と決定を受け付け、依頼を受ける演出を進める
    //! @param [in] deltatime 前のフレームからの経過時間（マイクロ秒）
    void update(uint64_t deltatime) override;

    //  部屋と掲示板、騎士、動いている依頼書、メニューを描く
    //! @param [in] deltatime 前のフレームからの経過時間（マイクロ秒）。使わない
    void draw(uint64_t deltatime) override;

    //  掲示板と依頼書の画像、部屋のモデルを用意し、騎士の読み込みを始めてタイトルの曲を流す
    void init() override;

    //  掲示板の画像とモデル、騎士を解放し、デバッグ表示を戻す
    void dispose() override;

    //!@}

private:
    //--------------------------------------------------------------
    //! メニューの項目
    //--------------------------------------------------------------
    enum class MenuItem
    {
        Accept,    //!< 依頼を受けてゲームを始める
        Quit,      //!< ゲームを終了する
        Count      //!< 項目の数
    };

    //--------------------------------------------------------------
    //! @name 演出の補助
    //--------------------------------------------------------------
    //!@{

    //  0〜1 に切り詰めた値を、両端で変化が緩やかになる3次式で 0〜1 へ変換する
    //! @param  [in] value 進み具合。範囲外の値は 0〜1 に切り詰める
    //! @return 変換した 0〜1 の値
    static float SmoothStep(float value);

    //  騎士が依頼書を取って出ていく演出の、騎士の位置と姿勢、扉の開き具合を進める
    //! @param [in] deltaSeconds 前のフレームからの経過時間（秒）
    void UpdateKnight(float deltaSeconds);

    //  経過時間に合わせてカメラの位置と注視点を決める
    //! @param [in] deltaSeconds 前のフレームからの経過時間（秒）
    void UpdateCamera(float deltaSeconds);

    //  依頼書の位置と向きを求める
    //! @param  [out] brightness 依頼書の色に掛ける明るさ
    //! @return 中央の依頼書の位置と向き
    GuildQuestBoard::SheetPose CurrentSheetPose(Color& brightness) const;

    //  騎士の目の前で依頼書を読む位置と向きを返す
    GuildQuestBoard::SheetPose ReadingSheetPose() const;

    //  依頼書をつかむ点（依頼書のローカル座標）を返す
    //! @param [in] roll 依頼書を巻いた割合（0〜1）。巻ききる頃には、つかむ点を筒の軸へ移す
    Vector3 GrabPointOnSheet(float roll) const;

    //  騎士が依頼書を右の端から巻いた割合（0〜1）を返す
    float SheetRoll() const;

    //  選んだ項目を実行する
    //! @param [in] item 実行する項目
    void Decide(MenuItem item);

    //  画面を白くして外へ出る終わり方を始める。もう始まっていれば何もしない
    void BeginExit();

    //  メニューと操作の案内を描く
    //! @param [in] drawList 描画先
    void DrawMenu(ImDrawList* drawList);

    //!@}
    //--------------------------------------------------------------
    //! @name 部屋、騎士、カメラ
    //--------------------------------------------------------------
    //!@{

    GuildQuestBoard m_board;          //!< ギルドの部屋と依頼掲示板
    GuildKnight m_knight;             //!< 依頼書を取って出ていく騎士
    Camera m_camera;                  //!< 部屋を写すカメラ
    Sphere m_fallingPin{ 0.32f };     //!< 依頼書をはがしたときに落ちる画鋲

    //!@}
    //--------------------------------------------------------------
    //! @name メニューと演出の状態
    //--------------------------------------------------------------
    //!@{

    float m_timeSeconds = 0.0f;       //!< シーンの開始からの経過時間（秒）
    bool m_starting = false;          //!< 依頼を受ける演出の最中か
    bool m_useKnight = false;         //!< 騎士が依頼書を取る演出にするか。false なら依頼書が飛んでくる演出
    float m_startSeconds = 0.0f;      //!< 依頼を受ける演出の開始からの経過時間（秒）
    float m_pinSeconds = -1.0f;       //!< 画鋲が外れた時刻（演出の開始からの秒）。外れる前は負
    bool m_stampPlayed = false;       //!< 判を押す音を鳴らしたか
    float m_shakeSeconds = 0.0f;      //!< 判を押したときのカメラの揺れの残り時間（秒）
    float m_exitSeconds = -1.0f;      //!< 画面を白くし始めた時刻（演出の開始からの秒）。始める前は負
    int m_selected = 0;               //!< 選んでいるメニューの項目の番号
    float m_previousMoveY = 0.0f;     //!< 前のフレームの上下の入力。倒した瞬間だけ選択を動かすために使う

    //! メニューの項目ごとの、マウスで選べる範囲の左、上、右、下（画面の座標）。draw で更新する
    std::array<std::array<float, 4>, static_cast<size_t>(MenuItem::Count)> m_itemRects{};

    //!@}
    //--------------------------------------------------------------
    //! @name 騎士の歩きの状態
    //--------------------------------------------------------------
    //!@{

    Vector3 m_knightFeet{};           //!< 騎士の足元の位置（ワールド座標）
    float m_knightYaw = 0.0f;         //!< 騎士の向き（ラジアン）
    float m_walkBlend = 0.0f;         //!< 待機から歩きへの割合（0〜1）。実際に進む速さの、歩きの速さに対する割合と同じ
    float m_doorOpen = 0.0f;          //!< 扉の開き具合（0〜1）
    float m_pushSeconds = -1.0f;      //!< 右手で扉を押し始めてからの経過時間（秒）。押し始める前は負
    Vector3 m_followPosition{};       //!< 後ろから追うカメラの位置。歩いている間は遅れて付いていく
    Vector3 m_followLookat{};         //!< 後ろから追うカメラの注視点

    //!@}
};

// シーン名 "TitleScene" で生成できるように、シーンのクラスの一覧へ登録する
REGISTER_CLASS(TitleScene)
