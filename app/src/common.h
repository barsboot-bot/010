// Общие определения DS4 Hub: версия, константы, мелкие утилиты.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <commctrl.h>
#include <commdlg.h>
#include <setupapi.h>
#include <hidsdi.h>
#include <bthdef.h>
#include <bluetoothapis.h>
// Windows SDK (rpcndr.h через windows.h) содержит #define small char — этот макрос
// ломает любые идентификаторы с именем small (ошибка C2632 у MSVC). Гасим сразу
// после заголовков SDK; в коде имена small/large не использовать (см. app.cpp).
#ifdef small
#undef small
#endif
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#define APP_NAME L"DS4 Hub"
#define APP_EXE L"ds4hub.exe"
#define APP_VERSION L"1.0.0"
// Номер сборки для VERSIONINFO (x.y.z.w); должно совпадать с app.rc и installer.iss.
#define APP_VER_MAJOR 1
#define APP_VER_MINOR 0
#define APP_VER_PATCH 0
#define APP_VER_BUILD 0
#define APP_VER_STR "1.0.0.0"

// Версии встроенных установщиков драйверов (см. installer.iss и THIRD_PARTY_NOTICES.md).
#define VIGEMBUS_VERSION L"1.22.0"
#define HIDHIDE_VERSION L"1.5.230"
#define VIGEMBUS_URL L"https://github.com/nefarius/ViGEmBus/releases/download/v1.22.0/ViGEmBus_1.22.0_x64_x86_arm64.exe"
#define HIDHIDE_URL L"https://github.com/nefarius/HidHide/releases/download/v1.5.230.0/HidHide_1.5.230_x64.exe"
#define DS4WINDOWS_URL L"https://github.com/Ryochan7/DS4Windows"
#define CHROMA_APP_ID_DEFAULT L"9b1d2f0ad4a94a2eb0d5ac9b3a1b0001"

// Строковый литерал UTF-16, не зависящий от кодовой страницы компилятора.
#define U16(s) reinterpret_cast<const wchar_t*>(u##s)

// Идентификаторы USB / Bluetooth DualShock 4 (и DualSense для справки в UI).
static const uint16_t kSonyVid = 0x054C;
static const uint16_t kPidDs4V1 = 0x05C4;
static const uint16_t kPidDs4V2 = 0x09CC;
static const uint16_t kPidDs4Dongle = 0x0BA0;
static const uint16_t kPidDualSense = 0x0CE6;

struct Rect { int l = 0, t = 0, r = 0, b = 0; };

inline int ClampI(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline double ClampD(double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline int RoundI(double v) { return (int)std::floor(v + 0.5); }

inline double NowMs() {
    static LARGE_INTEGER f = {};
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart * 1000.0 / (double)f.QuadPart;
}

std::wstring ExeDir();
std::wstring ExePath();
std::wstring JoinPath(const std::wstring& a, const std::wstring& b);
bool FileExists(const std::wstring& path);
std::wstring Format(const wchar_t* fmt, ...);

// Локализованное сообщение об ошибке Windows.
std::wstring WinErrorText(DWORD err);

// Простейший лог в файл ds4hub.log рядом с exe (обрезается при старте до 64 КБ).
void LogOpen();
void Log(const wchar_t* fmt, ...);
