#include "hid.h"

#ifndef IOCTL_BTH_DISCONNECT_DEVICE
#define IOCTL_BTH_DISCONNECT_DEVICE 0x41000C
#endif

static std::wstring Lower(std::wstring s) {
    for (auto& c : s)
        if (c >= L'A' && c <= L'Z') c = (wchar_t)(c - L'A' + L'a');
    return s;
}
static bool Has(const std::wstring& s, const wchar_t* sub) { return s.find(sub) != std::wstring::npos; }

static int HexVal(wchar_t c) {
    if (c >= L'0' && c <= L'9') return c - L'0';
    if (c >= L'a' && c <= L'f') return c - L'a' + 10;
    if (c >= L'A' && c <= L'F') return c - L'A' + 10;
    return -1;
}

std::wstring FormatMac(const uint8_t mac[6]) {
    return Format(L"%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

std::wstring MacFromText(const std::wstring& text) {
    for (size_t i = 0; i + 12 <= text.size(); ++i) {
        uint8_t m[6];
        bool ok = true;
        for (int k = 0; k < 6 && ok; ++k) {
            int hi = HexVal(text[i + k * 2]), lo = HexVal(text[i + k * 2 + 1]);
            if (hi < 0 || lo < 0) ok = false;
            else m[k] = (uint8_t)((hi << 4) | lo);
        }
        if (!ok) continue;
        // Отсекаем совпадения внутри длинных hex-последовательностей (GUID и т. п.).
        if (i > 0 && HexVal(text[i - 1]) >= 0) continue;
        if (i + 12 < text.size() && HexVal(text[i + 12]) >= 0) continue;
        return FormatMac(m);
    }
    return L"";
}

std::vector<PadInfo> HidEnumeratePads() {
    std::vector<PadInfo> out;
    GUID guid;
    HidD_GetHidGuid(&guid);
    HDEVINFO set = SetupDiGetClassDevsW(&guid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) return out;

    SP_DEVICE_INTERFACE_DATA ifd = {};
    ifd.cbSize = sizeof(ifd);
    for (DWORD idx = 0; SetupDiEnumDeviceInterfaces(set, nullptr, &guid, idx, &ifd); ++idx) {
        wchar_t pathBuf[1024];
        SP_DEVICE_INTERFACE_DETAIL_DATA_W* detail = (SP_DEVICE_INTERFACE_DETAIL_DATA_W*)pathBuf;
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        SP_DEVINFO_DATA dev = {};
        dev.cbSize = sizeof(dev);
        if (!SetupDiGetDeviceInterfaceDetailW(set, &ifd, detail, sizeof(pathBuf), nullptr, &dev)) continue;
        std::wstring path = detail->DevicePath;
        std::wstring low = Lower(path);
        if (Has(low, L"&ig_")) continue; // зеркало XInput-устройств, не нужно

        bool usb = Has(low, L"vid_054c");
        bool bt = Has(low, L"vid&0002054c");
        if (!usb && !bt) continue;
        static const uint16_t kPids[] = {kPidDs4V1, kPidDs4V2, kPidDs4Dongle};
        uint16_t pid = 0;
        for (uint16_t c : kPids) {
            wchar_t tag[24];
            if (usb) _snwprintf(tag, 23, L"pid_%04x", c);
            else _snwprintf(tag, 23, L"pid&%04x", c);
            if (Has(low, tag)) { pid = c; break; }
        }
        if (!pid) continue;

        PadInfo info;
        info.devicePath = path;
        info.vid = kSonyVid;
        info.pid = pid;
        info.dongle = pid == kPidDs4Dongle;
        info.bluetooth = bt || info.dongle;
        wchar_t id[512] = L"";
        if (SetupDiGetDeviceInstanceIdW(set, &dev, id, 511, nullptr)) info.instanceId = id;
        if (info.dongle) info.displayName = U16("DualShock 4 (Sony Wireless Adapter)");
        else if (bt) info.displayName = U16("DualShock 4 (Bluetooth)");
        else info.displayName = U16("DualShock 4 (USB)");
        info.valid = true;
        out.push_back(std::move(info));
    }
    SetupDiDestroyDeviceInfoList(set);
    return out;
}

bool HidPad::Open(const PadInfo& info) {
    Close();
    info_ = info;
    handle_ = CreateFileW(info.devicePath.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                          OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
    if (handle_ == INVALID_HANDLE_VALUE) {
        // Некоторые стеки не дают запись; тогда хотя бы чтение.
        handle_ = CreateFileW(info.devicePath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                              FILE_FLAG_OVERLAPPED, nullptr);
        if (handle_ == INVALID_HANDLE_VALUE) {
            Log(L"HidPad::Open(%s): %s", info.devicePath.c_str(), WinErrorText(GetLastError()).c_str());
            return false;
        }
    }
    HIDP_CAPS caps = {};
    PHIDP_PREPARSED_DATA ppd = nullptr;
    if (HidD_GetPreparsedData(handle_, &ppd) && ppd) {
        HidP_GetCaps(ppd, &caps);
        HidD_FreePreparsedData(ppd);
    }
    inLen_ = caps.InputReportByteLength ? caps.InputReportByteLength : (info.bluetooth ? 78 : 64);
    outLen_ = caps.OutputReportByteLength ? caps.OutputReportByteLength : (info.bluetooth ? 78 : 32);
    featureLen_ = caps.FeatureReportByteLength ? caps.FeatureReportByteLength : 64;
    if (!csInit_) {
        InitializeCriticalSection(&writeCs_);
        InitializeCriticalSection(&audioCs_);
        csInit_ = true;
    }
    readEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    writeEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    audioEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    return true;
}

void HidPad::Close() {
    if (handle_ != INVALID_HANDLE_VALUE) {
        CancelIoEx(handle_, nullptr);
        CloseHandle(handle_);
        handle_ = INVALID_HANDLE_VALUE;
    }
    if (readEvent_) { CloseHandle(readEvent_); readEvent_ = nullptr; }
    if (writeEvent_) { CloseHandle(writeEvent_); writeEvent_ = nullptr; }
    if (audioEvent_) { CloseHandle(audioEvent_); audioEvent_ = nullptr; }
}

bool HidPad::Read(void* buf, DWORD len, DWORD timeoutMs, DWORD& got) {
    got = 0;
    if (handle_ == INVALID_HANDLE_VALUE || !readEvent_) return false;
    OVERLAPPED ov = {};
    ov.hEvent = readEvent_;
    ResetEvent(readEvent_);
    DWORD n = 0;
    if (ReadFile(handle_, buf, len, &n, &ov)) {
        got = n;
        return true;
    }
    DWORD err = GetLastError();
    if (err != ERROR_IO_PENDING) return false;
    if (WaitForSingleObject(readEvent_, timeoutMs) == WAIT_OBJECT_0) {
        if (GetOverlappedResult(handle_, &ov, &n, FALSE)) {
            got = n;
            return true;
        }
        return false;
    }
    CancelIoEx(handle_, &ov);
    if (GetOverlappedResult(handle_, &ov, &n, TRUE)) {
        got = n;
        return true;
    }
    // Отменено нами: таймаут (ERROR_OPERATION_ABORTED), а не потеря устройства.
    return GetLastError() == ERROR_OPERATION_ABORTED || GetLastError() == ERROR_IO_INCOMPLETE;
}

bool HidPad::WriteOutput(const uint8_t* data, DWORD len) {
    if (handle_ == INVALID_HANDLE_VALUE) return false;
    EnterCriticalSection(&writeCs_);
    bool ok = false;
    bool timedOut = false;
    if (writeEvent_) {
        OVERLAPPED ov = {};
        ov.hEvent = writeEvent_;
        ResetEvent(writeEvent_);
        DWORD n = 0;
        if (WriteFile(handle_, data, len, &n, &ov)) {
            ok = true;
        } else if (GetLastError() == ERROR_IO_PENDING) {
            if (WaitForSingleObject(writeEvent_, 100) == WAIT_OBJECT_0)
                ok = GetOverlappedResult(handle_, &ov, &n, FALSE) != 0;
            else {
                // Линк занят (например, аудио-потоком): отменяем и молча
                // повторим в следующем цикле. Синхронный fallback при таймауте
                // нельзя — HidD_SetOutputReport без таймаута замирает на
                // перегруженном BT и подвешивает свет/вибрацию/ввод.
                timedOut = true;
                CancelIoEx(handle_, &ov);
                GetOverlappedResult(handle_, &ov, &n, TRUE);
            }
        }
    }
    if (!ok && !timedOut) {
        // Запасной путь — через управляющий канал; HidD_SetOutputReport требует точную длину отчёта.
        if (outLen_ >= len) {
            std::vector<uint8_t> tmp(outLen_, 0);
            memcpy(tmp.data(), data, len);
            ok = HidD_SetOutputReport(handle_, tmp.data(), outLen_) != 0;
        } else {
            ok = HidD_SetOutputReport(handle_, (PVOID)data, len) != 0;
        }
    }
    LeaveCriticalSection(&writeCs_);
    return ok;
}

bool HidPad::WriteAudio(const uint8_t* data, DWORD len) {
    if (handle_ == INVALID_HANDLE_VALUE || !audioEvent_) return false;
    EnterCriticalSection(&audioCs_);
    bool ok = false;
    OVERLAPPED ov = {};
    ov.hEvent = audioEvent_;
    ResetEvent(audioEvent_);
    DWORD n = 0;
    if (WriteFile(handle_, data, len, &n, &ov)) {
        ok = true;
    } else if (GetLastError() == ERROR_IO_PENDING) {
        // 40 мс при кадре раз в 16 мс: при перегрузке просто пропускаем кадр.
        if (WaitForSingleObject(audioEvent_, 40) == WAIT_OBJECT_0)
            ok = GetOverlappedResult(handle_, &ov, &n, FALSE) != 0;
        else {
            CancelIoEx(handle_, &ov);
            GetOverlappedResult(handle_, &ov, &n, TRUE);
        }
    }
    // Никакого синхронного HidD_SetOutputReport: 462 байта по занятому линку
    // блокируют поток на сотни миллисунд — DSP лучше получит паузу.
    LeaveCriticalSection(&audioCs_);
    return ok;
}

bool HidPad::GetFeature(uint8_t* data, DWORD len) {
    if (handle_ == INVALID_HANDLE_VALUE) return false;
    return HidD_GetFeature(handle_, data, len) != 0;
}
bool HidPad::SetFeature(const uint8_t* data, DWORD len) {
    if (handle_ == INVALID_HANDLE_VALUE) return false;
    return HidD_SetFeature(handle_, (PVOID)data, len) != 0;
}
bool HidPad::GetSerialString(wchar_t* out, DWORD cch) {
    if (handle_ == INVALID_HANDLE_VALUE) return false;
    return HidD_GetSerialNumberString(handle_, out, cch * sizeof(wchar_t)) != 0;
}

bool HidDisconnectBluetooth(const std::wstring& idOrMac) {
    std::wstring mac = MacFromText(idOrMac);
    if (mac.empty()) return false;
    uint8_t m[6];
    for (int i = 0; i < 6; ++i) {
        int hi = HexVal(mac[i * 3]), lo = HexVal(mac[i * 3 + 1]);
        if (hi < 0 || lo < 0) return false;
        m[i] = (uint8_t)((hi << 4) | lo);
    }
    BLUETOOTH_FIND_RADIO_PARAMS p = {};
    p.dwSize = sizeof(p);
    HANDLE radio = nullptr;
    HBLUETOOTH_RADIO_FIND find = BluetoothFindFirstRadio(&p, &radio);
    if (!find) return false;
    // IOCTL_BTH_DISCONNECT_DEVICE ожидает 8 байт: адрес в порядке младший-байт-первым (как BTH_ADDR little-endian).
    uint8_t addr[8] = {m[5], m[4], m[3], m[2], m[1], m[0], 0, 0};
    bool ok = false;
    while (radio) {
        DWORD bytes = 0;
        ok = DeviceIoControl(radio, IOCTL_BTH_DISCONNECT_DEVICE, addr, sizeof(addr), nullptr, 0, &bytes, nullptr) != 0;
        CloseHandle(radio);
        if (ok) break;
        if (!BluetoothFindNextRadio(find, &radio)) radio = nullptr;
    }
    BluetoothFindRadioClose(find);
    return ok;
}
