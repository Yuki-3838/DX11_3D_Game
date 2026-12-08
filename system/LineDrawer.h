//----------------------------------------------------------------------------
//! @file   LineDrawer.h
//! @brief  デバッグ表示用の太さを持つ線分の描画
//----------------------------------------------------------------------------
#pragma once

#include    "CommonTypes.h"

//  線分の描画に使うメッシュ・マテリアル・シェーダー・線の太さの定数バッファーを作る
void LineDrawerInit();

//  始点から指定の向きへ指定の長さだけ伸びた線分を描画する
//! @param  [in] length    線の長さ（ワールド座標の単位）
//! @param  [in] start     始点（ワールド座標）
//! @param  [in] direction 線の向き。長さは問わず、メッシュの作成時に正規化される
//! @param  [in] col       線の色。マテリアルの拡散色として設定する
//! @detail 線の太さは、この呼び出しより前に SetLineWidth で設定した値が使われます。
void LineDrawerDraw(
    float length,
    Vector3 start,
    Vector3 direction,
    Color col);

//  以降に描画する線分の太さを設定する。引数が 0.1 以下なら NDC での幅、0.1 より大きければ画素に近い単位として扱われる
void SetLineWidth(float);
