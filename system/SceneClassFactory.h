//----------------------------------------------------------------------------
//! @file   SceneClassFactory.h
//! @brief  シーンのクラスを名前で登録し、名前から生成するファクトリーと、自動登録のマクロ
//----------------------------------------------------------------------------
#pragma once
#include <string>
#include <memory>
#include <unordered_map>
#include <functional>
#include <cassert>
#include "IScene.h"

//============================================================================
//! シーンのクラスを名前で登録し、名前から生成するファクトリークラス
//! @detail プロセスに1つだけの実体で、IScene の派生クラスを生成する関数を名前ごとに管理します。
//!         create() に名前を渡すと、登録された関数でシーンを生成します。
//============================================================================
class SceneClassFactory {
public:
    //! IScene の派生クラスの実体を生成する関数の型
    using SceneCreatorFunc = std::function<std::unique_ptr<IScene>()>;

    //  プロセスに1つだけの実体を返す
    static SceneClassFactory& getInstance() {
        static SceneClassFactory instance;
        return instance;
    }

    //  クラスの名前と生成する関数を登録する。同じ名前は後から登録した関数で上書きする
    //! @param [in] name create() で指定する名前
    //! @param [in] func シーンの実体を生成する関数
    void registerClass(const std::string& name, SceneCreatorFunc func) {
        registry[name] = func;
    }

    //  登録された名前からシーンの実体を生成する
    //! @param  [in] name registerClass() で登録した名前
    //! @return 生成したシーン。登録されていない名前の場合は、Debug 版では assert で止まり、Release 版では nullptr
    std::unique_ptr<IScene> create(const std::string& name) {
        auto it = registry.find(name);
        if (it != registry.end()) {
            return it->second();
        }
        assert(false && "SceneClassFactory: scene class is not registered");
        return nullptr;
    }

private:
    //! クラスの名前から生成する関数を求める表
    std::unordered_map<std::string, SceneCreatorFunc> registry;
};

//! IScene の派生クラスを、クラス名を名前として SceneClassFactory へ自動で登録するマクロ
//! @param  [in] CLASSNAME 登録するクラス名
//! @detail 派生クラスのソースファイルに書くと、静的な変数の初期化で登録されます。
//!         [例] class TitleScene : public IScene { ... }; の後に REGISTER_CLASS(TitleScene); と書く
#define REGISTER_CLASS(CLASSNAME) \
    namespace { \
        struct CLASSNAME##Registrar { \
            CLASSNAME##Registrar() { \
                SceneClassFactory::getInstance().registerClass(#CLASSNAME, []() { \
                    return std::make_unique<CLASSNAME>(); \
                }); \
            } \
        }; \
        static CLASSNAME##Registrar global_##CLASSNAME##_registrar; \
    }
