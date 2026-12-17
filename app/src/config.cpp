#include "config.h"
#include <cstdarg>

static std::wstring ExePathImpl() {
    wchar_t buf[32768];
    DWORD n = GetModuleFileNameW(nullptr, buf, (DWORD)(sizeof(buf) / sizeof(buf[0])));
    return std::wstring(buf, n);
}
std::wstring ExePath() { return ExePathImpl(); }
std::wstring ExeDir() {
    std::wstring p = ExePathImpl();
    size_t pos = p.find_last_of(L"\\/");
    return pos == std::wstring::npos ? L"." : p.substr(0, pos);
}
std::wstring JoinPath(const std::wstring& a, const std::wstring& b) {
    if (a.empty()) return b;
    if (a.back() == L'\\' || a.back() == L'/') return a + b;
    return a + L"\\" + b;
}
bool FileExists(const std::wstring& path) {
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
std::wstring Format(const wchar_t* fmt, ...) {
    // Не named small: Windows SDK (rpcndr.h) определяет #define small char.
    wchar_t buf[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = _vsnwprintf(buf, 1023, fmt, ap);
    va_end(ap);
    if (n < 0) n = 1023;
    if (n < 1023) { buf[n] = 0; return buf; }
    std::vector<wchar_t> big((size_t)n + 2);
    va_start(ap, fmt);
    _vsnwprintf(big.data(), big.size() - 1, fmt, ap);
    va_end(ap);
    big.back() = 0;
    return big.data();
}
std::wstring WinErrorText(DWORD err) {
    wchar_t* msg = nullptr;
    DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                             nullptr, err, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), (LPWSTR)&msg, 0, nullptr);
    std::wstring r;
    if (n && msg) {
        r.assign(msg, n);
        while (!r.empty() && (r.back() == L'\r' || r.back() == L'\n' || r.back() == L' ' || r.back() == L'.')) r.pop_back();
    } else {
        r = Format(L"код %lu", (unsigned long)err);
    }
    if (msg) LocalFree(msg);
    return r;
}

// ---- лог ------------------------------------------------------------------
static FILE* g_log = nullptr;
static CRITICAL_SECTION g_logCs;
static INIT_ONCE g_logOnce = INIT_ONCE_STATIC_INIT;
static BOOL CALLBACK LogInit(PINIT_ONCE, PVOID, PVOID*) {
    InitializeCriticalSection(&g_logCs);
    std::wstring path = JoinPath(ExeDir(), L"ds4hub.log");
    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad) && fad.nFileSizeLow > 65536) {
        FILE* old = _wfopen(path.c_str(), L"wb");
        if (old) fclose(old);
    }
    g_log = _wfopen(path.c_str(), L"ab");
    return TRUE;
}
void LogOpen() { InitOnceExecuteOnce(&g_logOnce, LogInit, nullptr, nullptr); }
void Log(const wchar_t* fmt, ...) {
    LogOpen();
    if (!g_log) return;
    wchar_t line[2048];
    SYSTEMTIME st;
    GetLocalTime(&st);
    int n = _snwprintf(line, 2000, L"%02d:%02d:%02d.%03d ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    va_list ap;
    va_start(ap, fmt);
    int m = _vsnwprintf(line + n, (size_t)(2000 - n), fmt, ap);
    va_end(ap);
    if (m < 0) m = 0;
    size_t total = (size_t)n + (size_t)m;
    if (total > 1999) total = 1999;
    line[total++] = L'\n';
    EnterCriticalSection(&g_logCs);
    if (g_log) {
        // В файл пишем UTF-8, чтобы лог читался любым редактором.
        int bytes = WideCharToMultiByte(CP_UTF8, 0, line, (int)total, nullptr, 0, nullptr, nullptr);
        if (bytes > 0) {
            std::vector<char> u((size_t)bytes);
            WideCharToMultiByte(CP_UTF8, 0, line, (int)total, u.data(), bytes, nullptr, nullptr);
            fwrite(u.data(), 1, (size_t)bytes, g_log);
            fflush(g_log);
        }
    }
    LeaveCriticalSection(&g_logCs);
}

// ---- реестр ---------------------------------------------------------------
static DWORD ReadDword(HKEY k, const wchar_t* name, DWORD def) {
    DWORD type = 0, v = 0, sz = sizeof(v);
    if (RegQueryValueExW(k, name, nullptr, &type, (LPBYTE)&v, &sz) == ERROR_SUCCESS && (type == REG_DWORD || type == REG_BINARY) && sz >= 4)
        return v;
    return def;
}
static void WriteDword(HKEY k, const wchar_t* name, DWORD v) {
    RegSetValueExW(k, name, 0, REG_DWORD, (const BYTE*)&v, sizeof(v));
}
static std::wstring ReadStr(HKEY k, const wchar_t* name, const wchar_t* def) {
    wchar_t buf[256] = L"";
    DWORD sz = sizeof(buf), type = 0;
    if (RegQueryValueExW(k, name, nullptr, &type, (LPBYTE)buf, &sz) == ERROR_SUCCESS && type == REG_SZ && buf[0])
        return buf;
    return def;
}
static void WriteStr(HKEY k, const wchar_t* name, const wchar_t* v) {
    RegSetValueExW(k, name, 0, REG_SZ, (const BYTE*)v, (DWORD)((wcslen(v) + 1) * sizeof(wchar_t)));
}

void SettingsLoad(Settings& s) {
    Settings d;
    HKEY k = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, REG_APP_KEY L"\\Settings", 0, KEY_READ, &k) != ERROR_SUCCESS) {
        s = d;
        return;
    }
    s.emulate = ReadDword(k, L"Emulate", d.emulate) != 0;
    s.rumble = ReadDword(k, L"Rumble", d.rumble) != 0;
    s.deadzone = ClampI((int)ReadDword(k, L"Deadzone", d.deadzone), 0, 100);
    s.antiDeadzone = ClampI((int)ReadDword(k, L"AntiDeadzone", d.antiDeadzone), 0, 100);
    s.maxZone = ClampI((int)ReadDword(k, L"MaxZone", d.maxZone), 50, 100);
    s.maxOutput = ClampI((int)ReadDword(k, L"MaxOutput", d.maxOutput), 10, 100);
    s.lightMode = ClampI((int)ReadDword(k, L"LightMode", d.lightMode), 0, kLightCount - 1);
    s.lightR = ClampI((int)ReadDword(k, L"LightR", d.lightR), 0, 255);
    s.lightG = ClampI((int)ReadDword(k, L"LightG", d.lightG), 0, 255);
    s.lightB = ClampI((int)ReadDword(k, L"LightB", d.lightB), 0, 255);
    s.brightness = ClampI((int)ReadDword(k, L"Brightness", d.brightness), 0, 100);
    s.touchMouse = ReadDword(k, L"TouchMouse", d.touchMouse) != 0;
    s.touchSensitivity = ClampI((int)ReadDword(k, L"TouchSensitivity", d.touchSensitivity), 10, 300);
    s.scrollSensitivity = ClampI((int)ReadDword(k, L"ScrollSensitivity", d.scrollSensitivity), 10, 300);
    s.touchInvertX = ReadDword(k, L"TouchInvertX", d.touchInvertX) != 0;
    s.touchInvertY = ReadDword(k, L"TouchInvertY", d.touchInvertY) != 0;
    s.gyroMouse = ReadDword(k, L"GyroMouse", d.gyroMouse) != 0;
    s.gyroSensitivity = ClampI((int)ReadDword(k, L"GyroSensitivity", d.gyroSensitivity), 10, 1000);
    s.gyroInvertX = ReadDword(k, L"GyroInvertX", d.gyroInvertX) != 0;
    s.gyroInvertY = ReadDword(k, L"GyroInvertY", d.gyroInvertY) != 0;
    s.gyroHorizontal = ReadDword(k, L"GyroHorizontal", d.gyroHorizontal) != 0;
    s.gyroDeadzone = ClampI((int)ReadDword(k, L"GyroDeadzone", d.gyroDeadzone), 0, 100);
    s.gyroSmooth = ReadDword(k, L"GyroSmooth", d.gyroSmooth) != 0;
    s.stickMouse = ReadDword(k, L"StickMouse", d.stickMouse) != 0;
    s.mouseSensitivity = ClampI((int)ReadDword(k, L"MouseSensitivity", d.mouseSensitivity), 10, 500);
    s.mouseDeadzone = ClampI((int)ReadDword(k, L"MouseDeadzone", d.mouseDeadzone), 0, 90);
    s.mouseInvertY = ReadDword(k, L"MouseInvertY", d.mouseInvertY) != 0;
    s.hideController = ReadDword(k, L"HideController", d.hideController) != 0;
    s.startMinimized = ReadDword(k, L"StartMinimized", d.startMinimized) != 0;
    s.lowBatteryFlash = ReadDword(k, L"LowBatteryFlash", d.lowBatteryFlash) != 0;
    s.lightOffWhenNotEmulating = ReadDword(k, L"LightOffWhenNotEmulating", d.lightOffWhenNotEmulating) != 0;
    s.audioStream = ReadDword(k, L"AudioStream", d.audioStream) != 0;
    s.audioRoute = ClampI((int)ReadDword(k, L"AudioRoute", d.audioRoute), kAudioRouteJack, kAudioRouteSpeaker);
    s.audioHeadphoneVolume = ClampI((int)ReadDword(k, L"AudioHeadphoneVolume", d.audioHeadphoneVolume), 0, 100);
    s.audioSpeakerVolume = ClampI((int)ReadDword(k, L"AudioSpeakerVolume", d.audioSpeakerVolume), 0, 100);
    s.audioProcess = ReadStr(k, L"AudioProcess", d.audioProcess.c_str());
    RegCloseKey(k);
}

void SettingsSave(const Settings& s) {
    HKEY k = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, REG_APP_KEY L"\\Settings", 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr) != ERROR_SUCCESS)
        return;
    WriteDword(k, L"Emulate", s.emulate ? 1 : 0);
    WriteDword(k, L"Rumble", s.rumble ? 1 : 0);
    WriteDword(k, L"Deadzone", (DWORD)s.deadzone);
    WriteDword(k, L"AntiDeadzone", (DWORD)s.antiDeadzone);
    WriteDword(k, L"MaxZone", (DWORD)s.maxZone);
    WriteDword(k, L"MaxOutput", (DWORD)s.maxOutput);
    WriteDword(k, L"LightMode", (DWORD)s.lightMode);
    WriteDword(k, L"LightR", (DWORD)s.lightR);
    WriteDword(k, L"LightG", (DWORD)s.lightG);
    WriteDword(k, L"LightB", (DWORD)s.lightB);
    WriteDword(k, L"Brightness", (DWORD)s.brightness);
    WriteDword(k, L"TouchMouse", s.touchMouse ? 1 : 0);
    WriteDword(k, L"TouchSensitivity", (DWORD)s.touchSensitivity);
    WriteDword(k, L"ScrollSensitivity", (DWORD)s.scrollSensitivity);
    WriteDword(k, L"TouchInvertX", s.touchInvertX ? 1 : 0);
    WriteDword(k, L"TouchInvertY", s.touchInvertY ? 1 : 0);
    WriteDword(k, L"GyroMouse", s.gyroMouse ? 1 : 0);
    WriteDword(k, L"GyroSensitivity", (DWORD)s.gyroSensitivity);
    WriteDword(k, L"GyroInvertX", s.gyroInvertX ? 1 : 0);
    WriteDword(k, L"GyroInvertY", s.gyroInvertY ? 1 : 0);
    WriteDword(k, L"GyroHorizontal", s.gyroHorizontal ? 1 : 0);
    WriteDword(k, L"GyroDeadzone", (DWORD)s.gyroDeadzone);
    WriteDword(k, L"GyroSmooth", s.gyroSmooth ? 1 : 0);
    WriteDword(k, L"StickMouse", s.stickMouse ? 1 : 0);
    WriteDword(k, L"MouseSensitivity", (DWORD)s.mouseSensitivity);
    WriteDword(k, L"MouseDeadzone", (DWORD)s.mouseDeadzone);
    WriteDword(k, L"MouseInvertY", s.mouseInvertY ? 1 : 0);
    WriteDword(k, L"HideController", s.hideController ? 1 : 0);
    WriteDword(k, L"StartMinimized", s.startMinimized ? 1 : 0);
    WriteDword(k, L"LowBatteryFlash", s.lowBatteryFlash ? 1 : 0);
    WriteDword(k, L"LightOffWhenNotEmulating", s.lightOffWhenNotEmulating ? 1 : 0);
    WriteDword(k, L"AudioStream", s.audioStream ? 1 : 0);
    WriteDword(k, L"AudioRoute", (DWORD)s.audioRoute);
    WriteDword(k, L"AudioHeadphoneVolume", (DWORD)s.audioHeadphoneVolume);
    WriteDword(k, L"AudioSpeakerVolume", (DWORD)s.audioSpeakerVolume);
    WriteStr(k, L"AudioProcess", s.audioProcess.c_str());
    RegCloseKey(k);
}
