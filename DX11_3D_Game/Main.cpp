//----------------------------------------------------------------------------
//! @file  Main.cpp
//! @brief Windows アプリケーションの開始点
//----------------------------------------------------------------------------
#include "../main.h"
#include "../Application.h"

#include <Windows.h>

//----------------------------------------------------------------------------
//! Windows アプリケーションの開始点。ウィンドウの初期化に成功した場合だけメインループへ入る
//! @return プロセスの終了コード。常に 0
//! @detail ウィンドウの大きさは main.h の SCREEN_WIDTH と SCREEN_HEIGHT で指定します。
//----------------------------------------------------------------------------
int APIENTRY wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int)
{
    Application app(SCREEN_WIDTH, SCREEN_HEIGHT);
    app.Run();
    return 0;
}
