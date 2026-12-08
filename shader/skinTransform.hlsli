//----------------------------------------------------------------------------
//! @file   skinTransform.hlsli
//! @brief  本描画・影生成・モーションブラーの頂点ステージで共有する、LBS と DQS のハイブリッドのスキニング
//! @detail 行列は行ベクトル規約 (mul(位置, 行列)) で掛けます。
//!         位置と法線を、行列の線形混合 (LBS) とデュアルクォータニオンの混合 (DQS) の両方で求め、DQS_BLEND の割合で混ぜます。
//----------------------------------------------------------------------------
//! DQS を混ぜる割合。0 で LBS だけ、1 で DQS だけ
static const float DQS_BLEND = 0.75f;

//----------------------------------------------------------------------------
//! 剛体変換の行列から、回転のクォータニオンを取り出す
//! @param  [in] m 拡大を含まない剛体変換の行列。拡大を含む行列では回転が正しく求まらないため、呼び出し側で拡大を除く
//! @return [xyz_]: 回転のクォータニオンの虚部   [___w]: 実部
//! @detail 対角成分の和と最大の対角成分で場合を分け、平方根の中が 0 に近くなって精度が落ちる計算を避けます。
//----------------------------------------------------------------------------
float4 QuaternionFromMatrix(float4x4 m)
{
    float trace = m[0][0] + m[1][1] + m[2][2];
    float4 q;

    if (trace > 0.0f)
    {
        float s = sqrt(trace + 1.0f) * 2.0f;
        q.w = 0.25f * s;
        q.x = (m[1][2] - m[2][1]) / s;
        q.y = (m[2][0] - m[0][2]) / s;
        q.z = (m[0][1] - m[1][0]) / s;
    }
    else if (m[0][0] > m[1][1] && m[0][0] > m[2][2])
    {
        float s = sqrt(1.0f + m[0][0] - m[1][1] - m[2][2]) * 2.0f;
        q.w = (m[1][2] - m[2][1]) / s;
        q.x = 0.25f * s;
        q.y = (m[1][0] + m[0][1]) / s;
        q.z = (m[2][0] + m[0][2]) / s;
    }
    else if (m[1][1] > m[2][2])
    {
        float s = sqrt(1.0f + m[1][1] - m[0][0] - m[2][2]) * 2.0f;
        q.w = (m[2][0] - m[0][2]) / s;
        q.x = (m[1][0] + m[0][1]) / s;
        q.y = 0.25f * s;
        q.z = (m[2][1] + m[1][2]) / s;
    }
    else
    {
        float s = sqrt(1.0f + m[2][2] - m[0][0] - m[1][1]) * 2.0f;
        q.w = (m[0][1] - m[1][0]) / s;
        q.x = (m[2][0] + m[0][2]) / s;
        q.y = (m[2][1] + m[1][2]) / s;
        q.z = 0.25f * s;
    }
    return q;
}

//----------------------------------------------------------------------------
//! 2つのクォータニオンの積を求める
//! @param  [in] a 積の左側のクォータニオン (x, y, z, w)
//! @param  [in] b 積の右側のクォータニオン (x, y, z, w)
//! @return [xyz_]: 積の虚部   [___w]: 積の実部
//----------------------------------------------------------------------------
float4 QuaternionMultiply(float4 a, float4 b)
{
    return float4(
        a.w * b.xyz + b.w * a.xyz + cross(a.xyz, b.xyz),
        a.w * b.w - dot(a.xyz, b.xyz));
}

//----------------------------------------------------------------------------
//! 単位クォータニオンでベクトルを回転する
//! @param  [in] q 回転を表す単位クォータニオン (x, y, z, w)
//! @param  [in] v 回転するベクトル
//! @return 回転後のベクトル
//----------------------------------------------------------------------------
float3 RotateByQuaternion(float4 q, float3 v)
{
    return v + 2.0f * cross(q.xyz, cross(q.xyz, v) + q.w * v);
}

//--------------------------------------------------------------
//! スキニングの結果。位置と法線は同じボーンの重みから求める
//--------------------------------------------------------------
struct SkinnedVertex
{
    float4 position;    //!< スキニング後の位置。w は入力のまま
    float3 normal;      //!< スキニング後の正規化された法線
};

//--------------------------------------------------------------
//! ボーンを1本ずつ足している途中の値
//! @detail BeginSkinBlend で初期化し、AddSkinBone でボーンを足し、FinishSkinBlend で頂点の位置と法線にします。
//--------------------------------------------------------------
struct SkinBlend
{
    float4x4 lbsMatrix;      //!< 重みを掛けたボーンの行列の和
    float weightSum;         //!< 足した重みの合計
    float4 blendedReal;      //!< 重みを掛けた回転のクォータニオンの和
    float4 blendedDual;      //!< 重みを掛けたデュアル部の和
    float blendedScale;      //!< 重みを掛けた拡大率の和
    float4 referenceQuat;    //!< 符号を揃える基準の回転
    bool hasReference;       //!< referenceQuat を設定済みなら true
};

//----------------------------------------------------------------------------
//! ボーンを足す前の、全ての値が 0 の SkinBlend を作る
//! @return 初期化した SkinBlend
//----------------------------------------------------------------------------
SkinBlend BeginSkinBlend()
{
    SkinBlend blend;
    blend.lbsMatrix = (float4x4) 0;
    blend.weightSum = 0.0f;
    blend.blendedReal = (float4) 0;
    blend.blendedDual = (float4) 0;
    blend.blendedScale = 0.0f;
    blend.referenceQuat = (float4) 0;
    blend.hasReference = false;
    return blend;
}

//----------------------------------------------------------------------------
//! 頂点の i 番目のボーンを使うかを判定する
//! @param  [in]  In スキンメッシュの頂点
//! @param  [in]  i  頂点のボーンの番号 (0〜3)
//! @retval true  使う
//! @retval false ボーンの番号が配列の範囲外か、重みが 0 以下
//! @detail 重みを持たない頂点はボーンの番号が -1 のため、範囲外の番号で配列を読み出さないように除きます。
//----------------------------------------------------------------------------
bool IsSkinBoneUsed(VSONESKIN_IN In, int i)
{
    return In.BoneIndex[i] >= 0 &&
        In.BoneIndex[i] < MAX_BONE &&
        In.BoneWeight[i] > 0.0f;
}

//----------------------------------------------------------------------------
//! ボーン1本の変換を、重みを掛けて SkinBlend に足す
//! @param  [in,out] blend      ボーンを足している途中の値
//! @param  [in]     boneMatrix ボーンの変換行列。一様な拡大を含んでよい
//! @param  [in]     weight     ボーンの重み
//----------------------------------------------------------------------------
void AddSkinBone(inout SkinBlend blend, float4x4 boneMatrix, float weight)
{
    blend.lbsMatrix += boneMatrix * weight;
    blend.weightSum += weight;

    // 拡大を除いてから回転を取り出す。平行移動には拡大後のボーンの位置が入っているため、そのまま使う
    // 拡大率は第1軸の長さとするため、一様な拡大だけに対応する
    float scale = length(boneMatrix[0].xyz);
    blend.blendedScale += scale * weight;
    float inverseScale = 1.0f / max(scale, 0.0001f);
    float4x4 rotationMatrix = boneMatrix;
    rotationMatrix[0].xyz *= inverseScale;
    rotationMatrix[1].xyz *= inverseScale;
    rotationMatrix[2].xyz *= inverseScale;

    // q と -q は同じ回転を表す。最初のボーンの回転との内積が負になる回転は符号を反転し、混ぜたときに回転が打ち消し合わないようにする
    float4 real = normalize(QuaternionFromMatrix(rotationMatrix));
    if (!blend.hasReference)
    {
        blend.referenceQuat = real;
        blend.hasReference = true;
    }
    else if (dot(blend.referenceQuat, real) < 0.0f)
    {
        real = -real;
    }

    // デュアル部は、平行移動を虚部に持つクォータニオンと回転の積の 0.5 倍
    float3 translation = boneMatrix[3].xyz;
    float4 dual = 0.5f * QuaternionMultiply(float4(translation, 0.0f), real);
    blend.blendedReal += real * weight;
    blend.blendedDual += dual * weight;
}

//----------------------------------------------------------------------------
//! 全てのボーンを足し終えた SkinBlend から、LBS と DQS を混ぜた頂点の位置と法線を求める
//! @param  [in] blend       全てのボーンを足し終えた値
//! @param  [in] In          スキンメッシュの頂点
//! @param  [in] localNormal ローカル座標の法線
//! @return スキニング後の位置と、正規化された法線
//! @detail 法線も位置と同じボーンの重みで変形させ、体をひねったときに陰影が追従するようにします。
//!         DQS 側は剛体回転のため、混ぜた回転のクォータニオンで法線を回転するだけで求まります。
//!         ボーンの一様な拡大にも対応します (飛来の場面でドラゴンの翼のボーンを拡大しています)。
//!         デュアルクォータニオンは回転と平行移動しか表せないため、拡大率は別に混ぜて、回転する前の頂点へ掛けます。
//!         ボーンごとの非一様な拡大には対応しません。
//----------------------------------------------------------------------------
SkinnedVertex FinishSkinBlend(SkinBlend blend, VSONESKIN_IN In, float3 localNormal)
{
    SkinnedVertex result;
    if (blend.weightSum <= 0.0001f)
    {
        // 重みを持たない頂点は、スキニングせずに元の位置と法線を使う
        result.position = In.Position;
        result.normal = localNormal;
        return result;
    }

    float4x4 identity = (float4x4) 0;
    identity[0][0] = 1.0f;
    identity[1][1] = 1.0f;
    identity[2][2] = 1.0f;
    identity[3][3] = 1.0f;

    // 重みを4本に切り捨てて合計が 1 未満になった分を恒等変換で補い、頂点が原点の側へ縮まないようにする
    float4x4 lbsMatrix = blend.lbsMatrix;
    float blendedScale = blend.blendedScale;
    float4 blendedReal = blend.blendedReal;
    float residual = saturate(1.0f - blend.weightSum);
    if (residual > 0.0f)
    {
        lbsMatrix += identity * residual;
        blendedScale += residual;
        float4 identityReal = float4(0.0f, 0.0f, 0.0f, 1.0f);
        if (blend.hasReference && dot(blend.referenceQuat, identityReal) < 0.0f)
            identityReal = -identityReal;
        blendedReal += identityReal * residual;
    }

    float4 lbsPosition = mul(In.Position, lbsMatrix);
    // 法線は平行移動の影響を受けないため、行列の左上 3x3 の部分だけを使う
    // 拡大の分だけ長くなると、後の混合で DQS 側より強く反映されるため、拡大率で割って元の長さへ戻す
    float3 lbsNormal = mul(localNormal, (float3x3) lbsMatrix) / max(blendedScale, 0.0001f);

    float realLength = length(blendedReal);
    float4 dqsPosition = lbsPosition;
    float3 dqsNormal = lbsNormal;
    if (realLength > 0.0001f)
    {
        float4 real = blendedReal / realLength;
        float4 dual = blend.blendedDual / realLength;
        float3 position = In.Position.xyz * blendedScale;
        float3 rotated = RotateByQuaternion(real, position);
        float3 translated =
            2.0f * (real.w * dual.xyz - dual.w * real.xyz + cross(real.xyz, dual.xyz));
        dqsPosition = float4(rotated + translated, In.Position.w);
        // DQS は剛体変換のため、法線は位置と同じ回転を掛けるだけで求まる
        dqsNormal = RotateByQuaternion(real, localNormal);
    }

    result.position = lerp(lbsPosition, dqsPosition, DQS_BLEND);
    float3 blendedNormal = lerp(lbsNormal, dqsNormal, DQS_BLEND);
    // 補間で長さが 1 でなくなるため正規化する。長さが 0 に近い場合は元の法線を使う
    float normalLength = length(blendedNormal);
    result.normal = normalLength > 0.0001f
        ? blendedNormal / normalLength
        : localNormal;
    return result;
}

//----------------------------------------------------------------------------
//! 今のフレームのボーン (BoneMatrix) でスキニングした位置と法線を求める
//! @param  [in] In          スキンメッシュの頂点
//! @param  [in] localNormal ローカル座標の法線
//! @return スキニング後の位置と、正規化された法線
//! @detail ボーンの行列は配列から直接読み出し、[loop] でループを展開しません。
//!         ボーンの行列をローカル配列へ写してループを展開すると、この関数を使う3つのシェーダー (本描画・影・モーションブラー) のコンパイルに合計で約8秒かかり、
//!         保存ファイルの無い初回起動とローディングが長くなります。C++ 側の対応は system/renderer.h の CBBoneCombMatrix (b5) です。
//----------------------------------------------------------------------------
SkinnedVertex SkinVertexHybrid(VSONESKIN_IN In, float3 localNormal)
{
    SkinBlend blend = BeginSkinBlend();
    [loop]
    for (int i = 0; i < 4; ++i)
    {
        if (IsSkinBoneUsed(In, i))
            AddSkinBone(blend, BoneMatrix[In.BoneIndex[i]], In.BoneWeight[i]);
    }
    return FinishSkinBlend(blend, In, localNormal);
}

//----------------------------------------------------------------------------
//! スキニングした位置だけを求める
//! @param  [in] In スキンメッシュの頂点
//! @return スキニング後の位置
//! @detail 法線を使わない影生成パスなどのため、法線には仮の値を渡します。
//----------------------------------------------------------------------------
float4 SkinPositionHybrid(VSONESKIN_IN In)
{
    return SkinVertexHybrid(In, float3(0.0f, 1.0f, 0.0f)).position;
}
