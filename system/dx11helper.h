//----------------------------------------------------------------------------
//! @file   dx11helper.h
//! @brief  シェーダーのコンパイルと、Direct3D 11 のシェーダー・バッファ・ビューの作成をまとめた関数群
//----------------------------------------------------------------------------
#pragma once

#include    <d3dcompiler.h>
#include    <locale.h>
#include    <d3d11.h>
#include    <memory>
#include    <string>

//  ファイルの拡張子が cso ならコンパイル済みのバイトコードを読み込み、それ以外ならソースをコンパイルする
//! @param  [in]  szFileName       シェーダーのファイルのパス
//! @param  [in]  szEntryPoint     エントリ関数の名前。cso の場合は使わない
//! @param  [in]  szShaderModel    シェーダーモデル (vs_5_0 など)。cso の場合は使わない
//! @param  [out] ShaderObject     バイトコードの先頭。cso の場合は関数内の static の配列を指し、次の呼び出しで書き換わる
//! @param  [out] ShaderObjectSize バイトコードの大きさ (バイト)
//! @param  [out] ppBlobOut        コンパイルしたバイトコード。cso の場合は nullptr。解放は呼び出し側で行う
//! @retval S_OK   成功
//! @retval E_FAIL ファイルの読み込みかコンパイルに失敗した
HRESULT CompileShader(const char* szFileName,
    LPCSTR szEntryPoint, 
    LPCSTR szShaderModel, 
    void** ShaderObject, 
    size_t& ShaderObjectSize, 
    ID3DBlob** ppBlobOut);

//  HLSL のソースファイルをコンパイルする。同じプロセスで同じ条件のコンパイル結果があれば、それを返す
//! @param  [in]  szFileName    シェーダーのソースファイルのパス
//! @param  [in]  szEntryPoint  エントリ関数の名前
//! @param  [in]  szShaderModel シェーダーモデル (vs_5_0 など)
//! @param  [out] ppBlobOut     コンパイルしたバイトコード。解放は呼び出し側で行う
//! @return コンパイルの HRESULT。失敗した場合はエラーの内容をメッセージボックスで表示する
HRESULT CompileShaderFromFile(
    const char* szFileName, 
    LPCSTR szEntryPoint, 
    LPCSTR szShaderModel, 
    ID3DBlob** ppBlobOut);

//  UpdateSubresource で書き換える定数バッファを作る
//! @param  [in]  device          バッファを作るデバイス
//! @param  [in]  bytesize        バッファの大きさ (バイト)。16 の倍数にする
//! @param  [out] pConstantBuffer 作った定数バッファ
//! @retval true  作成できた
//! @retval false 作成に失敗した。メッセージボックスで通知する
bool CreateConstantBuffer(
    ID3D11Device* device,
    unsigned int bytesize,
    ID3D11Buffer** pConstantBuffer
    );

//  Map で CPU から書き換える定数バッファを作る
//! @param  [in]  device          バッファを作るデバイス
//! @param  [in]  bytesize        バッファの大きさ (バイト)。16 の倍数にする
//! @param  [out] pConstantBuffer 作った定数バッファ
//! @retval true  作成できた
//! @retval false 作成に失敗した。メッセージボックスで通知する
bool CreateConstantBufferWrite(
    ID3D11Device* device,
    unsigned int bytesize,
    ID3D11Buffer** pConstantBuffer
);

//  32 ビットのインデックスを並べたインデックスバッファを作る。作成後は書き換えない
//! @param  [in]  device       バッファを作るデバイス
//! @param  [in]  indexnum     インデックスの数
//! @param  [in]  indexdata    unsigned int のインデックスの配列の先頭
//! @param  [out] pIndexBuffer 作ったインデックスバッファ
//! @retval true  作成できた
//! @retval false 作成に失敗した。メッセージボックスで通知する
bool CreateIndexBuffer(
    ID3D11Device* device,
    unsigned int indexnum,
    void* indexdata,
    ID3D11Buffer** pIndexBuffer);

//  作成後は書き換えない頂点バッファを作る
//! @param  [in]  device        バッファを作るデバイス
//! @param  [in]  stride        1頂点の大きさ (バイト)
//! @param  [in]  vertexnum     頂点の数
//! @param  [in]  vertexdata    頂点の配列の先頭。バッファの初期値になる
//! @param  [out] pVertexBuffer 作った頂点バッファ
//! @retval true  作成できた
//! @retval false 作成に失敗した。メッセージボックスで通知する
bool CreateVertexBuffer(
    ID3D11Device* device,
    unsigned int stride,
    unsigned int vertexnum,
    void* vertexdata,
    ID3D11Buffer** pVertexBuffer
    );

//  Map で CPU から書き換える頂点バッファを作る
//! @param  [in]  device        バッファを作るデバイス
//! @param  [in]  stride        1頂点の大きさ (バイト)
//! @param  [in]  vertexnum     頂点の数
//! @param  [in]  vertexdata    頂点の配列の先頭。バッファの初期値になる
//! @param  [out] pVertexBuffer 作った頂点バッファ
//! @retval true  作成できた
//! @retval false 作成に失敗した。メッセージボックスで通知する
bool CreateVertexBufferWrite(
    ID3D11Device* device,
    unsigned int stride,
    unsigned int vertexnum,
    void* vertexdata,
    ID3D11Buffer** pVertexBuffer
);

//  コンピュートシェーダーから書き込める頂点バッファを作る。バイト単位で読み書きする RAW ビューを許可する
//! @param  [in]  device        バッファを作るデバイス
//! @param  [in]  stride        1頂点の大きさ (バイト)
//! @param  [in]  vertexnum     頂点の数
//! @param  [in]  vertexdata    頂点の配列の先頭。バッファの初期値になる
//! @param  [out] pVertexBuffer 作った頂点バッファ
//! @retval true  作成できた
//! @retval false 作成に失敗した。メッセージボックスで通知する
bool CreateVertexBufferUAV(
    ID3D11Device* device,
    unsigned int stride,
    unsigned int vertexnum,
    void* vertexdata,
    ID3D11Buffer** pVertexBuffer
    );

//  シェーダーから読み書きできる構造化バッファ (RWStructuredBuffer) を作る
//! @param  [in]  device            バッファを作るデバイス
//! @param  [in]  stride            要素1つの大きさ (バイト)
//! @param  [in]  num               要素の数
//! @param  [in]  data              要素の配列の先頭。nullptr の場合は初期値を与えない
//! @param  [out] pStructuredBuffer 作った構造化バッファ
//! @retval true  作成できた
//! @retval false 作成に失敗した。メッセージボックスで通知する
bool CreateStructuredBuffer(
    ID3D11Device* device,
    unsigned int stride,
    unsigned int num,
    void* data,
    ID3D11Buffer** pStructuredBuffer
    );

//  GPU のバッファの内容を CPU から読み出すため、同じ大きさのステージングバッファを作って内容を複製する
//! @param  [in] device        バッファを作るデバイス
//! @param  [in] devicecontext 複製に使うデバイスコンテキスト
//! @param  [in] pBuffer       複製元のバッファ
//! @retval nullptr 作成に失敗した
//! @detail 戻り値の解放は呼び出し側で Release を呼んで行ってください。
ID3D11Buffer* CreateAndCopyToBuffer(
    ID3D11Device* device,
    ID3D11DeviceContext* devicecontext,
    ID3D11Buffer* pBuffer
    );

//  RAW ビューを許可したバッファか構造化バッファから、シェーダーリソースビューを作る
//! @param  [in]  device  ビューを作るデバイス
//! @param  [in]  pBuffer 対象のバッファ
//! @param  [out] ppSRV   作ったシェーダーリソースビュー
//! @retval true  作成できた
//! @retval false どちらの種類でもないバッファ、または作成に失敗した
bool CreateShaderResourceView(
    ID3D11Device* device,
    ID3D11Buffer* pBuffer,
    ID3D11ShaderResourceView** ppSRV);

//  RAW ビューを許可したバッファか構造化バッファから、アンオーダードアクセスビューを作る
//! @param  [in]  device  ビューを作るデバイス
//! @param  [in]  pBuffer 対象のバッファ
//! @param  [out] ppUAV   作ったアンオーダードアクセスビュー
//! @retval true  作成できた
//! @retval false どちらの種類でもないバッファ、または作成に失敗した
bool CreateUnOrderAccessView(
    ID3D11Device* device,
    ID3D11Buffer* pBuffer,
    ID3D11UnorderedAccessView** ppUAV);

//  頂点シェーダーと、その入力に合わせた入力レイアウトを作る
//! @param  [in]  device         シェーダーを作るデバイス
//! @param  [in]  szFileName     シェーダーのファイルのパス。拡張子が cso ならコンパイル済みのバイトコードとして読み込む
//! @param  [in]  szEntryPoint   エントリ関数の名前
//! @param  [in]  szShaderModel  シェーダーモデル (vs_5_0 など)
//! @param  [in]  layout         頂点の要素の定義の配列
//! @param  [in]  numElements    layout の要素の数
//! @param  [out] ppVertexShader 作った頂点シェーダー
//! @param  [out] ppVertexLayout 作った入力レイアウト
//! @retval true  作成できた
//! @retval false コンパイルか作成に失敗した
bool CreateVertexShader(ID3D11Device* device,
    const char* szFileName,
    LPCSTR szEntryPoint,
    LPCSTR szShaderModel,
    D3D11_INPUT_ELEMENT_DESC* layout,
    unsigned int numElements,
    ID3D11VertexShader** ppVertexShader,
    ID3D11InputLayout**  ppVertexLayout);


//  ピクセルシェーダーを作る
//! @param  [in]  device        シェーダーを作るデバイス
//! @param  [in]  szFileName    シェーダーのファイルのパス。拡張子が cso ならコンパイル済みのバイトコードとして読み込む
//! @param  [in]  szEntryPoint  エントリ関数の名前
//! @param  [in]  szShaderModel シェーダーモデル (ps_5_0 など)
//! @param  [out] ppPixelShader 作ったピクセルシェーダー
//! @retval true  作成できた
//! @retval false コンパイルか作成に失敗した
bool CreatePixelShader(ID3D11Device* device,
    const char* szFileName,
    LPCSTR szEntryPoint,
    LPCSTR szShaderModel,
    ID3D11PixelShader** ppPixelShader);

//  ジオメトリシェーダーを作る
//! @param  [in]  device           シェーダーを作るデバイス
//! @param  [in]  szFileName       シェーダーのファイルのパス。拡張子が cso ならコンパイル済みのバイトコードとして読み込む
//! @param  [in]  szEntryPoint     エントリ関数の名前
//! @param  [in]  szShaderModel    シェーダーモデル (gs_5_0 など)
//! @param  [out] ppGeometryShader 作ったジオメトリシェーダー
//! @retval true  作成できた
//! @retval false コンパイルか作成に失敗した
bool CreateGeometryShader(ID3D11Device* device,
    const char* szFileName,
    LPCSTR szEntryPoint,
    LPCSTR szShaderModel,
    ID3D11GeometryShader** ppGeometryShader);

//  パスから、最後の区切り文字より後ろのファイル名を拡張子付きで取り出す
//! @param  [in] fullpath ファイルのパス。拡張子 (.) を含める
//! @param  [in] split    フォルダーの区切り文字 ('\\' や '/')
//! @return 拡張子付きのファイル名
std::string ExtractFileName(std::string fullpath, char split);