// エフェクト(火花・炎・煙・剣の軌跡)用の頂点シェーダー。
// 頂点の NORMAL と BONEWEIGHT は本来の意味では使わず、エフェクト用の付加情報の入れ物にしている。
//   Normal.x     … テクスチャ配列の何枚目を使うか(負ならテクスチャなし=全面1)
//   Normal.y     … 加算の度合い(1=加算で光る、0=半透明で光らない。間の値も可)
//   Normal.z     … 濃いところを白へ寄せる量(炎や火花の芯)
//   BoneWeight.x … にじむ光(グロー)の強さ
//   BoneWeight.y … ちぎれ具合(0=そのまま、1に近いほど薄い所から欠けて消える)
//   BoneWeight.z … 揺らぎ(画像をゆがめる量。炎の揺らめき)
//   BoneWeight.w … 揺らぎ・ちぎれの模様をずらす値(粒ごとに変え、時間で進める)
#include "common.hlsl"

struct EFFECT_VS_IN
{
    float4 Position   : POSITION0;
    float4 Normal     : NORMAL0;
    float4 Diffuse    : COLOR0;
    float2 TexCoord   : TEXCOORD0;
    int4   BoneIndex  : BONEINDEX;
    float4 BoneWeight : BONEWEIGHT;
};

struct EFFECT_PS_IN
{
    float4 Position : SV_POSITION;
    float4 Diffuse  : COLOR0;
    float2 TexCoord : TEXCOORD0;
    float3 Params   : TEXCOORD1;
    float4 Params2  : TEXCOORD2;
};

EFFECT_PS_IN main(in EFFECT_VS_IN In)
{
    EFFECT_PS_IN Out;
    matrix wvp = mul(World, View);
    wvp = mul(wvp, Projection);
    Out.Position = mul(float4(In.Position.xyz, 1.0f), wvp);
    Out.Diffuse = In.Diffuse;
    Out.TexCoord = In.TexCoord;
    Out.Params = In.Normal.xyz;
    Out.Params2 = In.BoneWeight;
    return Out;
}
