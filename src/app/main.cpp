#include "CrashHandler.h"
#include "../core/CoreHost.h"
#include "../views/MainWindow.h"

#include <windows.h>
#include <objbase.h>
#include <commctrl.h>
#include <shellapi.h>
#include <string>

int APIENTRY wWinMain(HINSTANCE hinstance, HINSTANCE, LPWSTR, int ncmdshow) {
    gsnative::install_crash_handler();
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    // Single-instance guard: prevent two processes from fighting over index.gix & tray icon.
    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\GeoSearchNativeSingleInstance");
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(gsnative::MainWindow::kWndClass, nullptr);
        if (existing) {
            PostMessageW(existing, gsnative::WM_APP_ACTIVATE_EXISTING, 0, 0);
            SetForegroundWindow(existing);
        }
        CloseHandle(mutex);
        return 0;
    }

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);

    std::wstring index_path;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv) {
        for (int i = 1; i < argc; ++i) {
            if (std::wstring(argv[i]) == L"--index" && i + 1 < argc) {
                index_path = argv[++i];
            }
        }
        LocalFree(argv);
    }

    int exit_code = 0;
    {
        gsnative::MainWindow window;
        if (!window.create(hinstance, ncmdshow, index_path)) {
            exit_code = 1;
        } else {
            MSG msg{};
            BOOL gm = 0;
            while ((gm = GetMessageW(&msg, nullptr, 0, 0)) > 0) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            if (gm == -1) exit_code = 1;
            else exit_code = static_cast<int>(msg.wParam);
        }
    }

    CoUninitialize();
    if (mutex) CloseHandle(mutex);
    return exit_code;
}
