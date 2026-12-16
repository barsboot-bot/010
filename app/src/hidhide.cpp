#include "hidhide.h"
#include "config.h"

namespace hidhide {

static const DWORD kGetWhitelist = 0x80016000, kSetWhitelist = 0x80016004, kGetBlacklist = 0x80016008, kSetBlacklist = 0x8001600C,
                   kGetActive = 0x80016010, kSetActive = 0x80016014;

typedef std::vector<std::wstring> List;

static HANDLE Open() {
    HANDLE h = CreateFileW(L"\\\\.\\HidHide", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE && GetLastError() == ERROR_ACCESS_DENIED)
        h = CreateFileW(L"\\\\.\\HidHide", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                        nullptr);
    return h;
}

bool Installed() {
    HANDLE h = Open();
    if (h != INVALID_HANDLE_VALUE) {
        CloseHandle(h);
        return true;
    }
    DWORD e = GetLastError();
    return e != ERROR_FILE_NOT_FOUND && e != ERROR_PATH_NOT_FOUND; // «занято» тоже считается установленным
}

static bool GetList(HANDLE h, DWORD code, List& out) {
    DWORD needed = 0, bytes = 0;
    if (!DeviceIoControl(h, code, nullptr, 0, nullptr, 0, &needed, nullptr)) return false;
    std::vector<wchar_t> buf(needed / sizeof(wchar_t) + 2, 0);
    if (needed && !DeviceIoControl(h, code, nullptr, 0, buf.data(), needed, &bytes, nullptr)) return false;
    out.clear();
    size_t count = bytes / sizeof(wchar_t);
    for (size_t i = 0; i < count && buf[i];) {
        std::wstring s(&buf[i]);
        i += s.size() + 1;
        out.push_back(s);
    }
    return true;
}

static bool SetList(HANDLE h, DWORD code, const List& list) {
    if (list.empty()) return DeviceIoControl(h, code, nullptr, 0, nullptr, 0, nullptr, nullptr) != 0;
    std::vector<wchar_t> buf;
    for (const std::wstring& s : list) {
        buf.insert(buf.end(), s.begin(), s.end());
        buf.push_back(0);
    }
    buf.push_back(0);
    DWORD bytes = 0;
    return DeviceIoControl(h, code, buf.data(), (DWORD)(buf.size() * sizeof(wchar_t)), nullptr, 0, &bytes, nullptr) != 0;
}

// HidHide хранит записи в виде «экземпляр устройства» (HID\VID_054C&PID_05C4\..., для
// Bluetooth-подключений — с суффиксом сеанса «#1»), поэтому сравниваем без учёта регистра
// и допускаем суффикс сеанса у элемента списка.
static bool SameEntry(const std::wstring& a, const std::wstring& b) {
    if (_wcsicmp(a.c_str(), b.c_str()) == 0) return true;
    if (a.size() > b.size() && a[b.size()] == L'#' && _wcsnicmp(a.c_str(), b.c_str(), b.size()) == 0) return true;
    if (b.size() > a.size() && b[a.size()] == L'#' && _wcsnicmp(b.c_str(), a.c_str(), a.size()) == 0) return true;
    return false;
}
static bool Contains(const List& list, const std::wstring& s) {
    for (const std::wstring& x : list)
        if (SameEntry(x, s)) return true;
    return false;
}
static void Erase(List& list, const std::wstring& s) {
    list.erase(std::remove_if(list.begin(), list.end(), [&](const std::wstring& x) { return SameEntry(x, s); }), list.end());
}

// Путь образа процесса в форме, которую ждёт HidHide: \Device\HarddiskVolumeN\...
static std::wstring DevicePathOf(const std::wstring& dosPath) {
    if (dosPath.size() < 3 || dosPath[1] != L':') return dosPath;
    wchar_t drive[3] = {dosPath[0], L':', 0};
    wchar_t target[512];
    if (!QueryDosDeviceW(drive, target, 512)) return dosPath;
    return std::wstring(target) + dosPath.substr(2);
}

static bool g_ready = false;

bool Ready() { return g_ready; }

bool WhitelistSelf() {
    HANDLE h = Open();
    if (h == INVALID_HANDLE_VALUE) {
        g_ready = false;
        return false;
    }
    std::wstring me = DevicePathOf(ExePath());
    List list;
    bool ok = GetList(h, kGetWhitelist, list);
    if (ok && !Contains(list, me)) {
        list.push_back(me);
        ok = SetList(h, kSetWhitelist, list);
    }
    CloseHandle(h);
    g_ready = ok;
    if (!ok) Log(L"HidHide: не удалось добавить %s в белый список", me.c_str());
    return ok;
}

// Экземпляры, которые в чёрный список добавили мы (храним в реестре, чтобы не потерять при сбое).
static std::vector<std::wstring> g_ours;
static bool g_loaded = false;

static void LoadOurs() {
    if (g_loaded) return;
    g_loaded = true;
    wchar_t buf[16384];
    DWORD size = sizeof(buf);
    if (RegGetValueW(HKEY_CURRENT_USER, REG_APP_KEY, L"Hidden", RRF_RT_REG_MULTI_SZ, nullptr, buf, &size) == ERROR_SUCCESS) {
        for (const wchar_t* s = buf; *s; s += wcslen(s) + 1) g_ours.push_back(s);
    }
}
static void SaveOurs() {
    std::vector<wchar_t> buf;
    for (const std::wstring& s : g_ours) {
        buf.insert(buf.end(), s.begin(), s.end());
        buf.push_back(0);
    }
    buf.push_back(0);
    RegSetKeyValueW(HKEY_CURRENT_USER, REG_APP_KEY, L"Hidden", REG_MULTI_SZ, buf.data(), (DWORD)(buf.size() * sizeof(wchar_t)));
}

static bool WeActivated() {
    DWORD v = 0, size = sizeof(v);
    if (RegGetValueW(HKEY_CURRENT_USER, REG_APP_KEY, L"Activated", RRF_RT_REG_DWORD, nullptr, &v, &size) != ERROR_SUCCESS) return false;
    return v != 0;
}
static void SetWeActivated(bool on) {
    DWORD v = on ? 1 : 0;
    RegSetKeyValueW(HKEY_CURRENT_USER, REG_APP_KEY, L"Activated", REG_DWORD, &v, sizeof(v));
}

bool Sync(const std::vector<std::wstring>& want) {
    LoadOurs();
    if (want.empty() && g_ours.empty()) return true;
    HANDLE h = Open();
    if (h == INVALID_HANDLE_VALUE) return false;
    List list;
    bool ok = GetList(h, kGetBlacklist, list);
    bool changed = false;
    if (ok) {
        // Убрать из чёрного списка то, что мы добавили раньше и что больше не нужно.
        for (auto it = g_ours.begin(); it != g_ours.end();) {
            bool still = false;
            for (const std::wstring& w : want)
                if (SameEntry(w, *it)) still = true;
            if (still) {
                ++it;
                continue;
            }
            if (Contains(list, *it)) {
                Erase(list, *it);
                changed = true;
            }
            it = g_ours.erase(it);
        }
        for (const std::wstring& id : want) {
            bool mine = Contains(g_ours, id);
            // Уже скрыт и не нами — не трогаем (пользователь мог добавить вручную).
            if (Contains(list, id)) {
                if (!mine) continue;
            } else {
                list.push_back(id);
                changed = true;
            }
            if (!mine) g_ours.push_back(id);
        }
        if (changed) ok = SetList(h, kSetBlacklist, list);
        // Скрытие работает только при включённом HidHide: включаем, а потом выключаем,
        // если включали именно мы и скрывать больше нечего.
        BOOLEAN active = FALSE;
        DWORD bytes = 0;
        bool known = DeviceIoControl(h, kGetActive, nullptr, 0, &active, 1, &bytes, nullptr) != 0;
        if (known && !want.empty() && !active) {
            active = TRUE;
            if (DeviceIoControl(h, kSetActive, &active, 1, nullptr, 0, &bytes, nullptr)) SetWeActivated(true);
        } else if (known && want.empty() && WeActivated()) {
            active = FALSE;
            DeviceIoControl(h, kSetActive, &active, 1, nullptr, 0, &bytes, nullptr);
            SetWeActivated(false);
        }
    }
    CloseHandle(h);
    SaveOurs();
    return ok;
}

void Shutdown() {
    Sync({});
}

}  // namespace hidhide
