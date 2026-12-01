//----------------------------------------------------------------------------
//! @file  C3DShape.h
//! @brief 球・円錐・箱・円柱・線分・カプセルを、大きさと色を指定して描く図形クラス群
//----------------------------------------------------------------------------
#pragma once

#include <string>
#include "CommonTypes.h"
#include "transform.h"

//============================================================================
//! 3D図形の抽象基底クラス
//! @detail 線分以外の派生クラスは図形の大きさを保持し、描画のときに単位の大きさのメッシュへ拡大を掛けて描きます。
//============================================================================
class C3DShape {
protected:
    //! 最初のインスタンスの生成のときにだけ、全図形の描画リソースを作成するためのフラグ
    static bool m_first;
public:
    //  最初の1回だけ、全図形の描画リソースを作成する
    C3DShape();

    virtual ~C3DShape() {}

    //  SRT の回転と位置で図形を描く
    //! @param [in] srt 回転と位置。拡大率の扱いは派生クラスごとに異なる
    //! @param [in] col 描画色
    virtual void Draw(SRT srt, Color col) = 0;

    //  ワールド行列で変換した図形を描く
    //! @param [in] mtx 図形の大きさを含まないワールド行列
    //! @param [in] col 描画色
    virtual void Draw(Matrix4x4 mtx, Color col) = 0;

    //  図形の大きさを設定する
    //! @param [in] radius 半径。箱では幅
    //! @param [in] height 高さ
    //! @param [in] depth  奥行き。箱以外では使わない
    virtual void SetSize(float radius, float height, float depth) = 0;

    //  図形の種類を表す名前を返す
    //! @return "Sphere" や "Box" のような、クラス名と同じ英語の名前
    virtual std::string getName() const = 0;
};

//============================================================================
//! 球
//============================================================================
class Sphere : public C3DShape {
private:
    float m_radius;    //!< 半径
public:
    Sphere(float r) : m_radius(r) {}

    //  SRT の拡大率を半径に置き換えて描く
    void Draw(SRT srt, Color col) override;

    //  ワールド行列で変換した球を描く
    void Draw(Matrix4x4 mtx, Color col) override;

    void SetRadius(float r) {
        m_radius = r;
    }

    //  radius だけを使い、height と depth は使わない
    void SetSize(float radius, float height=0 ,float depth=0) override {
        m_radius = radius;
    }

    std::string getName() const override {
        return "Sphere";
    }
};

//============================================================================
//! 円錐
//============================================================================
class Cone : public C3DShape {
private:
    float m_radius;    //!< 底面の半径
    float m_height;    //!< 底面から頂点までの高さ
public:
    Cone(float r, float h) : m_radius(r), m_height(h) {}

    //  SRT の拡大率を半径と高さに置き換えて描く
    void Draw(SRT srt, Color col) override;

    //  ワールド行列で変換した円錐を描く
    void Draw(Matrix4x4 mtx, Color col);

    //  depth は使わない
    void SetSize(float radius, float height, float depth) override {
        m_height = height;
        m_radius = radius;
    }

    std::string getName() const override {
        return "Cone";
    }
};

//============================================================================
//! 中心を原点に置いた直方体
//============================================================================
class Box : public C3DShape {
private:
    float m_width;     //!< X 方向の大きさ
    float m_height;    //!< Y 方向の大きさ
    float m_depth;     //!< Z 方向の大きさ
public:
    Box(float w, float h, float d) : m_width(w), m_height(h), m_depth(d) {}

    //  SRT の拡大率を幅・高さ・奥行きに置き換えて描く
    void Draw(SRT srt, Color col) override;

    //  ワールド行列で変換した箱を描く
    void Draw(Matrix4x4 mtx, Color col);

    //  照明による面ごとの明暗を付けず、指定色のまま描く
    //! @param [in] srt 回転と位置。拡大率は幅・高さ・奥行きに置き換えられる
    //! @param [in] col 全ての面に使う色
    void DrawUnlit(SRT srt, Color col);

    void SetSize(float width, float height, float depth) override {
        m_width = width;
        m_height = height;
        m_depth = depth;
    }

    std::string getName() const override {
        return "Box";
    }
};

//============================================================================
//! 円柱
//============================================================================
class Cylinder : public C3DShape {
private:
    float m_radius;    //!< 底面の半径
    float m_height;    //!< 高さ
public:
    Cylinder(float r, float h) : m_radius(r), m_height(h) {}

    //  SRT の拡大率を半径と高さに置き換えて描く
    void Draw(SRT srt, Color col) override;

    //  ワールド行列で変換した円柱を描く
    void Draw(Matrix4x4 mtx, Color col) override;

    //  depth は使わない
    void SetSize(float radius, float height,float depth =0 ) override {
        m_height = height;
        m_radius = radius;
    }

    float GetRadius() const {
        return m_radius;
    }

    float GetHeight() const {
        return m_height;
    }

    std::string getName() const override {
        return "Cylinder";
    }
};

//============================================================================
//! 始点と終点を結ぶ線分
//! @detail 始点、終点、方向、長さは生成のときに決まり、あとから変えられません。
//============================================================================
class Segment : public C3DShape {
private:
    Vector3 m_start;     //!< 始点
    Vector3 m_end;       //!< 終点
    Vector3 m_direction; //!< 始点から終点へ向かうベクトル。正規化していない
    float m_length;      //!< 始点から終点までの距離
    float m_width{2};    //!< 線の太さ。SetLineWidth へ渡す値
public:
    Segment(Vector3 s,Vector3 e):m_start(s),m_end(e),m_direction(e-s),m_length((e-s).Length()){}

    void SetWidth(float w) {
        m_width = w;
    }

    //  SRT は使わず、生成のときの始点と方向のまま描く
    void Draw(SRT srt, Color col) override;

    //  始点と終点を行列で変換して描く。長さは生成のときの値を使う
    void Draw(Matrix4x4 mtx, Color col) override;

    //  線分の大きさは生成のときに決まるため、何もしない
    void SetSize(float radius, float height, float depth) override {
    }

    std::string getName() const override {
        return "Segment";
    }
};

//============================================================================
//! 円柱の両端に球を付けたカプセル
//! @detail Draw(Matrix4x4, Color) では、行列の原点と、そこから Y 方向へ m_height 離れた位置に球の中心を置きます。
//============================================================================
class Capsule : public C3DShape {
private:
    float m_radius;    //!< 円柱と両端の球の半径
    float m_height;    //!< 円柱の高さ。両端の球の中心の間の距離
public:
    Capsule(float r, float h) : m_radius(r), m_height(h) {}

    void SetRadius(float r) {
        m_radius = r;
    }

    //  depth は使わない
    void SetSize(float radius, float height ,float depth=0) override{
        m_height = height;
        m_radius = radius;
    }

    float GetHeight() const {
        return m_height;
    }

    float GetRadius() const {
        return m_radius;
    }

    //  SRT の拡大率を半径と高さに置き換えて、円柱だけを描く。両端の球は描かない
    void Draw(SRT srt, Color col) override;

    //  円柱と両端の球を描く
    void Draw(Matrix4x4 mtx, Color col) override;

    std::string getName() const override {
        return "Capsule";
    }
};
