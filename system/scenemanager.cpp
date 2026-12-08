//----------------------------------------------------------------------------
//! @file  scenemanager.cpp
//! @brief 名前で指定したシーンを生成して切り替え、現在のシーンの更新と描画を呼び出すクラスの実装
//----------------------------------------------------------------------------
#include    "scenemanager.h"
#include    "SceneClassFactory.h"
#include    "DebugUI.h"

//----------------------------------------------------------------------------
//! 保持しているシーンを全て破棄し、現在のシーンの名前を空にする
//----------------------------------------------------------------------------
void SceneManager::Dispose()
{
    // デバッグ表示の関数は破棄するシーンのオブジェクトを参照しているため、シーンより先に登録を消す
    DebugUI::ClearDebugFunctions();
    for (auto& s : m_scenes)
    {
        s.second->dispose();
    }

    m_scenes.clear();
    m_currentSceneName.clear();
}

//----------------------------------------------------------------------------
//! 1番目の引数のシーン名で登録されたシーンを生成し、保持していたシーンと置き換える
//----------------------------------------------------------------------------
void SceneManager::SetCurrentScene(std::string currentscenename, bool force)
{
    if (currentscenename.empty() || (!force && currentscenename == m_currentSceneName))
    {
        return;
    }

    // 新しいシーンを生成できない場合は、現在のシーンを残して切り替えない
    auto obj = SceneClassFactory::getInstance().create(currentscenename);
    if (!obj)
    {
        return;
    }

    // デバッグ表示の関数は破棄するシーンのオブジェクトを参照しているため、シーンより先に登録を消す
    DebugUI::ClearDebugFunctions();

    for (auto& scene : m_scenes)
    {
        scene.second->dispose();
    }
    m_scenes.clear();

    obj->init();
    m_currentSceneName = std::move(currentscenename);
    m_scenes.emplace(m_currentSceneName, std::move(obj));
}

//----------------------------------------------------------------------------
//! 初期化の処理はない。シーンの生成は SetCurrentScene で行う
//----------------------------------------------------------------------------
void SceneManager::Init()
{
}

//----------------------------------------------------------------------------
//! 現在のシーンを描画する。シーンを保持していない場合は何もしない
//----------------------------------------------------------------------------
void SceneManager::Draw(uint64_t deltatime)
{
    IScene* scene = GetCurrentScene();
    if (scene)
    {
        scene->draw(deltatime);
    }
}

//----------------------------------------------------------------------------
//! 現在のシーンを更新する。シーンを保持していない場合は何もしない
//----------------------------------------------------------------------------
void SceneManager::Update(uint64_t deltatime)
{
    IScene* scene = GetCurrentScene();
    if (scene)
    {
        scene->update(deltatime);
    }
}

//----------------------------------------------------------------------------
//! 現在のシーンを取得する
//----------------------------------------------------------------------------
IScene* SceneManager::GetCurrentScene()
{
    auto it = m_scenes.find(m_currentSceneName);
    return it != m_scenes.end() ? it->second.get() : nullptr;
}