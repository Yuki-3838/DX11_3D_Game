//----------------------------------------------------------------------------
//! @file   CMeshRenderer.h
//! @brief  CMesh の頂点とインデックスを GPU のバッファへ置き、インデックス付きで描画するクラス
//----------------------------------------------------------------------------
#pragma once

#include    "CVertexBuffer.h"
#include    "CIndexBuffer.h"
#include    "CMesh.h"

//============================================================================
//! CMesh の頂点とインデックスを GPU のバッファへ置き、インデックス付きで描画するクラス
//! @detail シェーダーとマテリアルの設定はこのクラスでは行わないため、描画の前に呼び出し側で設定してください。
//============================================================================
class CMeshRenderer {
protected:
    //--------------------------------------------------------------
    //! @name GPU のバッファ
    //--------------------------------------------------------------
    //!@{

    CVertexBuffer<VERTEX_3D>    m_VertexBuffer;
    CIndexBuffer                m_IndexBuffer;
    int                         m_IndexNum = 0;     //!< Init で渡されたメッシュのインデックスの総数

    //!@}

public:
    //--------------------------------------------------------------
    //! @name 初期化
    //--------------------------------------------------------------
    //!@{

    //  派生クラスを基底クラスのポインターから破棄できるようにする仮想デストラクター
    virtual ~CMeshRenderer(){}

    //  メッシュの頂点とインデックスから GPU のバッファを作る
    //! @param [in] mesh 頂点とインデックスを生成済みのメッシュ。呼び出しの後は参照を保持しない
    virtual void Init(CMesh& mesh)
    {
        m_VertexBuffer.Create(mesh.GetVertices());
        m_IndexBuffer.Create(mesh.GetIndices());
        m_IndexNum = static_cast<int>(mesh.GetIndices().size());
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 描画
    //--------------------------------------------------------------
    //!@{

    //  指定のトポロジーと、このクラスの頂点バッファとインデックスバッファを入力アセンブラーに設定する
    //! @param [in] primtype 頂点の並びの解釈 (三角形リスト、線など)
    virtual void BeforeDraw(D3D_PRIMITIVE_TOPOLOGY primtype)
    {
        ID3D11DeviceContext* devicecontext;

        devicecontext = Renderer::GetDeviceContext();

        devicecontext->IASetPrimitiveTopology(primtype);

        m_VertexBuffer.SetGPU();
        m_IndexBuffer.SetGPU();
    }

    //  三角形リストのトポロジーと、このクラスの頂点バッファとインデックスバッファを入力アセンブラーに設定する
    virtual void BeforeDraw()
    {
        ID3D11DeviceContext* devicecontext;

        devicecontext = Renderer::GetDeviceContext();

        devicecontext->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

        m_VertexBuffer.SetGPU();
        m_IndexBuffer.SetGPU();
    }

    //  インデックスバッファの一部の範囲だけを描画する。BeforeDraw を先に呼び出しておく
    //! @param [in] indexnum        描画するインデックスの数
    //! @param [in] baseindex       インデックスバッファ内の読み出しを始める位置
    //! @param [in] basevertexindex 各インデックスの値に足す頂点の位置
    virtual void DrawSubset(unsigned int indexnum,unsigned int baseindex,unsigned int basevertexindex )
    {
        Renderer::GetDeviceContext()->DrawIndexed(
            indexnum,
            baseindex,
            basevertexindex);
    }

    //  インデックスバッファの全体を三角形リストとして描画する
    virtual void Draw()
    {
        BeforeDraw();

        Renderer::GetDeviceContext()->DrawIndexed(
            m_IndexNum,                             // 三角形リストのため、三角形の数の 3 倍
            0,                                      // インデックスバッファの先頭から読み出す
            0);                                     // インデックスの値をそのまま頂点の位置として使う
    }

    //  インデックスバッファを指定のトポロジーで描画する
    //! @param [in] primtype 頂点の並びの解釈 (三角形リスト、線など)
    virtual void Draw(D3D_PRIMITIVE_TOPOLOGY primtype)
    {
        BeforeDraw(primtype);

        Renderer::GetDeviceContext()->DrawIndexed(
            m_IndexNum*2,
            0,                                      // インデックスバッファの先頭から読み出す
            0);                                     // インデックスの値をそのまま頂点の位置として使う
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 更新
    //--------------------------------------------------------------
    //!@{

    //  頂点バッファの内容を書き換える。インデックスバッファは書き換えない
    //! @param [in] vertices 新しい頂点。要素数は Init で渡したメッシュの頂点数以下にする
    void Modify(const std::vector<VERTEX_3D>& vertices)
    {
        m_VertexBuffer.Modify(vertices);
    }

    //!@}
};
