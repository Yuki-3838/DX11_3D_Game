//----------------------------------------------------------------------------
//! @file   CAnimationMesh.h
//! @brief  ボーンで変形するスキンメッシュと、クリップの再生・合成、脚の IK、手に持つ剣、スキニング後の頂点による接地の計算
//----------------------------------------------------------------------------
#pragma once

#include "transform.h"
#include "CStaticMesh.h"
#include "AssimpPerse.h"
#include "CAnimationData.h"
#include "CTreeNode.h"  
#include "renderer.h"
#include "BoneCombMatrix.h"
#include "CMeshRenderer.h"
#include "CMaterial.h"
#include "CStaticMeshRenderer.h"
#include "CharacterModelProfile.h"
#include <vector>

//============================================================================
//! ボーンで変形するスキンメッシュ
//! @detail ボーンの行列は行ベクトルの規約です。各ボーンのモデル空間の行列は、ローカル行列 × 親のモデル空間の行列で求めます。
//!         クリップの姿勢を適用する関数は、定数バッファーへ書き込む前の行列の配列 (BoneCombMatrix::ConstantBufferMemory) まで更新します。
//============================================================================
class CAnimationMesh : public CStaticMesh
{
protected:
    //--------------------------------------------------------------
    //! @name 骨格とクリップの状態
    //--------------------------------------------------------------
    //!@{

    //! キーはボーン名。ローカル行列 (AnimationMatrix) と、定数バッファーへ書き込むボーンコンビネーション行列 (Matrix) を持つ
    std::unordered_map<std::string, BONE> m_BoneDictionary{};

    aiAnimation* m_CurrentAnimation{};    //!< Update で再生するクリップ

    //! ノードの名前の親子関係。ボーンの行列を親から子へ順に求めるのに使う
    CTreeNode<std::string>  m_AssimpNodeNameTree{};

    //! 休止姿勢の各ノードのローカル行列。キーはノード名
    std::unordered_map<std::string, Matrix4x4> m_RestLocalMatrices{};

    //! 休止姿勢の各ノードのモデル空間の行列。キーはノード名
    std::unordered_map<std::string, Matrix4x4> m_RestGlobalMatrices{};

    //! 今の姿勢の各ボーンのモデル空間の行列。キーはボーン名。骨の位置の取得と IK に使う
    std::unordered_map<std::string, Matrix4x4> m_DebugBoneMatrices{};

    //--------------------------------------------------------------
    //! AddBoneLocalRotations で加えた回転の控え
    //! @detail クリップの適用では、再生中のクリップにキーがある骨しか AnimationMatrix が書き換えられません。
    //!         キーがない骨 (たとえば dragon_idle.dae の neck2) へ回転を加え続けると、毎フレーム積み重なって骨が折れ曲がります。
    //!         加える前の行列を控えておき、クリップの適用で書き換えられていなければ、次に加える前に元へ戻します。
    //--------------------------------------------------------------
    struct LayeredBoneRotation
    {
        Matrix4x4 beforeLayer{};    //!< 加える前の AnimationMatrix
        Matrix4x4 afterLayer{};     //!< 加えた直後の AnimationMatrix。書き換えられたかの判定に使う
    };

    //! キーはボーン名。前の AddBoneLocalRotations で回転を加えたボーンだけを持つ
    std::unordered_map<std::string, LayeredBoneRotation> m_LayeredBoneRotations{};

    //! 直前に骨へ適用したクリップの姿勢。GetLastSampledPose で返す
    std::unordered_map<std::string, SRTQ> m_LastSampledPose{};

    //!@}
    //--------------------------------------------------------------
    //! @name 本体の描画
    //--------------------------------------------------------------
    //!@{

    CStaticMeshRenderer m_StaticMeshRenderer{};

    //! true のとき、盾のサブセットを描画しない。Sword and Shield Pack のモデルを読み込んだときに true
    bool m_hideEmbeddedShieldSubset = false;

    //!@}
    //--------------------------------------------------------------
    //! @name 接地の計算の設定と結果
    //--------------------------------------------------------------
    //!@{

    //! 最下点を求めるときに調べる頂点の数のおおよその上限。0 は全頂点
    size_t m_groundingSampleBudget = 0;

    //! 直前の GetAnimatedLowestAlong で最も低かった頂点に、最も大きいウェイトで付いているボーンの番号。ログでの調査用
    mutable int m_lastLowestBoneIndex = -1;

    //!@}
    //--------------------------------------------------------------
    //! @name クリップの読み方
    //--------------------------------------------------------------
    //!@{

    bool m_useAnimationScaleKeys = false;    //!< true のとき、クリップの拡大のキーを使う

    //!@}
    //--------------------------------------------------------------
    //! @name 手に持つ剣
    //--------------------------------------------------------------
    //!@{

    std::unique_ptr<CStaticMesh> m_swordMesh{};    //!< 別のファイルから読み込んだ剣のメッシュ
    CStaticMeshRenderer m_swordRenderer{};
    std::string m_swordAssetPath{};    //!< 剣のファイルのパス。内蔵の剣は "embedded:" とボーン名

    //! 剣を手へ合わせる値のプリセットのファイルの絶対パス。剣のファイルのパスに ".attach.txt" を付けたもの
    std::string m_swordPresetPath{};

    bool m_swordUsesPlayerAsset = false;          //!< Fallen Paladin から抽出した剣を使う
    bool m_swordEmbeddedInPlayerAsset = false;    //!< 剣がキャラクターのモデルに内蔵されている

    //! 剣のモデルを読み込めない場合にも表示できる簡易の剣のメッシュ
    std::unique_ptr<CMesh> m_swordProxyMesh{};

    CMeshRenderer m_swordProxyRenderer{};
    CMaterial m_swordProxyMaterial{};
    std::string m_swordBoneName{};    //!< 剣を取り付けるボーンの名前
    float m_swordScale = 1.0f;        //!< 剣のメッシュの拡大率

    //! 攻撃判定の両端の、剣の中心からの距離 (剣のローカル座標)
    float m_swordLocalHalfLength = 0.5f;

    float m_swordProxyLength = 75.0f;    //!< 簡易の剣の全長 (モデルの単位)
    Vector3 m_swordModelCenter{};        //!< 剣の頂点の範囲の中心 (剣のローカル座標)

    //! 読み込んだ剣の頂点のローカル空間で最も長い軸。+Z と決めつけず、この軸から攻撃判定の両端を作る
    Vector3 m_swordCollisionLocalAxis{ 0.0f, 0.0f, 1.0f };

    //! Fallen Paladin の剣の握りの位置 (剣のローカル座標)。頂点の範囲の中心ではなく、抽出した柄の部分から測った値
    Vector3 m_swordGripLocalPoint{};

    //! 剣を右手へ合わせる回転 (度)。調整済みの値で、プリセットのファイルがあれば LoadSwordAttachmentPreset で読み直す
    Vector3 m_swordRotationDegrees{ 81.50f, -46.50f, 76.75f };

    //! 剣を右手へ合わせる位置 (手の骨のローカル座標)。調整済みの値で、プリセットのファイルがあれば読み直す
    Vector3 m_swordHandOffset{ 0.650f, -0.070f, 0.646f };

    Vector3 m_swordWorldBase{};           //!< 攻撃判定の線分の握り側の端 (ワールド座標)
    Vector3 m_swordWorldTip{};            //!< 攻撃判定の線分の剣先 (ワールド座標)
    Vector3 m_swordPreviousWorldTip{};    //!< 前の更新の剣先 (ワールド座標)。軌跡に使う

    Matrix4x4 m_swordWorldMatrix = Matrix4x4::Identity;
    bool m_swordWorldSegmentValid = false;    //!< 剣の線分が求まっている
    bool m_swordTransformLogged = false;      //!< 剣の位置をログへ出し終えた
    bool m_swordEnabled = true;               //!< 別のメッシュの剣を描画する
    bool m_swordUseGuaranteedProxy = true;    //!< 剣のモデルではなく簡易の剣を使う

    //! 内蔵の剣の頂点の番号 (m_vertices の添字)
    std::vector<uint32_t> m_embeddedSwordVertexIndices{};

    //! 内蔵の剣を握っている手の骨。剣の両端のうち、この骨から遠い方を剣先にする
    std::string m_swordHandBoneName = "mixamorig:RightHand";

    //! true のとき、内蔵の剣の両端を、剣の頂点をスキニングした位置から求める (CharacterModelProfile::embeddedWeapon)
    //! false のときは、Sword and Shield Pack のモデル用の、手の骨から合わせる求め方を使う
    bool m_embeddedSwordFromSkin = false;

    //!@}
    //--------------------------------------------------------------
    //! @name 接地の計算から除く頂点
    //--------------------------------------------------------------
    //!@{

    //! 体の最下点と太さを求めるときに除く頂点。内蔵の剣 (CharacterModelProfile::embeddedWeapon) の頂点が true
    std::vector<bool> m_groundingIgnoredVertices{};

    //!@}
    //--------------------------------------------------------------
    //! @name 布として揺らす部分
    //--------------------------------------------------------------
    //!@{

    //! 布を折り曲げる関節1つ。付け根から下へ並べる
    struct ClothJoint
    {
        Vector3 pivot{};       //!< 折り曲げる中心（休止姿勢のモデル空間）
        float lift = 0.0f;     //!< 下の部分を後ろへ持ち上げる角度（ラジアン）
        float sway = 0.0f;     //!< 下の部分を横へ振る角度（ラジアン）
        int boneIndex = -1;    //!< この関節より下の部分を動かす、定数バッファーの行列の添字
    };

    std::vector<ClothJoint> m_clothJoints{};    //!< 布の関節。空なら布を揺らさない
    std::string m_clothAnchorBone{};            //!< 布の付け根が付いて動く骨

    //! 頂点を休止姿勢のモデル空間へ移す行列。付け根の骨のオフセット行列と休止姿勢の行列の積
    Matrix4x4 m_clothRestMatrix = Matrix4x4::Identity;
    Matrix4x4 m_clothRestInverse = Matrix4x4::Identity;    //!< m_clothRestMatrix の逆行列

    //!@}
    //--------------------------------------------------------------
    //! @name 剣の設定の読み込み
    //--------------------------------------------------------------
    //!@{

    //  剣を手へ合わせる位置・回転・拡大率を、プリセットのファイルから読み直す。ファイルがなければ何もしない
    void LoadSwordAttachmentPreset();

    //!@}
    //--------------------------------------------------------------
    //! @name 骨格の読み込みと保存
    //--------------------------------------------------------------
    //!@{

    //  Assimp の作業領域から、ボーン辞書・ボーン名の木・休止姿勢を受け取る
    //! @detail Assimp の作業領域は次の読み込みで上書きされるため、CStaticMesh::LoadWithAssimp の直後に呼んでください。
    void TakeSkeletonFromAssimp();

    //  ボーン辞書・ボーン名の木・休止姿勢を、モデルキャッシュの頂点などのデータの後ろへ書き込む
    void WriteSkeletonCache(ModelCache::Writer& writer) const;

    //  WriteSkeletonCache で書き込んだボーン辞書・ボーン名の木・休止姿勢を、モデルキャッシュから読み込む
    //! @retval true  読み込みに成功
    //! @retval false キャッシュが壊れている
    bool ReadSkeletonCache(ModelCache::Reader& reader);

    //!@}
    //--------------------------------------------------------------
    //! @name クリップの適用の内部処理
    //--------------------------------------------------------------
    //!@{

    //  1本のクリップを、指定したボーンだけへ適用する
    //! @param  [in] animationdata     適用するクリップ。nullptr のときは何もしない
    //! @param  [in] currentFrame      キーの番号
    //! @param  [in] frameFraction     キーの番号の小数部 (0〜1)
    //! @param  [in] animatedBoneNames クリップを適用するボーンの名前
    //! @param  [in] loopAnimation     true のとき、キーの番号をクリップの長さで折り返す
    //! @param  [in] translationBone   クリップの平行移動も取り込むボーン (通常は腰)。絶対座標ではなくクリップの先頭からの相対的な変化量として扱うため、ゲーム側で管理するワールドの移動と二重にならない
    //! @detail ボーン辞書を休止姿勢へ戻す処理は、複数のクリップを重ねられるように、呼び出し側で行います。
    void ApplyAnimationToBones(
        aiAnimation* animationdata,
        int currentFrame,
        float frameFraction,
        const std::vector<std::string>& animatedBoneNames,
        bool loopAnimation,
        const std::string& translationBone = std::string());

    //!@}
    //--------------------------------------------------------------
    //! @name 内蔵の剣の位置
    //--------------------------------------------------------------
    //!@{

    //  モデルに内蔵された剣の、握りから剣先までの線分をワールド座標で求める
    //! @param  [in]  parentWorld キャラクターのワールド行列
    //! @param  [out] base        握り側の端 (ワールド座標)
    //! @param  [out] tip         剣先 (ワールド座標)
    //! @retval true              線分が求まった
    //! @retval false             剣の頂点か剣のボーンが見つからない
    bool BuildEmbeddedSwordWorldSegment(
        const Matrix4x4& parentWorld,
        Vector3& base,
        Vector3& tip) const;

    //!@}
    //--------------------------------------------------------------
    //! @name クリップの姿勢の取り出し
    //--------------------------------------------------------------
    //!@{

    //  クリップのキーを補間して、ボーンごとのローカルの姿勢を取り出す
    //! @param  [in]  animationdata クリップ
    //! @param  [in]  CurrentFrame  キーの番号
    //! @param  [out] localposemap  ボーン名をキーにした姿勢。回転か位置のキーを持たないボーンは含めない
    //! @param  [in]  frameFraction キーの番号の小数部 (0〜1)
    //! @param  [in]  loopAnimation true のとき、最後のキーの次を先頭のキーとする
    void BuildLocalPoseMap(
        const aiAnimation* animationdata,
        int& CurrentFrame,
        std::unordered_map<std::string, SRTQ>& localposemap,
        float frameFraction = 0.0f, bool loopAnimation = true);

    //!@}
    //--------------------------------------------------------------
    //! @name 設定
    //--------------------------------------------------------------
    //!@{

public:
    //  Update で再生するクリップを設定する
    void SetCurentAnimation(aiAnimation* currentanimation);

    //!@}
    //--------------------------------------------------------------
    //! @name 読み込み
    //--------------------------------------------------------------
    //!@{

    //  モデルファイルを読み込み、描画用のバッファも作成する。LoadWithoutRenderResources と InitRenderResources を続けて呼ぶ
    void Load(std::string filename, std::string texturedirectory = "");

    //  読み込みの前半。メッシュ・骨格・剣のデータを読み込む。描画のデバイスコンテキストを使わないため、メインスレッド以外のスレッドから呼べる
    void LoadWithoutRenderResources(std::string filename, std::string texturedirectory = "");

    //  読み込みの後半。描画用のバッファとマテリアルを作成する。描画のデバイスコンテキストを使うため、メインスレッドで呼ぶ
    void InitRenderResources();

    //  キャラクターのモデルごとの設定 (武器を付けるボーン、持たせ方、内蔵の武器) を適用する
    void ApplyModelProfile(const CharacterModelProfile& profile);

    //!@}
    //--------------------------------------------------------------
    //! @name クリップの再生
    //--------------------------------------------------------------
    //!@{

    //  親子関係をたどって、各ボーンのモデル空間の行列とボーンコンビネーション行列を更新する
    //! @param [in] ptree  更新を始めるノード
    //! @param [in] matrix ptree の親のモデル空間の行列
    void UpdateBoneMatrix(CTreeNode<std::string>* ptree, Matrix4x4 matrix);

    //  SetCurentAnimation で設定したクリップの姿勢をボーンへ適用し、定数バッファーへ書き込む行列を更新する
    //! @param  [out] bonecombarray 書き込み先の行列の配列
    //! @param  [in]  CurrentFrame  キーの番号
    //! @param  [in]  frameFraction キーの番号の小数部 (0〜1)
    //! @param  [in]  loopAnimation true のとき、最後のキーの次を先頭のキーとする
    //! @detail クリップにキーがないボーンは休止姿勢にします。
    void Update(BoneCombMatrix& bonecombarray, int& CurrentFrame,
        float frameFraction = 0.0f, bool loopAnimation = true);

    //  2つのクリップの姿勢を混ぜてボーンへ適用する。スケールはつなぎ先のクリップの値を使う
    //! @param  [out] bonecombarray       書き込み先の行列の配列
    //! @param  [in]  fromAnimation       つなぎ元のクリップ
    //! @param  [in]  fromFrame           つなぎ元のキーの番号
    //! @param  [in]  fromFrameFraction   つなぎ元のキーの番号の小数部 (0〜1)
    //! @param  [in]  loopFromAnimation   true のとき、つなぎ元のクリップをループする
    //! @param  [in]  toAnimation         つなぎ先のクリップ
    //! @param  [in]  toFrame             つなぎ先のキーの番号
    //! @param  [in]  toFrameFraction     つなぎ先のキーの番号の小数部 (0〜1)
    //! @param  [in]  loopToAnimation     true のとき、つなぎ先のクリップをループする
    //! @param  [in]  blendRate           つなぎ先の割合。0 でつなぎ元、1 でつなぎ先の姿勢
    //! @detail 回転と位置は blendRate の割合で混ぜます。腰の高さが違うクリップへつなぐときに、最初のフレームで体ごと飛ばないようにするためです。
    void UpdateBlendedRotationAnimation(
        BoneCombMatrix& bonecombarray,
        const aiAnimation* fromAnimation,
        int fromFrame,
        float fromFrameFraction,
        bool loopFromAnimation,
        const aiAnimation* toAnimation,
        int toFrame,
        float toFrameFraction,
        bool loopToAnimation,
        float blendRate);

    //  つなぎ元をクリップのキーではなく、控えておいた姿勢 (GetLastSampledPose) で渡す UpdateBlendedRotationAnimation
    //! @param  [out] bonecombarray   書き込み先の行列の配列
    //! @param  [in]  fromPose        つなぎ元の姿勢。キーはボーン名
    //! @param  [in]  toAnimation     つなぎ先のクリップ
    //! @param  [in]  toFrame         つなぎ先のキーの番号
    //! @param  [in]  toFrameFraction つなぎ先のキーの番号の小数部 (0〜1)
    //! @param  [in]  loopToAnimation true のとき、つなぎ先のクリップをループする
    //! @param  [in]  blendRate       つなぎ先の割合。0 でつなぎ元、1 でつなぎ先の姿勢
    //! @detail つなぎの途中で次のつなぎを始めるときに、画面に出ていた混ざった姿勢からつなぐために使います。クリップのキーからつなぎ直すと、混ざる前の片方の姿勢へ1フレームで飛んでしまいます。
    void UpdateBlendedRotationAnimation(
        BoneCombMatrix& bonecombarray,
        const std::unordered_map<std::string, SRTQ>& fromPose,
        const aiAnimation* toAnimation,
        int toFrame,
        float toFrameFraction,
        bool loopToAnimation,
        float blendRate);

    //  直前の Update か UpdateBlendedRotationAnimation で骨へ適用したクリップの姿勢を返す
    //! @return 回転の加算と脚の IK を加える前の姿勢。キーはボーン名
    const std::unordered_map<std::string, SRTQ>& GetLastSampledPose() const { return m_LastSampledPose; }

    //  指定したボーンだけをクリップで動かし、ほかのボーンには手続きの回転を休止姿勢へ加えた姿勢を適用する
    //! @param  [out]    bonecombarray        書き込み先の行列の配列
    //! @param  [in]     animationdata        適用するクリップ
    //! @param  [in,out] CurrentFrame         キーの番号
    //! @param  [in]     manualLocalRotations クリップで動かさないボーンへ加える回転。キーはボーン名
    //! @param  [in]     animatedBoneNames    クリップで動かすボーンの名前
    //! @param  [in]     loopAnimation        true のとき、最後のキーの次を先頭のキーとする
    //! @param  [in]     frameFraction        キーの番号の小数部 (0〜1)。CurrentFrame と次のキーの間の位置
    //! @param  [in]     blendFromPose        状態が変わるときに、指定したボーンを補間する元の姿勢。nullptr なら補間しない
    //! @param  [in]     blendRate            blendFromPose からの補間の割合
    //! @detail タイトル画面では、歩きのクリップで動かすボーンを選び、剣を持つ手と契約書を持つ手は手続きの姿勢のまま残します。
    //!         frameFraction を渡すと、キーの間を slerp で補間します。クリップは 30fps 前後で作られているため、補間しないと 60Hz 以上の再生で同じ姿勢が数フレーム続いてから飛ぶ動きになります。
    void UpdateAnimationWithManualPose(
        BoneCombMatrix& bonecombarray,
        aiAnimation* animationdata,
        int& CurrentFrame,
        const std::unordered_map<std::string, Matrix4x4>& manualLocalRotations,
        const std::vector<std::string>& animatedBoneNames,
        bool loopAnimation = true,
        float frameFraction = 0.0f,
        const std::unordered_map<std::string, Matrix4x4>* blendFromPose = nullptr,
        float blendRate = 1.0f);

    //  2つのクリップをボーンごとに使い分けて合成する。下半身と上半身のレイヤー分け
    //! @param  [out] bonecombarray         書き込み先の行列の配列
    //! @param  [in]  baseAnimation         下半身などに使うクリップ
    //! @param  [in]  baseFrame             baseAnimation のキーの番号
    //! @param  [in]  baseFrameFraction     baseAnimation のキーの番号の小数部 (0〜1)
    //! @param  [in]  baseBones             baseAnimation で動かすボーンの名前
    //! @param  [in]  loopBaseAnimation     true のとき、baseAnimation をループする
    //! @param  [in]  overlayAnimation      上半身などに使うクリップ
    //! @param  [in]  overlayFrame          overlayAnimation のキーの番号
    //! @param  [in]  overlayFrameFraction  overlayAnimation のキーの番号の小数部 (0〜1)
    //! @param  [in]  overlayBones          overlayAnimation で動かすボーンの名前
    //! @param  [in]  loopOverlayAnimation  true のとき、overlayAnimation をループする
    //! @param  [in]  manualLocalRotations  どちらのクリップでも動かさないボーンへ加える回転。キーはボーン名
    //! @param  [in]  baseTranslationBone   baseAnimation の平行移動も取り込むボーン。通常は腰
    //! @param  [in]  overlayBlendFromPose  攻撃の開始時などに、overlay 側だけを補間する元の姿勢。nullptr なら補間しない
    //! @param  [in]  overlayBlendRate      overlayBlendFromPose からの補間の割合
    //! @detail 下半身に移動や待機のクリップ、上半身に攻撃のクリップを使います。歩きながらの攻撃を表現でき、攻撃中も脚が移動のクリップで動き続けます。
    //!         同じボーンが baseBones と overlayBones の両方にあるときは、overlay 側を使います。
    void UpdateLayeredAnimation(
        BoneCombMatrix& bonecombarray,
        aiAnimation* baseAnimation,
        int baseFrame,
        float baseFrameFraction,
        const std::vector<std::string>& baseBones,
        bool loopBaseAnimation,
        aiAnimation* overlayAnimation,
        int overlayFrame,
        float overlayFrameFraction,
        const std::vector<std::string>& overlayBones,
        bool loopOverlayAnimation,
        const std::unordered_map<std::string, Matrix4x4>& manualLocalRotations,
        const std::string& baseTranslationBone = std::string(),
        const std::unordered_map<std::string, Matrix4x4>* overlayBlendFromPose = nullptr,
        float overlayBlendRate = 1.0f);

    //  今適用しているボーンのローカル行列を、ボーン名をキーにして控える
    //! @return 今の姿勢。キーはボーン名
    //! @detail 次の攻撃のクリップへ移るときに、直前の歩きの姿勢を補間の元として使います。
    std::unordered_map<std::string, Matrix4x4> CaptureCurrentLocalPose() const;

    //!@}
    //--------------------------------------------------------------
    //! @name ブレンドツリー
    //--------------------------------------------------------------
    //!@{

    //  クリップの姿勢を正規化時間で取り出す。ボーンの行列の状態は変えない
    //! @param  [in] animation      取り出すクリップ
    //! @param  [in] normalizedTime 正規化時間 (0〜1)
    //! @param  [in] boneNames      取り出すボーンの名前
    //! @return 休止姿勢の平行移動にクリップの回転を合わせたローカル行列。キーはボーン名
    //! @detail 複数のクリップを同じ正規化時間で取り出して混ぜると、足の運びの位相がそろいます。
    std::unordered_map<std::string, Matrix4x4> SampleLocalPose(
        aiAnimation* animation,
        float normalizedTime,
        const std::vector<std::string>& boneNames);

    //  ボーン名をキーにしたローカル行列の姿勢を適用する。姿勢に含まれないボーンは休止姿勢にする
    //! @param  [out] bonecombarray        書き込み先の行列の配列
    //! @param  [in]  localPose            適用する姿勢。キーはボーン名
    //! @param  [in]  manualLocalRotations 姿勢に含まれないボーンへ、休止姿勢に加える回転。剣を握る手の姿勢など
    //! @detail manualLocalRotations の扱いは UpdateAnimationWithManualPose と同じです。
    void ApplyLocalPose(
        BoneCombMatrix& bonecombarray,
        const std::unordered_map<std::string, Matrix4x4>& localPose,
        const std::unordered_map<std::string, Matrix4x4>& manualLocalRotations);

    //  2つのローカル行列を、スケール・回転・平行移動ごとに補間する。回転は slerp
    //! @param  [in] from   補間の元の行列
    //! @param  [in] to     補間の先の行列
    //! @param  [in] amount to の割合 (0〜1)
    //! @return 補間したローカル行列
    static Matrix4x4 BlendLocalMatrix(const Matrix4x4& from, const Matrix4x4& to, float amount);

    //!@}
    //--------------------------------------------------------------
    //! @name 攻撃の踏み込みのルートモーション
    //--------------------------------------------------------------
    //!@{

    //  クリップの先頭からの、ボーンの位置の変化量を返す。単位はクリップの単位
    //! @param  [in] animation      取り出すクリップ
    //! @param  [in] normalizedTime 正規化時間 (0〜1)
    //! @param  [in] boneName       位置を見るボーンの名前。通常は腰
    //! @return クリップの先頭からの位置の変化量
    Vector3 SampleBonePositionOffset(
        aiAnimation* animation, float normalizedTime, const std::string& boneName) const;
    //  腰をその場に置いたまま、クリップの腰の高さと回転の変化だけを取り込んだローカル行列を返す
    //! @param  [in] animation      取り出すクリップ
    //! @param  [in] normalizedTime 正規化時間 (0〜1)
    //! @param  [in] boneName       腰のボーンの名前
    //! @param  [in] rotationMode   0 は回転を取り込まない。1 はクリップのバインド姿勢からの変化を休止姿勢へ加える (既定)。2 はクリップの回転をそのまま使う
    //! @return 腰のローカル行列
    //! @detail 前後左右の移動はキャラクターの位置へ移すため、ここでは休止姿勢の位置のままにします。両方に入れると二重に進み、足が滑ります。
    //!         腰の高さはクリップの値をそのまま使い、しゃがんだ姿勢で始まるクリップでも足が浮かないようにします。クリップとモデルの腰の位置が同じ単位であることが前提です (Mixamo はどちらも cm)。
    Matrix4x4 SampleHipsInPlace(
        aiAnimation* animation, float normalizedTime, const std::string& boneName, int rotationMode) const;

    //  ローカル行列の平行移動のうち、絶対値が最も大きい成分を符号付きで返す
    //! @param  [in] localMatrix 調べるローカル行列
    //! @return 絶対値が最も大きい成分
    //! @detail 親の上の軸が Y とは限らないため、腰の休止位置ではこの値を親の空間での高さとして使います。
    static float DominantAxisComponent(const Matrix4x4& localMatrix);

    //  休止姿勢のボーンのローカル行列を返す。見つからなければ単位行列
    //! @param  [in] boneName ボーンの名前
    //! @return 休止姿勢のローカル行列
    Matrix4x4 GetRestLocalMatrix(const std::string& boneName) const;

    //!@}
    //--------------------------------------------------------------
    //! @name 姿勢の合成の内部処理
    //--------------------------------------------------------------
    //!@{

    //  つなぎ元とつなぎ先の姿勢を混ぜてボーンへ適用する。UpdateBlendedRotationAnimation の本体
    //! @param  [out]    bonecombarray 書き込み先の行列の配列
    //! @param  [in]     fromPose      つなぎ元の姿勢。キーはボーン名
    //! @param  [in,out] toPose        つなぎ先の姿勢。キーはボーン名
    //! @param  [in]     blendRate     つなぎ先の割合。0 でつなぎ元、1 でつなぎ先の姿勢
    void ApplyBlendedRotationPose(
        BoneCombMatrix& bonecombarray,
        const std::unordered_map<std::string, SRTQ>& fromPose,
        std::unordered_map<std::string, SRTQ>& toPose,
        float blendRate);

    //  骨格のローカル行列を休止姿勢へ戻す。クリップを適用する前に呼ぶ
    //! @param  [in] pose      これから適用するクリップのボーンごとの姿勢。骨格の一番上を見つけるのに使う
    //! @param  [in] otherPose 一緒に適用するもう一方の姿勢。nullptr なら使わない
    //! @detail クリップにキーがないボーンが、前に再生したクリップの姿勢のまま残らないようにします。
    void ResetBonesToRestPose(
        const std::unordered_map<std::string, SRTQ>& pose,
        const std::unordered_map<std::string, SRTQ>* otherPose = nullptr);

    //  休止姿勢でのボーンのモデル空間の高さ (Y) を返す
    //! @param  [in] boneName ボーンの名前
    //! @return 休止姿勢での高さ
    //! @detail クリップの腰の高さと比べて、クリップの単位をモデルの単位へ換算するのに使います。
    float GetRestBoneModelHeight(const std::string& boneName) const;

    //  休止姿勢へ、指定したボーンのローカルの回転を加えた姿勢を適用する
    //! @param  [out] bonecombarray  書き込み先の行列の配列
    //! @param  [in]  localRotations 加える回転。キーはボーン名
    void UpdateManualPose(
        BoneCombMatrix& bonecombarray,
        const std::unordered_map<std::string, Matrix4x4>& localRotations);

    //!@}
    //--------------------------------------------------------------
    //! @name ボーンの名前の取得
    //--------------------------------------------------------------
    //!@{

    //  定数バッファーの行列の番号を持つボーンの名前を返す
    std::vector<std::string> GetBoneNames() const;

    //  子のボーン名をキーに、親のボーン名を返す。デバッグ表示用
    std::unordered_map<std::string, std::string> GetDebugBoneParentNames() const;

    //!@}
    //--------------------------------------------------------------
    //! @name 脚の IK
    //--------------------------------------------------------------
    //!@{

    //--------------------------------------------------------------
    //! 脚の2ボーンの IK で使うボーンの名前
    //--------------------------------------------------------------
    struct LegIKChain
    {
        std::string upperLeg;  //!< 股 (ももの付け根)
        std::string lowerLeg;  //!< 膝
        std::string foot;      //!< 足首
        std::string toe;       //!< つま先

        //! 膝のボーンの子で、IK で脚を曲げてもモデル空間での向きを元のまま残すボーン。位置は脚に付いていく
        //! @detail 前脚に翼膜が付いたモデル (Wyvern) で、前腕を回したときに膜の先が床へ振り下ろされないようにします。
        std::vector<std::string> keepOrientation;
    };

    //  つま先を目標の位置へ動かす、脚の2ボーンの IK
    //! @param  [in] chain                  脚のボーンの名前
    //! @param  [in] targetToeModelPosition つま先の目標の位置 (モデル空間)
    //! @param  [in] maxExtensionRatio      脚を伸ばしきる割合の上限。1.0 で完全に伸ばす
    //! @param  [in] softening              上限へ近づいたときに滑らかに抑え始める距離 (モデルの単位)
    //! @param  [in] footModelOrientation   足首の向き (モデル空間。位置は使わない)。nullptr なら元の姿勢の向きのまま
    //! @param  [in] bendModelDirection     膝を向ける向き (モデル空間)。nullptr なら元の姿勢で膝が曲がっていた側のまま
    //! @retval true  解けた
    //! @retval false 解けなかった
    //! @detail 今の姿勢をできるだけ残し、股と膝の回転だけを加えて目標へ寄せます。足首の向きは元の姿勢のまま保つため、足の裏が地面と平行なまま残ります。
    //!         脚が伸びきる手前から滑らかに制限し、棒のような脚にならないようにします。
    //!         footModelOrientation は、地面に着いた足をワールドで同じ向きに留めるときに渡します。体が回っても足が一緒に回りません。
    //!         bendModelDirection は、腕の IK で肘を下へ向けるときなどに渡します。股と足首を結ぶ線を軸に脚全体を回し、膝をその向きへ寄せます。
    //!         呼んだ後は RefreshBoneMatrices で親子関係と定数バッファーへ反映してください。
    bool SolveLegIK(
        const LegIKChain& chain,
        const Vector3& targetToeModelPosition,
        float maxExtensionRatio = 0.985f,
        float softening = 1.5f,
        const Matrix4x4* footModelOrientation = nullptr,
        const Vector3* bendModelDirection = nullptr);

    //!@}
    //--------------------------------------------------------------
    //! @name ボーンの位置と行列の取得
    //--------------------------------------------------------------
    //!@{

    //  今の姿勢でのボーンのモデル空間の位置を返す
    //! @param  [in]  boneName    ボーンの名前
    //! @param  [out] outPosition モデル空間の位置
    //! @retval true  見つかった
    //! @retval false 見つからなかった
    bool GetBoneModelPosition(const std::string& boneName, Vector3& outPosition) const;

    //  今適用しているボーンのローカル行列を返す
    //! @param  [in]  boneName  ボーンの名前
    //! @param  [out] outMatrix 親のボーンを基準にした行列
    //! @retval true  見つかった
    //! @retval false 見つからなかった
    bool GetBoneLocalMatrix(const std::string& boneName, Matrix4x4& outMatrix) const;

    //  休止姿勢でのボーンのモデル空間の行列を返す。GetDebugBoneMatrices と同じ空間
    //! @param  [in]  boneName  ボーンの名前
    //! @param  [out] outMatrix モデル空間の行列
    //! @retval true  見つかった
    //! @retval false 見つからなかった
    bool GetRestBoneModelMatrix(const std::string& boneName, Matrix4x4& outMatrix) const
    {
        const auto found = m_RestGlobalMatrices.find(boneName);
        if (found == m_RestGlobalMatrices.end())
            return false;
        outMatrix = found->second;
        return true;
    }

    //  今の姿勢の各ボーンのモデル空間の行列を返す
    //! @return 各ボーンの行列。キーはボーン名
    const std::unordered_map<std::string, Matrix4x4>& GetDebugBoneMatrices() const
    {
        return m_DebugBoneMatrices;
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 手続きの回転の加算
    //--------------------------------------------------------------
    //!@{

    //  IK や回転の加算で書き換えたローカル行列を、親子関係と定数バッファーへ書き込む行列へ反映する
    //! @param  [out] bonecombarray 書き込み先の行列の配列
    void RefreshBoneMatrices(BoneCombMatrix& bonecombarray);

    //  名前の末尾が _L と _R の骨が1組以上あり、MirrorCurrentPose で姿勢を左右反転できるなら true を返す
    bool CanMirrorPose() const;

    //  直前に当てたクリップの姿勢を、体の中心を通る面で左右反転する
    //! @param  [in,out] bonecombarray 反転後のスキニング行列の書き込み先
    //! @retval true     反転した
    //! @retval false    左右の骨の組が無いか、直前に当てたクリップの姿勢が無いため、姿勢を変えていない
    //! @detail 右の前脚で振るクリップから、左の前脚で振る姿勢を作るために使います。
    //!         体の中心の面は、名前の末尾が _L と _R の骨の組の休止姿勢の位置から求めます。
    //!         クリップを当てた直後に呼んでください。GetLastSampledPose の姿勢も反転後の値へ書き換えるため、次のつなぎは反転後の姿勢から始まります。
    bool MirrorCurrentPose(BoneCombMatrix& bonecombarray);

    //  再生中のクリップの姿勢へ、骨ごとの回転を加える
    //! @param  [in] localRotations 加える回転。キーはボーン名で、そのボーン自身のローカル空間の回転
    //! @retval true  骨の姿勢を変えた (加えた、または前回の分を取り消した)。RefreshBoneMatrices を呼ぶ
    //! @retval false 骨の姿勢を変えていない
    //! @detail UpdateAnimationWithManualPose では、クリップで動かす骨の姿勢は上書きされます。敵の攻撃は1本のクリップを全身へ適用しているため、その上から首や尾だけを動かして攻撃ごとに違うシルエットを作るのに使います。
    //!         行ベクトルの規約のため、加える回転 × クリップのローカル行列 の順で掛け、骨の根元を中心に回ります。
    //!         毎フレーム呼んでください。加えるのをやめるときは、前回加えた分を取り消すために空の表で呼んでください。Update はクリップにキーがある骨しか書き換えないため、キーがない骨には前のフレームの姿勢が残り、加え続けると回転が積み重なります。
    bool AddBoneLocalRotations(const std::unordered_map<std::string, Matrix4x4>& localRotations);

    //!@}
    //--------------------------------------------------------------
    //! @name 布として揺らす部分
    //--------------------------------------------------------------
    //!@{

    //! 布として揺らす部分の決め方
    struct ClothSetup
    {
        std::string meshName;                  //!< 揺らすサブセットのメッシュの名前
        std::string anchorBone;                //!< 布の付け根が付いて動く骨
        float topHeight = 0.0f;                //!< 揺れ始める高さ（休止姿勢のモデル空間）。これより上の頂点は元の骨のまま
        int jointCount = 4;                    //!< 揺れ始める高さから布の下の端までに置く関節の数
        std::vector<std::string> keepBones;    //!< この骨に重みを持つ頂点は揺らさない。腕に掛かった布が腕と離れないようにする
    };

    //  布として揺らす部分の頂点を、付け根の骨から下へ並べた関節の行列へ付け替える
    //! @param  [in] setup 揺らす部分の決め方
    //! @retval true  付け替えた
    //! @retval false 骨かサブセットが無い、または揺らす頂点が無い
    //! @detail 頂点バッファーを作る前に変えるため、InitRenderResources の前に呼びます。
    //!         揺れ始める高さの近くでは元の骨の重みから関節の重みへ少しずつ移し、布の継ぎ目が折れて見えないようにします。
    bool SetupCloth(const ClothSetup& setup);

    //  布の関節の数を返す
    int GetClothJointCount() const { return static_cast<int>(m_clothJoints.size()); }

    //  布の関節の角度を決める
    //! @param [in] joint 関節の番号。0 が付け根
    //! @param [in] lift  下の部分を後ろへ持ち上げる角度（ラジアン）。付け根からの角度ではなく、1つ上の関節からの角度
    //! @param [in] sway  下の部分を横へ振る角度（ラジアン）。正でモデルの +X の側
    void SetClothJointAngles(int joint, float lift, float sway);

    //  布の関節の行列を、定数バッファーへ書き込む行列の配列へ書き込む
    //! @param [out] bonecombarray 書き込み先の行列の配列
    //! @detail 付け根の骨の今の行列を使うため、姿勢を決め終えた後、定数バッファーを更新する前に呼びます。
    void WriteClothMatrices(BoneCombMatrix& bonecombarray) const;

    //!@}
    //--------------------------------------------------------------
    //! @name スキニングした頂点による接地の計算
    //--------------------------------------------------------------
    //!@{

    //  現在のボーンの行列でスキニングした頂点の、ローカルの Z の最大値を返す
    //! @return ローカルの Z の最大値
    //! @detail ドラゴンは描画のときに X 軸まわりに +90度回転するため、接地の計算ではこの値がワールドの Y の最下点に対応します。
    float GetAnimatedLocalMaxZ() const;

    //  X 軸まわりに 90度 + extraPitchRadians 回転させたときの、スキニングした頂点のワールドの Y の最小値を返す
    //! @param  [in] extraPitchRadians 90度に加えて傾ける角度 (ラジアン)
    //! @return ワールドの Y の最小値 (モデルの単位、拡大率を掛ける前)
    //! @detail 演出で本体をさらに前後へ傾けると最下点が変わり、Z の最大値を最下点とする前提が崩れて敵が地面へ埋まるため、この関数を使います。
    //!         extraPitchRadians が 0 のとき、戻り値は -GetAnimatedLocalMaxZ() と同じです。
    float GetAnimatedLowestLocalHeight(float extraPitchRadians) const;

    //  現在のボーンの行列でスキニングした頂点の、ローカルの Y の最小値を返す
    //! @return ローカルの Y の最小値 (モデルの単位、拡大率を掛ける前)
    //! @detail 回転させずに描画するモデル (プレイヤー) で、前転など体が大きく回る動きの接地に使います。
    float GetAnimatedLocalMinY() const;

    //  現在のボーンの行列でスキニングした頂点の、upAxis 方向の成分の最小値を返す
    //! @param  [in] upAxis 上の向き
    //! @return upAxis 方向の成分の最小値
    float GetAnimatedLowestAlong(const Vector3& upAxis) const;

    //  現在のボーンの行列でスキニングした頂点の、モデル空間の位置を返す
    //! @param  [out] out          頂点の位置
    //! @param  [in]  sampleBudget 0 より大きいとき、頂点を等間隔に間引いてこの数ほどにする
    //! @detail 部位ごとの当たり判定のカプセルの太さを、モデルの実際の太さと見比べる確認用です。毎フレーム呼ぶ想定ではありません。
    void GetAnimatedVertexPositions(std::vector<Vector3>& out, size_t sampleBudget) const;

    //  直前に求めた最も低い頂点に、最も大きいウェイトで付いているボーンの名前を返す
    //! @return ボーンの名前。なければ空の文字列
    //! @detail 床に埋まる部位を突き止めるのに使います。
    std::string GetLastLowestBoneName() const;

    //  最下点を求めるときに見る頂点の数のおおよその上限を設定する
    //! @param  [in] vertexBudget 頂点の数の上限。0 で全頂点
    //! @detail 頂点が多いモデルで、毎フレームの全頂点のスキニングが重くならないように間引きます。
    void SetGroundingSampleBudget(size_t vertexBudget) { m_groundingSampleBudget = vertexBudget; }

    //  クリップの拡大のキーを使うかを設定する。既定では使わず、常に1倍
    //! @param  [in] use true のとき、拡大のキーを使う
    //! @detail Unreal Engine から書き出した FBX は、アーマチュア (wyvern_Rig) のキーに100倍の拡大が入っています (骨は m、メッシュは cm の単位)。1倍として扱うと体が 1/100 に縮んで見えなくなります。
    //!         既存のモデル (プレイヤーと Cethiel のドラゴン) の見え方を変えないように、必要なモデルだけで有効にします。
    void SetUseAnimationScaleKeys(bool use) { m_useAnimationScaleKeys = use; }

    //!@}
    //--------------------------------------------------------------
    //! @name 描画
    //--------------------------------------------------------------
    //!@{

    //  剣のワールド行列と、攻撃判定に使う握りから剣先までの線分を、現在の骨の姿勢から求める
    //! @param  [in] parentWorld キャラクターのワールド行列
    void UpdateSwordWorldTransform(const Matrix4x4& parentWorld);

    //  本体のスキンメッシュと、骨に付けた別メッシュの剣を描画する
    void Draw();

    //  本体のスキンメッシュだけを、現在設定されているシェーダーで描画する
    //! @detail Draw は剣を描画するときにシェーダーを差し替えるため、速度バッファーのように自分のシェーダーで描画したいパスではこちらを使います。
    void DrawSkinnedBody() { m_StaticMeshRenderer.Draw(); }

    //  骨に付けた別メッシュの剣を描画する状態なら、そのワールド行列を返す
    //! @param  [out] outWorld 剣のワールド行列
    //! @retval true  剣を描画する状態
    //! @retval false 剣を描画しない状態
    bool GetAttachedSwordWorldMatrix(Matrix4x4& outWorld) const;

    //  骨に付けた別メッシュの剣を、現在設定されているシェーダーとワールド行列で描画する
    void DrawAttachedSwordGeometry();

    //!@}
    //--------------------------------------------------------------
    //! @name 剣の状態の取得
    //--------------------------------------------------------------
    //!@{

    //  剣を持っているかを返す。別メッシュの剣か、モデルに内蔵された剣があれば true
    bool IsSwordLoaded() const { return m_swordMesh != nullptr || m_swordEmbeddedInPlayerAsset; }

    //  攻撃判定に使う剣の線分を返す
    //! @param  [out] base        握り側の端 (ワールド座標)
    //! @param  [out] tip         剣先 (ワールド座標)
    //! @param  [out] previousTip 前のフレームの剣先 (ワールド座標)
    //! @retval true  線分を求めてある
    //! @retval false 線分をまだ求めていない
    bool GetSwordWorldSweep(Vector3& base, Vector3& tip, Vector3& previousTip) const
    {
        if (!m_swordWorldSegmentValid) return false;
        base = m_swordWorldBase;
        tip = m_swordWorldTip;
        previousTip = m_swordPreviousWorldTip;
        return true;
    }

    //!@}
};
