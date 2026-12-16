// DS4 Hub: точка входа.
#include "common.h"
#include "app.h"
#include "ui.h"
#include <objbase.h>

// Приводит строку к нижнему регистру (для разбора ключей командной строки).
static std::wstring Lower(std::wstring s) {
    for (auto& c : s)
        if (c >= L'A' && c <= L'Z') c = (wchar_t)(c - L'A' + L'a');
    return s;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int showCmd) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    // Осведомлённость о DPI — до создания окон.
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    LogOpen();

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool startInTray = false;
    bool exitExisting = false;
    for (int i = 1; i < argc; ++i) {
        std::wstring a = Lower(argv[i]);
        if (a == L"/tray" || a == L"--tray" || a == L"/minimized") startInTray = true;
        else if (a == L"/exit" || a == L"--exit") exitExisting = true;
    }
    if (argv) LocalFree(argv);

    if (exitExisting) {
        if (!UiSignalExisting(true)) return 0;
        // Дадим существующей копии время закрыться.
        for (int i = 0; i < 50; ++i) {
            if (!FindWindowW(kUiWindowClass, nullptr)) break;
            Sleep(100);
        }
        return 0;
    }
    // Уже запущено — показываем окно существующей копии.
    if (UiSignalExisting(false)) return 0;

    // Взаимное исключение на время работы.
    HANDLE mutex = CreateMutexW(nullptr, FALSE, L"Local\\DS4Hub.SingleInstance");
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        if (UiSignalExisting(false)) {
            CloseHandle(mutex);
            return 0;
        }
    }

    PadManager mgr;
    Settings s = mgr.GetSettings();
    if (s.startMinimized) startInTray = true;

    int rc = UiRun(inst, showCmd, startInTray, mgr);
    if (mutex) CloseHandle(mutex);
    CoUninitialize();
    return rc;
}
