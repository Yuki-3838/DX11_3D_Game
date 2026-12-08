//----------------------------------------------------------------------------
//! @file   CAnimationData.cpp
//! @brief  モーションのファイルからアニメーションだけを取り出し、モーション名で保持するクラス
//! @detail Assimp で読み込んだアニメーションも一度 ModelCache の形式へ書き出してから読み戻して保持します。
//!         保存ファイルを使わない場合も同じ読み戻しの処理を通るため、書き出しと読み戻しの対応が毎回確かめられます。
//----------------------------------------------------------------------------
#include    <cassert>
#include    <iostream>
#include    "CAnimationData.h"
#include    "ModelCache.h"

namespace
{

    //----------------------------------------------------------------------------
    //! 保存ファイルの見出しに書く、値の型の大きさの並び
    //! @return ai_real と double の大きさ (バイト)
    //! @detail ビルド設定で ai_real の大きさが変わった場合に、形式の合わない保存ファイルを読まないために使います。
    //----------------------------------------------------------------------------
    std::vector<uint32_t> ClipCacheLayout()
    {
        return {
            static_cast<uint32_t>(sizeof(ai_real)),
            static_cast<uint32_t>(sizeof(double)) };
    }

    //----------------------------------------------------------------------------
    //! 3要素のベクトルを x、y、z の順に書き出す
    //! @param [in] writer 書き出し先
    //! @param [in] value  書き出すベクトル
    //----------------------------------------------------------------------------
    void WriteVector(ModelCache::Writer& writer, const aiVector3D& value)
    {
        writer.Pod(value.x);
        writer.Pod(value.y);
        writer.Pod(value.z);
    }

    //----------------------------------------------------------------------------
    //! WriteVector で書き出したベクトルを読み出す
    //! @param  [in] reader 読み出し元
    //! @return x、y、z の順に読み出したベクトル
    //----------------------------------------------------------------------------
    aiVector3D ReadVector(ModelCache::Reader& reader)
    {
        aiVector3D value;
        value.x = reader.Pod<ai_real>();
        value.y = reader.Pod<ai_real>();
        value.z = reader.Pod<ai_real>();
        return value;
    }

    //----------------------------------------------------------------------------
    //! シーンに入っている全アニメーションを、ReadAnimations で読み戻せる形式で書き出す
    //! @param  [in] writer 書き出し先
    //! @param  [in] scene  Assimp で読み込んだシーン
    //! @detail 保存ファイルの本体と、Assimp で読み込んだ直後の複製の両方で同じ形式を使います。
    //----------------------------------------------------------------------------
    void WriteAnimations(ModelCache::Writer& writer, const aiScene& scene)
    {
        writer.U32(scene.mNumAnimations);
        for (unsigned int a = 0; a < scene.mNumAnimations; ++a)
        {
            const aiAnimation& animation = *scene.mAnimations[a];
            writer.String(animation.mName.C_Str());
            writer.Pod(animation.mDuration);
            writer.Pod(animation.mTicksPerSecond);
            writer.U32(animation.mNumChannels);
            for (unsigned int c = 0; c < animation.mNumChannels; ++c)
            {
                const aiNodeAnim& channel = *animation.mChannels[c];
                writer.String(channel.mNodeName.C_Str());
                writer.U32(static_cast<uint32_t>(channel.mPreState));
                writer.U32(static_cast<uint32_t>(channel.mPostState));
                writer.U32(channel.mNumPositionKeys);
                for (unsigned int k = 0; k < channel.mNumPositionKeys; ++k)
                {
                    writer.Pod(channel.mPositionKeys[k].mTime);
                    WriteVector(writer, channel.mPositionKeys[k].mValue);
                }
                writer.U32(channel.mNumRotationKeys);
                for (unsigned int k = 0; k < channel.mNumRotationKeys; ++k)
                {
                    const aiQuaternion& q = channel.mRotationKeys[k].mValue;
                    writer.Pod(channel.mRotationKeys[k].mTime);
                    writer.Pod(q.w);
                    writer.Pod(q.x);
                    writer.Pod(q.y);
                    writer.Pod(q.z);
                }
                writer.U32(channel.mNumScalingKeys);
                for (unsigned int k = 0; k < channel.mNumScalingKeys; ++k)
                {
                    writer.Pod(channel.mScalingKeys[k].mTime);
                    WriteVector(writer, channel.mScalingKeys[k].mValue);
                }
            }
        }
    }

    //----------------------------------------------------------------------------
    //! WriteAnimations で書き出したデータから aiAnimation を作り直す
    //! @param  [in]  reader 読み出し元
    //! @param  [out] out    作り直したアニメーションの追加先
    //! @retval true  最後まで読み出せた
    //! @retval false データが途中で切れている、または個数が上限を超えている
    //! @detail メッシュのアニメーション (mMeshChannels) は使わないため、書き出しも作り直しもしません。
    //----------------------------------------------------------------------------
    bool ReadAnimations(ModelCache::Reader& reader, std::vector<std::unique_ptr<aiAnimation>>& out)
    {
        const uint32_t animationCount = reader.U32();
        for (uint32_t a = 0; a < animationCount && reader.Ok(); ++a)
        {
            auto animation = std::make_unique<aiAnimation>();
            animation->mName.Set(reader.String());
            animation->mDuration = reader.Pod<double>();
            animation->mTicksPerSecond = reader.Pod<double>();
            const uint32_t channelCount = reader.U32();
            // 壊れた保存ファイルの個数をそのまま使って巨大な領域を確保しないように、個数に上限を設ける
            if (!reader.Ok() || channelCount > 100000)
                return false;
            if (channelCount > 0)
            {
                animation->mChannels = new aiNodeAnim * [channelCount] {};
                animation->mNumChannels = channelCount;
            }
            for (uint32_t c = 0; c < channelCount && reader.Ok(); ++c)
            {
                aiNodeAnim* channel = new aiNodeAnim();
                animation->mChannels[c] = channel;
                channel->mNodeName.Set(reader.String());
                channel->mPreState = static_cast<aiAnimBehaviour>(reader.U32());
                channel->mPostState = static_cast<aiAnimBehaviour>(reader.U32());

                const uint32_t positionCount = reader.U32();
                if (!reader.Ok() || positionCount > 10000000)
                    return false;
                channel->mPositionKeys = positionCount > 0 ? new aiVectorKey[positionCount] : nullptr;
                channel->mNumPositionKeys = positionCount;
                for (uint32_t k = 0; k < positionCount; ++k)
                {
                    channel->mPositionKeys[k].mTime = reader.Pod<double>();
                    channel->mPositionKeys[k].mValue = ReadVector(reader);
                }

                const uint32_t rotationCount = reader.U32();
                if (!reader.Ok() || rotationCount > 10000000)
                    return false;
                channel->mRotationKeys = rotationCount > 0 ? new aiQuatKey[rotationCount] : nullptr;
                channel->mNumRotationKeys = rotationCount;
                for (uint32_t k = 0; k < rotationCount; ++k)
                {
                    channel->mRotationKeys[k].mTime = reader.Pod<double>();
                    aiQuaternion& q = channel->mRotationKeys[k].mValue;
                    q.w = reader.Pod<ai_real>();
                    q.x = reader.Pod<ai_real>();
                    q.y = reader.Pod<ai_real>();
                    q.z = reader.Pod<ai_real>();
                }

                const uint32_t scalingCount = reader.U32();
                if (!reader.Ok() || scalingCount > 10000000)
                    return false;
                channel->mScalingKeys = scalingCount > 0 ? new aiVectorKey[scalingCount] : nullptr;
                channel->mNumScalingKeys = scalingCount;
                for (uint32_t k = 0; k < scalingCount; ++k)
                {
                    channel->mScalingKeys[k].mTime = reader.Pod<double>();
                    channel->mScalingKeys[k].mValue = ReadVector(reader);
                }
            }
            out.push_back(std::move(animation));
        }
        return reader.Ok();
    }
}    // namespace

//----------------------------------------------------------------------------
//! ファイルからアニメーションを読み込み、name に対応付ける。同じ name の既存の対応付けは置き換える
//----------------------------------------------------------------------------
bool CAnimationData::LoadAnimation(const std::string& filename, const std::string& name)
{
    std::vector<std::unique_ptr<aiAnimation>> animations;

    // 元のファイルが変わっていない保存ファイルがあれば、Assimp を通さずにそこから読み込む
    ModelCache::Header header;
    const bool useCache = ModelCache::Enabled() &&
        ModelCache::MakeHeader("clip", filename, std::string(), ClipCacheLayout(), header);
    const std::filesystem::path cachePath = useCache
        ? ModelCache::PathFor(header.kind, filename, std::string())
        : std::filesystem::path();
    bool loaded = false;
    if (useCache)
    {
        ModelCache::Reader reader;
        loaded = reader.Open(cachePath) && ModelCache::ReadAndCheckHeader(reader, header) &&
            ReadAnimations(reader, animations) && reader.AtEnd();
        if (!loaded)
            animations.clear();
    }

    if (!loaded)
    {
        Assimp::Importer importer;
        const aiScene* scene = importer.ReadFile(filename.c_str(), aiProcess_ConvertToLeftHanded);
        if (scene == nullptr)
        {
            std::cout << " animation load error " << filename << " " << importer.GetErrorString() << std::endl;
            m_Animation[name].clear();
            assert(scene != nullptr);
            return false;
        }
        // アニメーションだけを書き出してから読み戻して保持し、Assimp のシーンはこのブロックを抜けるときに importer と一緒に破棄される
        // 保存ファイルを使わない場合も同じ処理を通るため、保存ファイルの書き出しと読み戻しの対応が毎回確かめられる
        ModelCache::Writer writer;
        if (useCache)
            ModelCache::WriteHeader(writer, header);
        const size_t bodyStart = writer.Size();
        WriteAnimations(writer, *scene);
        ModelCache::Reader reader;
        reader.Assign(writer.Data() + bodyStart, writer.Size() - bodyStart);
        if (!ReadAnimations(reader, animations) || !reader.AtEnd())
        {
            std::cout << " animation copy error " << filename << std::endl;
            animations.clear();
        }
        else if (useCache && writer.SaveTo(cachePath))
        {
            std::cout << "[ModelCache] saved " << cachePath.string() << std::endl;
        }
    }

    std::vector<aiAnimation*>& entry = m_Animation[name];
    entry.clear();
    for (auto& animation : animations)
    {
        entry.push_back(animation.get());
        m_ownedAnimations.push_back(std::move(animation));
    }
    return !entry.empty();
}

//----------------------------------------------------------------------------
//! モーション名と、そのファイル内での番号からアニメーションを返す
//----------------------------------------------------------------------------
aiAnimation* CAnimationData::GetAnimation(const char* name, int idx) {
    const auto it = m_Animation.find(name);
    if (it == m_Animation.end() || idx < 0 || static_cast<size_t>(idx) >= it->second.size())
    {
        std::cout << " animation not found " << name << " index " << idx << std::endl;
        return nullptr;
    }

    return it->second[idx];
}
