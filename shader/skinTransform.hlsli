// 本描画と影描画で共有するスキニング処理。
// 行ベクトル規約(pos = mul(pos, M))に合わせている。

// DQSの混合比率。0.0で完全なLBS、1.0で完全なDQS。
static const float DQS_BLEND = 0.75f;

// 剛体変換行列から回転クォータニオンを取り出す。
// 拡大を含む行列をそのまま渡すと回転が狂うので、呼ぶ側で拡大を除いておくこと。
// 戻り値は (x, y, z, w)。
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

// クォータニオンの積。(x, y, z, w) 表現。
float4 QuaternionMultiply(float4 a, float4 b)
{
    return float4(
        a.w * b.xyz + b.w * a.xyz + cross(a.xyz, b.xyz),
        a.w * b.w - dot(a.xyz, b.xyz));
}

// クォータニオンでベクトルを回す。
float3 RotateByQuaternion(float4 q, float3 v)
{
    return v + 2.0f * cross(q.xyz, cross(q.xyz, v) + q.w * v);
}

// スキニング結果。位置と法線を同じ計算から得る。
struct SkinnedVertex
{
    float4 position;
    float3 normal;
};

// 骨を1本ずつ足し込んでいく途中の値(AddSkinBone で足し、FinishSkinBlend で頂点にする)。
struct SkinBlend
{
    float4x4 lbsMatrix;
    float weightSum;
    float4 blendedReal;
    float4 blendedDual;
    float blendedScale;
    float4 referenceQuat;
    bool hasReference;
};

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

// 頂点の骨のうち i 番目を使うか(番号が表の外、または重みが0の骨は飛ばす)。
bool IsSkinBoneUsed(VSONESKIN_IN In, int i)
{
    return In.BoneIndex[i] >= 0 &&
        In.BoneIndex[i] < MAX_BONE &&
        In.BoneWeight[i] > 0.0f;
}

// 骨1本を重み付きで足す。
void AddSkinBone(inout SkinBlend blend, float4x4 boneMatrix, float weight)
{
    blend.lbsMatrix += boneMatrix * weight;
    blend.weightSum += weight;

    // 拡大を除いてから回転を取り出す。平行移動はそのまま使う(拡大後の骨の位置が入っている)。
    float scale = length(boneMatrix[0].xyz);
    blend.blendedScale += scale * weight;
    float inverseScale = 1.0f / max(scale, 0.0001f);
    float4x4 rotationMatrix = boneMatrix;
    rotationMatrix[0].xyz *= inverseScale;
    rotationMatrix[1].xyz *= inverseScale;
    rotationMatrix[2].xyz *= inverseScale;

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

    float3 translation = boneMatrix[3].xyz;
    float4 dual = 0.5f * QuaternionMultiply(float4(translation, 0.0f), real);
    blend.blendedReal += real * weight;
    blend.blendedDual += dual * weight;
}

/**
 * 本描画と影描画で共有するLBS/DQSハイブリッドのスキニング。足し終えた骨から頂点の位置と法線を求める。
 *
 * 法線も同じボーンの重みで変形させる。以前は法線をワールド行列だけで変換しており、
 * ボーンをどれだけ動かしても陰影が追従しなかった(体を捻っても明暗が変わらない)。
 * DQS側は剛体回転なので、混合した回転クォータニオンで法線を回すだけでよい。
 *
 * ボーンの一様な拡大にも対応する(飛来の場面でドラゴンの翼の骨を拡大している)。
 * デュアルクォータニオンは回転と平行移動しか表せないので、拡大は別に混ぜて、回す前の頂点へ掛ける。
 * 骨ごとの非一様な拡大には対応していない。
 */
SkinnedVertex FinishSkinBlend(SkinBlend blend, VSONESKIN_IN In, float3 localNormal)
{
    SkinnedVertex result;
    if (blend.weightSum <= 0.0001f)
    {
        // ウェイトを持たない頂点は元のまま。
        result.position = In.Position;
        result.normal = localNormal;
        return result;
    }

    float4x4 identity = (float4x4) 0;
    identity[0][0] = 1.0f;
    identity[1][1] = 1.0f;
    identity[2][2] = 1.0f;
    identity[3][3] = 1.0f;

    // 4ウェイトへの切り捨てで不足した分を恒等変換で補う。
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
    // 法線は平行移動の影響を受けないので、行列の回転部分だけを使う。
    // 拡大の分だけ長くなると、下の混合でDQS側より強く効いてしまうので元の長さへ戻す。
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
        // DQSは剛体変換なので、法線は同じ回転を掛けるだけでよい。
        dqsNormal = RotateByQuaternion(real, localNormal);
    }

    result.position = lerp(lbsPosition, dqsPosition, DQS_BLEND);
    float3 blendedNormal = lerp(lbsNormal, dqsNormal, DQS_BLEND);
    // 補間で長さが崩れるため正規化する。ゼロ長になった場合は元の法線へ戻す。
    float normalLength = length(blendedNormal);
    result.normal = normalLength > 0.0001f
        ? blendedNormal / normalLength
        : localNormal;
    return result;
}

/**
 * 今のフレームの骨(BoneMatrix)でスキニングする。
 *
 * 骨は表から直接読み、ループは展開させない([loop])。
 * 以前は4本の骨をいったんローカル配列へ写し、ループも4回分に展開されていた。
 * 中身は同じなのにコンパイルが重く、この処理を使う3つのシェーダー(本描画・影・モーションブラー)だけで
 * 約8秒かかり、保存ファイルの無い初回起動とローディングが長くなっていた。
 * モーションブラーで前のフレームの骨を使うときも、同じ形で PreviousBoneMatrix から足す。
 */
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

// 位置だけが必要な場合(影生成パスなど)。
float4 SkinPositionHybrid(VSONESKIN_IN In)
{
    return SkinVertexHybrid(In, float3(0.0f, 1.0f, 0.0f)).position;
}
