//----------------------------------------------------------------------------
//! @file   GuildKnight.h
//! @brief  タイトル画面で依頼書を取ってギルドから出ていく騎士の、読み込み、姿勢の計算、描画
//----------------------------------------------------------------------------
#pragma once

#include "BoneCombMatrix.h"
#include "CAnimationData.h"
#include "CAnimationMesh.h"
#include "renderer.h"

#include <future>
#include <memory>
#include <string>
#include <vector>

//============================================================================
//! タイトル画面で依頼書を取ってギルドから出ていく騎士
//! @detail 戦闘と同じ騎士のモデルを、待機と素手の歩きのクリップで動かします。
//!         クリップの骨の平行移動は使わず回転だけを使うため、その場で足踏みし、位置は SetPlacement で動かします。
//!         左腕は2ボーンの IK で、指の付け根を指定の位置へ伸ばします。
//!         ギルドの中では剣を持たせないため、右手の剣の骨を縮めて剣を隠します。
//============================================================================
class GuildKnight
{
public:
    //--------------------------------------------------------------
    //! @name 読み込みと解放
    //--------------------------------------------------------------
    //!@{

    //  モデルとクリップの読み込みを裏のスレッドで始める
    void StartLoading();

    //  読み込みが終わっていれば描画の準備を済ませ、使える状態かを返す
    //! @retval true  描画できる
    //! @retval false まだ読み込んでいる、または読み込みに失敗した
    //! @detail 描画の準備はデバイスコンテキストを使うため、メインスレッドで呼びます。
    bool IsReady();

    //  読み込みに失敗したか、騎士のモデルが置いていないかを返す
    bool HasFailed() const { return m_failed; }

    //  読み込みを待ってからモデルを解放する
    void Dispose();

    //!@}
    //--------------------------------------------------------------
    //! @name 毎フレームの処理
    //--------------------------------------------------------------
    //!@{

    //  足元の位置と向きを決める
    //! @param [in] feet 足元の位置（ワールド座標）
    //! @param [in] yaw  向き（ラジアン）。0 で +Z、PI/2 で +X を向く
    void SetPlacement(const Vector3& feet, float yaw);

    //  クリップを進めて姿勢を作る
    //! @param [in] deltaSeconds 前のフレームからの経過時間（秒）
    //! @param [in] walkBlend    待機から歩きへの割合（0〜1）
    void UpdatePose(float deltaSeconds, float walkBlend);

    //--------------------------------------------------------------
    //! 手を向ける向き。どちらもワールド座標の向き
    //--------------------------------------------------------------
    struct HandAim
    {
        Vector3 finger{ 0.0f, 1.0f, 0.0f };    //!< 手首から指の付け根へ向かう向き
        Vector3 palm{ 1.0f, 0.0f, 0.0f };      //!< 手のひらが向く向き
    };

    //  左手の指の付け根を目標の位置へ伸ばす。UpdatePose の後に呼ぶ
    //! @param [in] target 目標の位置（ワールド座標）
    //! @param [in] weight クリップの手の位置から目標へ寄せる割合（0〜1）。手の向きも同じ割合で aim へ寄せる
    //! @param [in] aim    手を向ける向き
    void ReachLeftHand(const Vector3& target, float weight, const HandAim& aim);

    //  右手の指の付け根を目標の位置へ伸ばす。UpdatePose の後に呼ぶ
    //! @param [in] target 目標の位置（ワールド座標）
    //! @param [in] weight クリップの手の位置から目標へ寄せる割合（0〜1）
    void ReachRightHand(const Vector3& target, float weight);

    //  左手の指を曲げて握らせる。ReachLeftHand の後に呼ぶ
    //! @param [in] amount    握る割合（0〜1）。0 ならクリップの指の形のまま
    //! @param [in] thumbWrap 親指を筒の外から指の上へ掛ける割合（0〜1）。0 なら紙を押さえる浅い曲げのまま
    void GripLeftHand(float amount, float thumbWrap = 0.0f);

    //  騎士を描く
    //! @param [in] light 騎士の周りの明るさと色。部屋の松明と扉の外の光を合わせたもの
    void Draw(const Color& light);

    //!@}
    //--------------------------------------------------------------
    //! @name 位置の取得
    //--------------------------------------------------------------
    //!@{

    //  左手の指の付け根の位置（ワールド座標）を返す
    Vector3 GetLeftHandPosition() const;

    //  握った左手の、指で囲んだ穴の中心と、穴の通る向きを返す
    //! @param [out] center 穴の中心（ワールド座標）
    //! @param [out] axis   穴の通る向きの単位ベクトル。小指の側から人差し指の側へ向く
    //! @detail 4本の指の3つの関節の位置の平均から、籠手の指の太さの半分ほど手のひらの側へ寄せた位置を穴の中心とします。丸めた依頼書を拳に通すときに使います。
    void GetLeftGrip(Vector3& center, Vector3& axis) const;

    //  両目の間の位置（ワールド座標）を返す。兜の内側から外を見るカメラの位置に使う
    Vector3 GetEyePosition() const;

    //  向いている向きの単位ベクトルを返す
    Vector3 GetForward() const;

    //  歩きのクリップを等倍で再生したときの、足が滑らない歩く速さ（ワールドの単位/秒）
    static constexpr float WALK_SPEED = 9.0f;

    //!@}

private:
    //  腕の指の付け根を目標の位置へ伸ばす
    //! @param [in] arm    腕の IK の骨
    //! @param [in] target 目標の位置（ワールド座標）
    //! @param [in] weight クリップの手の位置から目標へ寄せる割合（0〜1）
    //! @param [in] elbowDirection 肘を向ける向き（モデル空間）。nullptr ならクリップの姿勢で肘が曲がっていた側のまま。
    //!                            aim が無いときは、手の向きを肩から目標へ向かう線に揃える
    //! @param [in] pinkyBone 小指の付け根の骨。手のひらの向きを求めるのに使う
    //! @param [in] aim       手を向ける向き。nullptr なら上の決め方
    void ReachHand(const CAnimationMesh::LegIKChain& arm, const Vector3& target, float weight,
        const Vector3* elbowDirection, const char* pinkyBone, const HandAim* aim);

    //  骨の位置をモデル空間からワールド座標へ変換する
    //! @param  [in] boneName 骨の名前
    //! @return 骨の位置（ワールド座標）。骨が無い場合は足元
    Vector3 BoneWorldPosition(const char* boneName) const;

    //  足元の位置と向きからワールド行列を作る
    Matrix4x4 WorldMatrix() const;

    //--------------------------------------------------------------
    //! @name 読み込んだもの
    //--------------------------------------------------------------
    //!@{

    std::unique_ptr<CAnimationMesh> m_mesh;     //!< 騎士のモデル
    CAnimationData m_clips;                     //!< 待機と歩きのクリップ
    aiAnimation* m_idleClip = nullptr;          //!< 待機のクリップ
    aiAnimation* m_walkClip = nullptr;          //!< 素手の歩きのクリップ
    BoneCombMatrix m_boneComb;                  //!< 骨の行列と、頂点シェーダーへ渡す定数バッファー
    std::future<bool> m_loading;                //!< 裏のスレッドの読み込み。結果は読み込めたか
    bool m_ready = false;                       //!< 描画の準備まで済んだか
    bool m_failed = false;                      //!< 読み込みに失敗したか

    //!@}
    //--------------------------------------------------------------
    //! @name 姿勢と配置
    //--------------------------------------------------------------
    //!@{

    Vector3 m_feet{};                   //!< 足元の位置（ワールド座標）
    float m_yaw = 0.0f;                 //!< 向き（ラジアン）
    std::vector<std::string> m_poseBones;   //!< クリップから回転を取り出す骨の名前。剣の骨は除く
    float m_idleSeconds = 0.0f;         //!< 待機のクリップの再生位置（秒）
    float m_walkSeconds = 0.0f;         //!< 歩きのクリップの再生位置（秒）
    float m_modelScale = 0.082f;        //!< モデルの拡大率。戦闘の騎士と同じ

    //!@}
    //--------------------------------------------------------------
    //! @name マントの揺れ
    //--------------------------------------------------------------
    //!@{

    //! マントの関節1つの角度と、角度の変わる速さ
    struct CloakJoint
    {
        float lift = 0.0f;         //!< 下の部分を後ろへ持ち上げる角度（ラジアン）
        float liftSpeed = 0.0f;    //!< lift の変わる速さ（ラジアン/秒）
        float sway = 0.0f;         //!< 下の部分を横へ振る角度（ラジアン）
        float swaySpeed = 0.0f;    //!< sway の変わる速さ（ラジアン/秒）
    };

    //  歩く速さと向きの変わり方から、マントの関節の角度を進める
    //! @param [in] deltaSeconds 前の更新からの時間（秒）
    void UpdateCloak(float deltaSeconds);

    std::vector<CloakJoint> m_cloak;        //!< マントの関節。付け根から下へ並べる。空ならマントを揺らさない
    Vector3 m_previousFeet{};               //!< 前の更新の足元の位置。歩く速さを求めるのに使う
    float m_previousYaw = 0.0f;             //!< 前の更新の向き。向きの変わる速さを求めるのに使う
    float m_previousSpeed = 0.0f;           //!< 前の更新の、前へ進む速さ（ワールドの単位/秒）
    bool m_hasPreviousPlacement = false;    //!< 前の更新の位置と向きを持っているか
    float m_cloakSeconds = 0.0f;            //!< マントのはためきの位相に使う経過時間（秒）

    //!@}
};
