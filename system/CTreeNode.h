//----------------------------------------------------------------------------
//! @file   CTreeNode.h
//! @brief  任意のデータを持つ木構造のノードのクラステンプレート
//----------------------------------------------------------------------------
#pragma once
#include <vector>
#include <memory>

//============================================================================
//! 任意のデータを持つ木構造のノード
//! @detail 子のノードは親のノードが所有し、親のノードは所有しない参照で持ちます。
//============================================================================
template <typename T>
class CTreeNode
{
public:
    T m_nodedata;                //!< ノードが持つデータ
    CTreeNode<T>* m_parent{};    //!< 親のノード。ルートは nullptr

    //! 所有する子のノード
    std::vector<std::unique_ptr<CTreeNode<T>>> m_children;

    //  子のノードを末尾へ追加し、所有を受け取る
    //! @param  [in] child 追加する子のノード
    //! @detail 子のノードの m_parent は設定しません。呼び出し側で設定します。
    void Addchild(std::unique_ptr<CTreeNode<T>> child) {

        m_children.push_back(std::move(child));
    }
};