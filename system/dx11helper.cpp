//----------------------------------------------------------------------------
//! @file   dx11helper.cpp
//! @brief  シェーダーのコンパイルと、Direct3D 11 のシェーダー・バッファ・ビューの作成をまとめた関数群
//----------------------------------------------------------------------------
#include    <vector>
#include    <string>
#include    "dx11helper.h"
#include    "ShaderBlobCache.h"

#pragma comment(lib,"d3dcompiler.lib")

//----------------------------------------------------------------------------
//! パスから、最後の区切り文字より後ろのファイル名を拡張子付きで取り出す
//----------------------------------------------------------------------------
std::string ExtractFileName(std::string fullpath, char split)
{
    // 例: "C:\\aaa\\bbb.txt" では path_i が 7、ext_i が 10 になる
    unsigned int path_i = static_cast<unsigned int>(fullpath.find_last_of(split) + 1);
    unsigned int ext_i = static_cast<unsigned int>(fullpath.find_last_of("."));
    std::string pathname = fullpath.substr(0, path_i + 1);
    std::string extname = fullpath.substr(ext_i, fullpath.size() - ext_i);
    std::string filename = fullpath.substr(path_i, ext_i - path_i);

    return filename + extname;
}

//----------------------------------------------------------------------------
//! ファイル名の最後の . より後ろの拡張子を、. を含めずに返す
//! @param  [in] filename ファイル名またはパス。拡張子 (.) を含める
//! @return 拡張子 (cso など)
//----------------------------------------------------------------------------
std::string GetFileExt(const char* filename) {
    std::string extname;

    std::string fullpathstr(filename);
    size_t ext_i = fullpathstr.find_last_of(".");
    extname = fullpathstr.substr(ext_i+1, fullpathstr.size() - ext_i);
    return extname;
}

//----------------------------------------------------------------------------
//! コンパイル済みのシェーダーファイル (cso) の全体をバイト列として読み込む
//! @param  [in]  csoName   ファイルのパス
//! @param  [out] byteArray 読み込んだバイト列。ファイルの大きさに合わせて作り直す
//! @retval true            読み込めた
//! @retval false           ファイルを開けなかった
//----------------------------------------------------------------------------
bool readShader(const char* csoName, std::vector<unsigned char>& byteArray)
{
    FILE* fp;
    int ret = fopen_s(&fp, csoName, "rb");
    if (ret != 0) {
        return false;
    }
    fseek(fp, 0, SEEK_END);
    int size = ftell(fp);
    byteArray.resize(size);
    fseek(fp, 0, SEEK_SET);

    fread(byteArray.data(), byteArray.size(), 1, fp);
    fclose(fp);

    return true;
}

//----------------------------------------------------------------------------
//! ファイルの拡張子が cso ならコンパイル済みのバイトコードを読み込み、それ以外ならソースをコンパイルする
//----------------------------------------------------------------------------
HRESULT CompileShader(const char* szFileName, LPCSTR szEntryPoint, LPCSTR szShaderModel, void** ShaderObject, size_t& ShaderObjectSize, ID3DBlob** ppBlobOut) {

    HRESULT hr;
    // 呼び出し側へバイトコードの先頭を返した後も中身が残るように、関数内の static に置く。次の cso の読み込みで書き換わる
    static std::vector<unsigned char> byteArray;
    *ppBlobOut = nullptr;

    std::string extname = GetFileExt(szFileName);
    if (extname == "cso") {
        bool sts = readShader(szFileName, byteArray);
        // 読み込みに失敗したことを、作業フォルダーの debug.txt へ追記して残す
        if (!sts) {
            FILE* fp;
            fopen_s(&fp, "debug.txt", "a");
            fprintf(fp, "file open error \n");
            fclose(fp);
            return E_FAIL;
        }
        *ShaderObject = byteArray.data();
        ShaderObjectSize = byteArray.size();
    }
    else {
        hr = CompileShaderFromFile(szFileName, szEntryPoint, szShaderModel, ppBlobOut);
        if (FAILED(hr)) {
            if (*ppBlobOut)(*ppBlobOut)->Release();
            return E_FAIL;
        }
        *ShaderObject = (*ppBlobOut)->GetBufferPointer();
        ShaderObjectSize = (*ppBlobOut)->GetBufferSize();
    }

    return S_OK;
}

//----------------------------------------------------------------------------
//! HLSL のソースファイルをコンパイルする。同じプロセスで同じ条件のコンパイル結果があれば、それを返す
//----------------------------------------------------------------------------
HRESULT CompileShaderFromFile(const char* szFileName, LPCSTR szEntryPoint, LPCSTR szShaderModel, ID3DBlob** ppBlobOut)
{
    // 同じプロセスの中で先にコンパイルしたバイトコードがあれば、コンパイルし直さずに使う (ShaderBlobCache.h 参照)
    const ShaderBlobCache::Key cacheKey = ShaderBlobCache::MakeKey(szFileName, szEntryPoint, szShaderModel);
    if (ShaderBlobCache::Find(cacheKey, ppBlobOut))
        return S_OK;

    ID3DBlob* p1 = nullptr;

    HRESULT hr = S_OK;

    WCHAR   filename[512];    // D3DCompileFromFile にはワイド文字のパスを渡すため、変換先を用意する。512 文字を超える部分は切り捨てる
    size_t  wLen = 0;
    int err = 0;

    // 日本語を含むパスをマルチバイト文字から正しく変換するため、ロケールを日本語にする
    setlocale(LC_ALL, "japanese");
    err = mbstowcs_s(&wLen, filename, 512, szFileName, _TRUNCATE);

    DWORD dwShaderFlags = D3DCOMPILE_ENABLE_STRICTNESS;
#if defined( DEBUG ) || defined( _DEBUG )
    // Debug ビルドではシェーダーにデバッグ情報を埋め込み、グラフィックスのデバッガーでソースの行を追えるようにする
    // 最適化は止めないため、Release ビルドと同じ動きのままデバッグできる
    dwShaderFlags |= D3DCOMPILE_DEBUG;
#endif

    ID3DBlob* pErrorBlob = nullptr;
    hr = D3DCompileFromFile(
        filename,
        nullptr,                            // プリプロセッサのマクロは定義しない
        D3D_COMPILE_STANDARD_FILE_INCLUDE,  // #include をソースファイルのフォルダーからの相対パスで解決する
        szEntryPoint,
        szShaderModel,
        dwShaderFlags,
        0,                                  // エフェクトファイルのコンパイルではないため使わない
        ppBlobOut,
        &pErrorBlob);
    if (FAILED(hr))
    {
        // コンパイルエラーの内容を、ファイルを直すための手掛かりとしてその場で表示する
        if (pErrorBlob != nullptr){
            MessageBox(NULL,
                (wchar_t*)pErrorBlob->GetBufferPointer(), L"Error", MB_OK);
        }
        if (pErrorBlob) pErrorBlob->Release();
        return hr;
    }
    if (pErrorBlob) pErrorBlob->Release();
    ShaderBlobCache::Store(cacheKey, *ppBlobOut);

    return S_OK;
}

//----------------------------------------------------------------------------
//! 頂点シェーダーと、その入力に合わせた入力レイアウトを作る
//----------------------------------------------------------------------------
bool CreateVertexShader(
    ID3D11Device* device,
    const char* szFileName,
    LPCSTR szEntryPoint,
    LPCSTR szShaderModel,
    D3D11_INPUT_ELEMENT_DESC* layout,
    unsigned int numElements,
    ID3D11VertexShader** ppVertexShader,
    ID3D11InputLayout**  ppVertexLayout) {

    HRESULT hr;

    ID3DBlob* pBlob = nullptr;

    void* ShaderObject;
    size_t  ShaderObjectSize;

    hr = CompileShader(szFileName, szEntryPoint, szShaderModel, &ShaderObject, ShaderObjectSize, &pBlob);
    if (FAILED(hr))
    {
        if (pBlob)pBlob->Release();
        return false;
    }

    hr = device->CreateVertexShader(ShaderObject, ShaderObjectSize, nullptr, ppVertexShader);
    if (FAILED(hr))
    {
        if (pBlob)pBlob->Release();
        return false;
    }

    // 入力レイアウトは頂点シェーダーの入力の宣言と照合して作るため、同じバイトコードを渡す
    hr = device->CreateInputLayout(
        layout,
        numElements,
        ShaderObject,
        ShaderObjectSize,
        ppVertexLayout);
    if (FAILED(hr)) {
        MessageBox(nullptr, L"CreateInputLayout error", L"error", MB_OK);
        pBlob->Release();
        return false;
    }

    return true;
}

//----------------------------------------------------------------------------
//! ピクセルシェーダーを作る
//----------------------------------------------------------------------------
bool CreatePixelShader(ID3D11Device* device,
    const char* szFileName,
    LPCSTR szEntryPoint,
    LPCSTR szShaderModel,
    ID3D11PixelShader** ppPixelShader) {

    HRESULT hr;

    ID3DBlob* pBlob = nullptr;

    void* ShaderObject;
    size_t  ShaderObjectSize;

    hr = CompileShader(szFileName, szEntryPoint, szShaderModel, &ShaderObject, ShaderObjectSize, &pBlob);
    if (FAILED(hr))
    {
        return false;
    }

    hr = device->CreatePixelShader(ShaderObject, ShaderObjectSize, nullptr, ppPixelShader);
    if (FAILED(hr))
    {
        if (pBlob)pBlob->Release();
        return false;
    }

    return true;
}

//----------------------------------------------------------------------------
//! ジオメトリシェーダーを作る
//----------------------------------------------------------------------------
bool CreateGeometryShader(ID3D11Device* device,
    const char* szFileName,
    LPCSTR szEntryPoint,
    LPCSTR szShaderModel,
    ID3D11GeometryShader** ppGeometryShader) {

    HRESULT hr;

    ID3DBlob* pBlob = nullptr;

    void* ShaderObject;
    size_t  ShaderObjectSize;

    hr = CompileShader(szFileName, szEntryPoint, szShaderModel, &ShaderObject, ShaderObjectSize, &pBlob);
    if (FAILED(hr))
    {
        return false;
    }

    hr = device->CreateGeometryShader(ShaderObject, ShaderObjectSize, nullptr, ppGeometryShader);
    if (FAILED(hr))
    {
        if (pBlob)pBlob->Release();
        return false;
    }

    return true;
}

//----------------------------------------------------------------------------
//! UpdateSubresource で書き換える定数バッファを作る
//----------------------------------------------------------------------------
bool CreateConstantBuffer(
    ID3D11Device* device,
    unsigned int bytesize,
    ID3D11Buffer** pConstantBuffer
    ){

    D3D11_BUFFER_DESC bd;

    ZeroMemory(&bd, sizeof(bd));
    bd.Usage = D3D11_USAGE_DEFAULT;                             // UpdateSubresource で書き換えるため、Map を使わない設定にする
    bd.ByteWidth = bytesize;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    bd.CPUAccessFlags = 0;                                      // CPU からは Map で読み書きしない

    HRESULT hr = device->CreateBuffer(&bd, nullptr, pConstantBuffer);
    if (FAILED(hr)){
        MessageBox(nullptr, L"CreateBuffer(constant buffer) error", L"Error", MB_OK);
        return false;
    }

    return true;
}

//----------------------------------------------------------------------------
//! Map で CPU から書き換える定数バッファを作る
//----------------------------------------------------------------------------
bool CreateConstantBufferWrite(
    ID3D11Device* device,
    unsigned int bytesize,
    ID3D11Buffer** pConstantBuffer
) {

    D3D11_BUFFER_DESC bd;

    ZeroMemory(&bd, sizeof(bd));
    bd.Usage = D3D11_USAGE_DYNAMIC;                             // Map で書き換えるため、CPU から書き込める設定にする
    bd.ByteWidth = bytesize;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;                 // Map での書き込みだけを許可する

    HRESULT hr = device->CreateBuffer(&bd, nullptr, pConstantBuffer);
    if (FAILED(hr)) {
        MessageBox(nullptr, L"CreateBuffer(constant buffer) error", L"Error", MB_OK);
        return false;
    }

    return true;
}

//----------------------------------------------------------------------------
//! 32 ビットのインデックスを並べたインデックスバッファを作る。作成後は書き換えない
//----------------------------------------------------------------------------
bool CreateIndexBuffer(
    ID3D11Device* device,
    unsigned int indexnum,
    void* indexdata,
    ID3D11Buffer** pIndexBuffer){

    D3D11_BUFFER_DESC bd;
    D3D11_SUBRESOURCE_DATA InitData;

    ZeroMemory(&bd, sizeof(bd));
    bd.Usage = D3D11_USAGE_DEFAULT;                             // 作成後は書き換えないため、GPU だけで読み書きする設定にする
    bd.ByteWidth = sizeof(unsigned int) * indexnum;             // インデックス1つが 32 ビットの前提の大きさ
    bd.BindFlags = D3D11_BIND_INDEX_BUFFER;
    bd.CPUAccessFlags = 0;                                      // CPU からは読み書きしない

    ZeroMemory(&InitData, sizeof(InitData));
    InitData.pSysMem = indexdata;

    HRESULT hr = device->CreateBuffer(&bd, &InitData, pIndexBuffer);
    if (FAILED(hr)){
        MessageBox(nullptr, L"CreateBuffer(index buffer) error", L"Error", MB_OK);
        return false;
    }

    return true;
}

//----------------------------------------------------------------------------
//! 作成後は書き換えない頂点バッファを作る
//----------------------------------------------------------------------------
bool CreateVertexBuffer(
    ID3D11Device* device,
    unsigned int stride,
    unsigned int vertexnum,
    void* vertexdata,
    ID3D11Buffer** pVertexBuffer
    ){

    HRESULT hr;

    D3D11_BUFFER_DESC bd;
    ZeroMemory(&bd, sizeof(bd));
    bd.Usage = D3D11_USAGE_DEFAULT;             // 作成後は書き換えないため、GPU だけで読み書きする設定にする
    bd.ByteWidth = stride * vertexnum;
    bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    bd.CPUAccessFlags = 0;                      // CPU からは読み書きしない

    D3D11_SUBRESOURCE_DATA InitData;
    ZeroMemory(&InitData, sizeof(InitData));
    InitData.pSysMem = vertexdata;

    hr = device->CreateBuffer(&bd, &InitData, pVertexBuffer);
    if (FAILED(hr)){
        MessageBox(nullptr, L"CreateBuffer(vertex buffer) error", L"Error", MB_OK);
        return false;
    }

    return true;
}

//----------------------------------------------------------------------------
//! Map で CPU から書き換える頂点バッファを作る
//----------------------------------------------------------------------------
bool CreateVertexBufferWrite(
    ID3D11Device* device,
    unsigned int stride,
    unsigned int vertexnum,
    void* vertexdata,
    ID3D11Buffer** pVertexBuffer
) {

    HRESULT hr;

    D3D11_BUFFER_DESC bd;
    ZeroMemory(&bd, sizeof(bd));
    bd.Usage = D3D11_USAGE_DYNAMIC;                         // Map で書き換えるため、CPU から書き込める設定にする
    bd.ByteWidth = stride * vertexnum;
    bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;             // Map での書き込みだけを許可する

    D3D11_SUBRESOURCE_DATA InitData;
    ZeroMemory(&InitData, sizeof(InitData));
    InitData.pSysMem = vertexdata;

    hr = device->CreateBuffer(&bd, &InitData, pVertexBuffer);
    if (FAILED(hr)) {
        MessageBox(nullptr, L"CreateBuffer(vertex buffer) error", L"Error", MB_OK);
        return false;
    }

    return true;
}

//----------------------------------------------------------------------------
//! コンピュートシェーダーから書き込める頂点バッファを作る。バイト単位で読み書きする RAW ビューを許可する
//----------------------------------------------------------------------------
bool CreateVertexBufferUAV(
    ID3D11Device* device,
    unsigned int stride,
    unsigned int vertexnum,
    void* vertexdata,
    ID3D11Buffer** pVertexBuffer
    ){

    HRESULT hr;

    D3D11_BUFFER_DESC bd;
    ZeroMemory(&bd, sizeof(bd));
    bd.ByteWidth = stride * vertexnum;
    bd.Usage = D3D11_USAGE_DEFAULT;                         // UAV を使うバッファは GPU だけで読み書きする設定にする
    bd.BindFlags =
        D3D11_BIND_VERTEX_BUFFER |
        D3D11_BIND_SHADER_RESOURCE |
        D3D11_BIND_UNORDERED_ACCESS;
    bd.CPUAccessFlags = 0;                                  // CPU からは読み書きしない
    bd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;    // 頂点の構造を持たないバイト列として読み書きするため、RAW ビューを許可する

    D3D11_SUBRESOURCE_DATA InitData;
    ZeroMemory(&InitData, sizeof(InitData));
    InitData.pSysMem = vertexdata;

    hr = device->CreateBuffer(&bd, &InitData, pVertexBuffer);
    if (FAILED(hr)){
        MessageBox(nullptr, L"LCreateBuffer(vertex buffer) error", L"Error", MB_OK);
        return false;
    }

    return true;
}

//----------------------------------------------------------------------------
//! シェーダーから読み書きできる構造化バッファ (RWStructuredBuffer) を作る
//----------------------------------------------------------------------------
bool CreateStructuredBuffer(
    ID3D11Device* device,
    unsigned int stride,
    unsigned int num,
    void* data,
    ID3D11Buffer** pStructuredBuffer
    ){

    HRESULT hr;

    D3D11_BUFFER_DESC bd;
    ZeroMemory(&bd, sizeof(bd));

    bd.BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE;        // UAV での書き込みと SRV での読み出しの両方に使う
    bd.ByteWidth = stride * num;
    bd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;                           // シェーダーで StructuredBuffer として要素単位に読み書きする
    bd.StructureByteStride = stride;                                                // 要素1つの大きさ (バイト)
    bd.CPUAccessFlags = 0;                                                          // CPU からは読み書きしない

    // 初期値がない場合は、内容を与えずに領域だけを確保する
    if (data != nullptr){
        D3D11_SUBRESOURCE_DATA InitData;
        ZeroMemory(&InitData, sizeof(InitData));

        InitData.pSysMem = data;

        hr = device->CreateBuffer(&bd, &InitData, pStructuredBuffer);
    }
    else{
        hr = device->CreateBuffer(&bd, nullptr, pStructuredBuffer);
    }
    if (FAILED(hr)){
        MessageBox(nullptr, L"CreateBuffer(StructuredBuffer) error", L"Error", MB_OK);
        return false;
    }

    return true;
}

//----------------------------------------------------------------------------
//! GPU のバッファの内容を CPU から読み出すため、同じ大きさのステージングバッファを作って内容を複製する
//----------------------------------------------------------------------------
ID3D11Buffer* CreateAndCopyToBuffer(
    ID3D11Device* device,
    ID3D11DeviceContext* devicecontext,
    ID3D11Buffer* pBuffer
    ){

    HRESULT hr;
    ID3D11Buffer* CloneBuffer = nullptr;

    D3D11_BUFFER_DESC bd;
    ZeroMemory(&bd, sizeof(bd));

    // 大きさは複製元と同じにし、CPU から Map で読み出せるステージングバッファにする
    pBuffer->GetDesc(&bd);

    bd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    bd.Usage = D3D11_USAGE_STAGING;
    bd.BindFlags = 0;                           // ステージングバッファはパイプラインに設定できないため、バインドの指定を外す
    bd.MiscFlags = 0;                           // 複製元の構造化バッファの指定などを引き継がない

    hr = device->CreateBuffer(&bd, nullptr, &CloneBuffer);
    if (SUCCEEDED(hr)){
        devicecontext->CopyResource(CloneBuffer, pBuffer);
    }

    return CloneBuffer;
}

//----------------------------------------------------------------------------
//! RAW ビューを許可したバッファか構造化バッファから、シェーダーリソースビューを作る
//----------------------------------------------------------------------------
bool CreateShaderResourceView(
    ID3D11Device* device,
    ID3D11Buffer* pBuffer,
    ID3D11ShaderResourceView** ppSRV){

    D3D11_BUFFER_DESC bd;
    ZeroMemory(&bd, sizeof(bd));
    pBuffer->GetDesc(&bd);

    D3D11_SHADER_RESOURCE_VIEW_DESC  srvDesc;
    ZeroMemory(&srvDesc, sizeof(srvDesc));
    srvDesc.ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX;
    srvDesc.BufferEx.FirstElement = 0;

    // RAW ビューは 4 バイト単位で読み出すため、要素の数はバイト数の 4 分の 1
    if (bd.MiscFlags & D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS){
        srvDesc.Format = DXGI_FORMAT_R32_TYPELESS;
        srvDesc.BufferEx.Flags = D3D11_BUFFEREX_SRV_FLAG_RAW;
        srvDesc.BufferEx.NumElements = bd.ByteWidth / 4;
    }
    else if (bd.MiscFlags & D3D11_RESOURCE_MISC_BUFFER_STRUCTURED){
        srvDesc.Format = DXGI_FORMAT_UNKNOWN;
        srvDesc.BufferEx.NumElements = bd.ByteWidth / bd.StructureByteStride;
    }
    else{
        return false;
    }

    HRESULT hr;
    hr = device->CreateShaderResourceView(pBuffer, &srvDesc, ppSRV);
    if (FAILED(hr)){
        MessageBox(nullptr, L"CreateShaderResourceView error", L"Error", MB_OK);
        return false;
    }

    return true;
}

//----------------------------------------------------------------------------
//! RAW ビューを許可したバッファか構造化バッファから、アンオーダードアクセスビューを作る
//----------------------------------------------------------------------------
bool CreateUnOrderAccessView(
    ID3D11Device* device,
    ID3D11Buffer* pBuffer,
    ID3D11UnorderedAccessView** ppUAV){

    D3D11_BUFFER_DESC bd;
    ZeroMemory(&bd, sizeof(bd));
    pBuffer->GetDesc(&bd);

    D3D11_UNORDERED_ACCESS_VIEW_DESC  uavDesc;
    ZeroMemory(&uavDesc, sizeof(uavDesc));
    uavDesc.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
    uavDesc.Buffer.FirstElement = 0;

    // RAW ビューは 4 バイト単位で読み書きするため、要素の数はバイト数の 4 分の 1
    if (bd.MiscFlags & D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS){
        uavDesc.Format = DXGI_FORMAT_R32_TYPELESS;
        uavDesc.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
        uavDesc.Buffer.NumElements = bd.ByteWidth / 4;
    }
    else if (bd.MiscFlags & D3D11_RESOURCE_MISC_BUFFER_STRUCTURED){
        uavDesc.Format = DXGI_FORMAT_UNKNOWN;
        uavDesc.Buffer.NumElements = bd.ByteWidth / bd.StructureByteStride;
    }
    else{
        return false;
    }

    HRESULT hr;
    hr = device->CreateUnorderedAccessView(pBuffer, &uavDesc, ppUAV);
    if (FAILED(hr)){
        MessageBox(nullptr, L"CreateUnorderedAccessView error", L"Error", MB_OK);
        return false;
    }

    return true;
}