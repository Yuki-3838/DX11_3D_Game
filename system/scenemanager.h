#pragma once
#include <memory>
#include <unordered_map>
#include <string>
#include <cstdint>
#include "IScene.h"
#include "noncopyable.h"

// 前方宣言
class IScene;

class SceneManager : NonCopyable{

    static inline std::unordered_map<std::string, std::unique_ptr<IScene>> m_scenes{};
    static inline std::string m_currentSceneName{};

public:
    // forceをtrueにすると、同じシーン名でも作り直す(戦いのやり直しに使う)。
    static void SetCurrentScene(std::string, bool force = false);
    static void Dispose();
    static void Init();
    static void Update(uint64_t deltatime);
    static void Draw(uint64_t deltatime);
    static IScene* GetCurrentScene();
    static const std::string& GetCurrentSceneName() { return m_currentSceneName; }

};
