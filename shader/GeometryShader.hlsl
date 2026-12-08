//----------------------------------------------------------------------------
//! @file   GeometryShader.hlsl
//! @brief  デバッグ表示の線分を、画面上で指定した太さの四角形 (三角形2枚) へ広げるジオメトリステージ
//----------------------------------------------------------------------------
#include "common.hlsl"

//----------------------------------------------------------------------------
//! 線分の両端を、画面上で線の向きに直交する方向へ広げた四角形を出力する
//! @param  [in]     input        線分の両端の頂点。Position はクリップ空間の位置
//! @param  [in,out] OutputStream 四角形を作る三角形2枚の頂点 (6個) の追加先
//! @detail 線の太さは cbuffer LINEWIDTH (b6) の LineWidth で、C++ 側の対応は system/LineDrawer.cpp の LINEWIDTHCBUFFER です。
//----------------------------------------------------------------------------
[maxvertexcount(6)]
void main(line PS_IN input[2], inout TriangleStream<PS_IN> OutputStream)
{
    PS_IN output;
    // ShadowCoord はピクセルステージで読み出されるため値を入れる。デバッグ表示の線は影を受けないため 0 にする。w が 0 以下の座標は CalcShadowVisibility で影なしとして扱われる
    output.ShadowCoord = float4(0.0f, 0.0f, 0.0f, 0.0f);
    // LineWidth が 0.1 より大きい値は画素に近い単位 (2〜3 程度) として扱い、0.0015 を掛けて NDC の幅にする。0.1 以下の値は NDC の幅としてそのまま使う
    float thickness = LineWidth > 0.1f ? LineWidth * 0.0015f : LineWidth;

    // 線の向きと幅は NDC で求める。クリップ座標のまま幅の分をずらすと、遠くの線は点のように細くなり、近くの線は太い帯になる
    float w0 = max(abs(input[0].Position.w), 0.00001f);
    float w1 = max(abs(input[1].Position.w), 0.00001f);
    float2 p0 = input[0].Position.xy / w0;
    float2 p1 = input[1].Position.xy / w1;
    float2 delta = p1 - p0;
    float deltaLength = max(length(delta), 0.00001f);
    float2 dir = delta / deltaLength;

    // 線の向きに直交する、NDC での幅の分のずらし量
    float2 normal = float2(-dir.y, dir.x) * thickness;

    // ずらし量に w を掛けてクリップ座標へ戻し、線の両端を幅の方向の両側へ広げる
    float4 pos1 = input[0].Position + float4(normal * w0, 0.0, 0.0);
    float4 pos2 = input[0].Position - float4(normal * w0, 0.0, 0.0);
    float4 pos3 = input[1].Position + float4(normal * w1, 0.0, 0.0);
    float4 pos4 = input[1].Position - float4(normal * w1, 0.0, 0.0);

    // 始点側の2頂点と終点側の1頂点で作る三角形。色は始点の頂点色
    output.Position = pos1;
    output.Diffuse = input[0].Diffuse;
    output.TexCoord.xy = 0.0f;
    OutputStream.Append(output);

    output.Position = pos2;
    output.Diffuse = input[0].Diffuse;
    output.TexCoord.xy = 0.0f;
    OutputStream.Append(output);

    output.Position = pos3;
    output.Diffuse = input[0].Diffuse;
    output.TexCoord.xy = 0.0f;
    OutputStream.Append(output);

    // 四角形の残りを埋める三角形。色は終点の頂点色
    output.Position = pos2;
    output.Diffuse = input[1].Diffuse;
    output.TexCoord.xy = 0.0f;
    OutputStream.Append(output);

    output.Position = pos4;
    output.Diffuse = input[1].Diffuse;
    output.TexCoord.xy = 0.0f;
    OutputStream.Append(output);

    output.Position = pos3;
    output.Diffuse = input[1].Diffuse;
    output.TexCoord.xy = 0.0f;
    OutputStream.Append(output);

    OutputStream.RestartStrip();
}
