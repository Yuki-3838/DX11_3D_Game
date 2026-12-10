//----------------------------------------------------------------------------
//! @file   EnemyPreload.h
//! @brief  敵のモデルとクリップを、前の場面(タイトル、リザルト)を見せている間に裏のスレッドで読む関数群
//! @detail Wyvern は頂点が多く、Debug 版ではモデルの読み込みに約2.7秒、クリップに約0.9秒かかります。
//!         タイトルとリザルトの画面は少なくとも数秒は出ているため、その間に読み、戦闘の開始で待たないようにします。
//!         モデルの読み込み(AssimpPerse)は共有の作業領域を使うため、ほかのモデルを読む前に Take() で受け取ります。
//----------------------------------------------------------------------------
#pragma once

#include <filesystem>
#include <fstream>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <system_error>

#include "CAnimationData.h"
#include "CAnimationMesh.h"
#include "EnemyModelProfile.h"

//--------------------------------------------------------------
//! 裏のスレッドで読んだ敵のモデルとクリップ
//! @detail 読むのは描画文脈(ID3D11DeviceContext)に触らない部分だけです(CAnimationMesh::LoadWithoutRenderResources)。
//!         描画の準備(InitRenderResources)は、受け取った側がメインスレッドで行います。
//--------------------------------------------------------------
struct EnemyPreloadData
{
    const EnemyModelProfile* profile = nullptr;    //!< モデルの設定

    //! 描画の準備はまだ済んでいない。受け取った側で InitRenderResources を呼ぶ
    std::unique_ptr<CAnimationMesh> mesh;

    //! LoadEnemyClips() で決めた名前でクリップが入っている
    std::unique_ptr<CAnimationData> clips;
};

namespace EnemyPreload
{
    //  モデルの設定にあるクリップを決まった名前で読む
    //! @param  [out] clips   読んだクリップを入れる先
    //! @param  [in]  profile 敵のモデルの設定
    //! @detail CAnimationData は読み込みに失敗すると assert で止まるため、ファイルが無いクリップは読みません。
    inline void LoadEnemyClips(CAnimationData& clips, const EnemyModelProfile& profile)
    {
        const auto load = [&clips](const std::string& path, const char* name)
        {
            std::error_code error;
            if (!path.empty() && std::filesystem::exists(path, error))
                clips.LoadAnimation(path, name);
        };
        load(profile.idleClip, "idle");
        load(profile.walkClip, "walk");
        load(profile.runClip, "run");
        load(profile.attackClip, "attack");
        load(profile.dieClip, "die");
        load(profile.flyClip, "fly");
        load(profile.slamClip.clipFile, "attack_slam");
        load(profile.biteClip.clipFile, "attack_bite");
        load(profile.sweepClip.clipFile, "attack_sweep");
        load(profile.roarClip, "roar");
        load(profile.turnLeftClip, "turn_left");
        load(profile.turnRightClip, "turn_right");
        load(profile.tailSpinLeftClip, "tail_spin_left");
        load(profile.tailSpinRightClip, "tail_spin_right");
        load(profile.damageClip, "damage");
        load(profile.threatClip, "threat");
        load(profile.weakWalkClip, "weak_walk");
    }

    //  モデルとクリップを今のスレッドで読んで返す
    //! @param  [in] profile 敵のモデルの設定
    //! @return 読んだモデルとクリップ
    //! @detail モデルとクリップは互いに使わないため、クリップは別のスレッドで同時に読みます。
    //!         保存ファイル(cache/)の無い初回は、順に読むと Debug 版でモデル約2.1秒、クリップ16本で約2.4秒かかります。
    //!         クリップは CAnimationData で1つずつ専用の Assimp::Importer を使って読むため、
    //!         LoadMutex で守られたモデルの読み込みと同時に動かせます。
    inline std::unique_ptr<EnemyPreloadData> LoadNow(const EnemyModelProfile& profile)
    {
        auto data = std::make_unique<EnemyPreloadData>();
        data->profile = &profile;
        data->clips = std::make_unique<CAnimationData>();
        CAnimationData& clips = *data->clips;
        std::future<void> clipsLoaded = std::async(std::launch::async, [&clips, &profile]() {
            LoadEnemyClips(clips, profile);
        });
        data->mesh = std::make_unique<CAnimationMesh>();
        data->mesh->LoadWithoutRenderResources(profile.meshPath, profile.textureDirectory);
        clipsLoaded.get();
        return data;
    }

    //  Pending() の読み書きを守る排他を返す
    inline std::mutex& Mutex()
    {
        static std::mutex mutex;
        return mutex;
    }

    //  裏で読んでいる結果を返す。読んでいない間は無効な future
    inline std::future<std::unique_ptr<EnemyPreloadData>>& Pending()
    {
        static std::future<std::unique_ptr<EnemyPreloadData>> pending;
        return pending;
    }

    //  裏で読み始める。読みかけのものか、受け取られていないものがあれば何もしない
    //! @param [in] profile 読む敵のモデルの設定。読み終えるまで破棄しない
    inline void Start(const EnemyModelProfile& profile)
    {
        std::lock_guard<std::mutex> lock(Mutex());
        if (Pending().valid())
            return;
        const EnemyModelProfile* target = &profile;
        Pending() = std::async(std::launch::async, [target]() { return LoadNow(*target); });
    }

    //  次の戦いで使うモデルを裏で読み始める
    //! @detail モデルは dev_settings.ini の enemy_model で選び、指定が無ければ wyvern を使います。
    //!         その場面のモデルを読み終えた後に呼びます。
    inline void StartForNextBattle()
    {
        std::string requested;
        std::ifstream input("dev_settings.ini");
        std::string line;
        while (std::getline(input, line))
        {
            if (line.rfind("enemy_model=", 0) != 0)
                continue;
            // "enemy_model=" の12文字の後ろを値とし、行末の改行と空白を取り除く
            requested = line.substr(12);
            while (!requested.empty() &&
                (requested.back() == '\r' || requested.back() == ' ' || requested.back() == '\t'))
                requested.pop_back();
            break;
        }
        Start(SelectEnemyModelProfile(requested.empty() ? "wyvern" : requested));
    }

    //  読んでおいたものを受け取る。読みかけなら終わるまで待つ
    //! @param  [in] profile 使う敵のモデルの設定
    //! @return 読んだモデルとクリップ。読んでいない場合か、別のモデルを読んでいた場合は nullptr で、呼び出し側でその場で読む
    inline std::unique_ptr<EnemyPreloadData> Take(const EnemyModelProfile& profile)
    {
        std::lock_guard<std::mutex> lock(Mutex());
        if (!Pending().valid())
            return nullptr;
        std::unique_ptr<EnemyPreloadData> data = Pending().get();
        if (!data || data->profile != &profile)
            return nullptr;
        return data;
    }

    //  読みかけのものは終わるまで待ち、受け取られていないものと一緒に捨てる
    //! @detail 描画のデバイスを解放する前に呼びます。裏の読み込みはテクスチャの作成に描画のデバイスを使うため、
    //!         先読みの途中でゲームを閉じると、解放した後のデバイスを使って読み取りアクセス違反になります。
    inline void Discard()
    {
        std::lock_guard<std::mutex> lock(Mutex());
        if (Pending().valid())
            Pending().get();
    }
}    // namespace EnemyPreload
