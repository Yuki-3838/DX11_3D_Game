//----------------------------------------------------------------------------
//! @file  GameFlow.h
//! @brief タイトル・ゲーム本編・リザルトの間で受け渡す、場面の進行の状態と合図
//----------------------------------------------------------------------------
#pragma once

#include <string>
#include <utility>

namespace GameFlow
{
    //--------------------------------------------------------------
    //! 戦いの決着の結果
    //--------------------------------------------------------------
    enum class Result
    {
        Victory,
        Defeat
    };

    //============================================================================
    //! @name 場面の進行を制御する状態
    //============================================================================
    //!@{

    //! 直前の戦いの結果。リザルトの場面で読み出す
    inline Result lastResult = Result::Defeat;

    //! 直前の戦いで、登場の演出が終わってから決着がつくまでの時間（秒）。一時停止の間の時間を含まない
    //! リザルトの場面で、依頼書へ書き込む時間として読み出す
    inline float lastHuntSeconds = 0.0f;

    //! 次に切り替える場面の名前。空の場合は切り替えの要求がない
    inline std::string requestedScene{};

    //! true の場合はタイトル → ゲーム本編 → リザルト → タイトルの順に進む
    //! false の場合はゲーム本編だけを動かし、決着がついたら同じ戦いをやり直す。動きや手触りを続けて確かめるときに、毎回タイトルへ戻らないようにするための設定
    //! 起動時に dev_settings.ini の gameloop の値で設定し、デバッグ表示からも切り替えられる
    inline bool useGameLoop = true;

    //! ゲーム本編だけを動かしているときに、決着の後で戦いをやり直す合図
    inline bool restartRequested = false;

    //! true の場合、起動してゲーム本編に入ったときに攻撃のタイムラインエディター (F6) を開く。起動引数 --timeline で true にする
    //! 最初の1回だけ使い、使ったら false に戻す。やり直しのたびに開き直さないようにするため
    inline bool openAttackTimelineOnStart = false;

    //! true の場合、タイトルとリザルトをボタンの入力なしで自動で進める。起動時に dev_settings.ini の auto_start=1 で true にする
    //! 調整と撮影のときに、外からキー入力を送らずにタイトルからの一連の流れを通すための設定
    inline bool autoStart = false;

    //! true の場合、F4 (デバッグ表示) と F6 (攻撃のタイムラインエディター) のキーを受け付ける
    //! Debug ビルドでは常に true。Release ビルドでは起動引数 --debug・--timeline か dev_settings.ini の devmode=1 のときだけ true にし、提出用の実行ファイルで ImGui の画面が開かないようにする
    inline bool developerKeysEnabled = false;

    //! 次にゲーム本編へ入るときに、飛来の場面 (ローディング画面) を流す合図
    //! タイトルとリザルトから入るときに true にし、使ったら false に戻す
    //! ゲーム本編だけを動かしているとき (gameloop=0、F1) は true にしないため、調整のたびに飛来の場面を待たずに済む
    inline bool flightIntroRequested = false;

    //!@}

    //  次にゲーム本編へ入るときに、飛来の場面を流すように要求する
    inline void RequestFlightIntro()
    {
        flightIntroRequested = true;
    }

    //  飛来の場面の要求を受け取り、要求を取り下げる
    //! @retval true  飛来の場面を流す
    //! @retval false 飛来の場面を流さない
    inline bool ConsumeFlightIntroRequest()
    {
        const bool result = flightIntroRequested;
        flightIntroRequested = false;
        return result;
    }

    inline void SetResult(Result result)
    {
        lastResult = result;
    }

    inline Result GetResult()
    {
        return lastResult;
    }

    //  決着までにかかった時間を記録する
    //! @param [in] seconds 登場の演出が終わってから決着がつくまでの時間（秒）
    inline void SetHuntSeconds(float seconds)
    {
        lastHuntSeconds = seconds;
    }

    //  直前の戦いで、決着までにかかった時間（秒）を返す
    inline float GetHuntSeconds()
    {
        return lastHuntSeconds;
    }

    //  次に切り替える場面を要求する
    //! @param [in] sceneName 切り替え先の場面の名前
    inline void RequestScene(std::string sceneName)
    {
        requestedScene = std::move(sceneName);
    }

    //  場面の切り替えの要求を受け取り、要求を取り下げる
    //! @return 切り替え先の場面の名前。要求がない場合は空
    inline std::string ConsumeRequestedScene()
    {
        std::string result = std::move(requestedScene);
        requestedScene.clear();
        return result;
    }

    //  決着の後で戦いをやり直すように要求する
    inline void RequestRestart()
    {
        restartRequested = true;
    }

    //  戦いのやり直しの要求を受け取り、要求を取り下げる
    //! @retval true  戦いをやり直す
    //! @retval false 戦いをやり直さない
    inline bool ConsumeRestart()
    {
        const bool result = restartRequested;
        restartRequested = false;
        return result;
    }
}    // namespace GameFlow
