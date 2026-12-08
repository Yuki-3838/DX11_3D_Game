//----------------------------------------------------------------------------
//! @file   CAnimationData.h
//! @brief  モーションのファイルからアニメーションだけを取り出し、モーション名で保持するクラス
//----------------------------------------------------------------------------
#pragma once

#include <memory>
#include <string>
#include <vector>
#include    <assimp\Importer.hpp>
#include    <assimp\scene.h>
#include    <assimp\postprocess.h>
#include    <assimp/cimport.h>
#include    <unordered_map>
#include    "NonCopyable.h"

//============================================================================
//! モーションのファイルからアニメーション (aiAnimation) だけを取り出し、モーション名で保持するクラス
//! @detail Assimp でモーションの FBX を読むと、使わない頂点やテクスチャの情報まで読み込まれ、
//!         Debug ビルドでは1ファイルあたり約 0.1 秒かかります。アニメーションだけを複製して保持し、
//!         ModelCache の保存ファイルにも書き出すため、2回目以降は Assimp を通さずに読み込めます。
//============================================================================
class CAnimationData : NonCopyable{
    //! モーション名ごとの、そのファイルに入っていたアニメーション。1つのファイルに複数入っている場合がある
    std::unordered_map<std::string, std::vector<aiAnimation*>> m_Animation;

    //! 読み込んだアニメーションの所有者。同じ名前で読み直しても、前のアニメーションを使っている途中の処理が
    //! あるため (攻撃のタイムラインエディターでのクリップの差し替えなど)、このオブジェクトが破棄されるまで解放しない
    std::vector<std::unique_ptr<aiAnimation>> m_ownedAnimations;
public:
    //  ファイルからアニメーションを読み込み、name に対応付ける。同じ name の既存の対応付けは置き換える
    //! @param  [in] filename モーションのファイルのパス
    //! @param  [in] name     GetAnimation と HasAnimation に渡すモーション名
    //! @retval true  アニメーションを1つ以上読み込んだ
    //! @retval false ファイルを読み込めなかった、またはアニメーションが入っていなかった
    bool LoadAnimation(const std::string& filename, const std::string& name);

    //  モーション名と、そのファイル内での番号からアニメーションを返す
    //! @param  [in] name LoadAnimation で指定したモーション名
    //! @param  [in] idx  ファイル内のアニメーションの番号。0 から始まる
    //! @retval nullptr 名前が読み込まれていない、または番号が範囲外
    aiAnimation* GetAnimation(const char* name, int idx);

    //  モーション名のアニメーションが1つ以上読み込まれているかを調べる
    //! @param  [in] name LoadAnimation で指定したモーション名
    //! @retval true  読み込み済み
    //! @retval false 未読み込み、または読み込みに失敗した
    bool HasAnimation(const std::string& name) const
    {
        const auto it = m_Animation.find(name);
        return it != m_Animation.end() && !it->second.empty();
    }
};
