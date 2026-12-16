// Окно приложения и значок в области уведомлений.
#pragma once
#include "common.h"
#include "config.h"
#include "app.h"

// Сообщения окну.
#define WM_APP_TRAY (WM_APP + 1)
#define WM_APP_SHOW (WM_APP + 3) // показать окно (вторая копия приложения или ярлык)
#define WM_APP_EXIT (WM_APP + 4) // выйти (из /exit или установщика)

extern const wchar_t* const kUiWindowClass;

// Запуск UI. Возвращает код выхода.
int UiRun(HINSTANCE inst, int showCmd, bool startInTray, PadManager& mgr);

// Попытка передать управление уже запущенной копии. true — она есть (мы выходим).
bool UiSignalExisting(bool exitInstead);
