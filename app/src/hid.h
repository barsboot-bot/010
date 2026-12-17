// Транспорт: поиск геймпадов DualShock 4 (USB, Bluetooth, Sony Wireless Adapter),
// чтение входных отчётов, запись выходных (свет/вибрация) и feature-отчёты.
#pragma once
#include "common.h"

struct PadInfo {
    std::wstring devicePath;   // путь устройства HID
    std::wstring instanceId;   // экземпляр устройства для HidHide (USB\VID_054C..., BTHENUM\...)
    std::wstring serial;       // серийный номер / MAC (если известен)
    std::wstring displayName;  // «DualShock 4 (USB)» и т. п.
    uint16_t vid = 0, pid = 0;
    bool bluetooth = false;    // Bluetooth или донгл Sony (оба работают по BT-протоколу)
    bool dongle = false;       // Sony Wireless Adapter (PID 0x0BA0)
    bool valid = false;
};

// Перечисление подключённых DualShock 4.
std::vector<PadInfo> HidEnumeratePads();

// Открытое устройство HID.
class HidPad {
public:
    HidPad() = default;
    ~HidPad() { Close(); }
    HidPad(const HidPad&) = delete;
    HidPad& operator=(const HidPad&) = delete;

    bool Open(const PadInfo& info);
    void Close();
    bool IsOpen() const { return handle_ != INVALID_HANDLE_VALUE; }

    // Чтение входного отчёта (ждёт не дольше timeoutMs).
    // true — устройство работает; got == 0 означает таймаут. false — ошибка/устройство отключено.
    bool Read(void* buf, DWORD len, DWORD timeoutMs, DWORD& got);

    // Запись выходного отчёта (с таймаутом 200 мс; при неудаче — HidD_SetOutputReport).
    bool WriteOutput(const uint8_t* data, DWORD len);
    // Аудио-запись: короткий таймаут и без синхронного fallback. Кадр можно
    // пропустить, но нельзя блокировать ни аудио-поток, ни записи света/вибрации
    // (общий writeCs_ из-за этого замирал ввод при перегрузке линка).
    bool WriteAudio(const uint8_t* data, DWORD len);

    // Feature-отчёт: data[0] должен содержать номер отчёта; при чтении он же возвращается.
    bool GetFeature(uint8_t* data, DWORD len);
    bool SetFeature(const uint8_t* data, DWORD len);
    // Серийный номер из дескриптора (строка UTF-16).
    bool GetSerialString(wchar_t* out, DWORD cch);

    const PadInfo& Info() const { return info_; }
    bool IsBluetooth() const { return info_.bluetooth; }
    DWORD InputReportLen() const { return inLen_; }
    DWORD OutputReportLen() const { return outLen_; }
    DWORD FeatureReportLen() const { return featureLen_; }

private:
    HANDLE handle_ = INVALID_HANDLE_VALUE;
    HANDLE readEvent_ = nullptr;
    HANDLE writeEvent_ = nullptr;
    HANDLE audioEvent_ = nullptr;  // отдельное событие — аудио пишет параллельно со светом
    PadInfo info_;
    DWORD inLen_ = 64;
    DWORD outLen_ = 32;
    DWORD featureLen_ = 64;
    CRITICAL_SECTION writeCs_;
    CRITICAL_SECTION audioCs_;  // только для WriteAudio: свет/вибрация на него не ждут
    bool csInit_ = false;
};

// Отключение Bluetooth-устройства по MAC (формат "AA:BB:CC:DD:EE:FF" или instanceId).
bool HidDisconnectBluetooth(const std::wstring& idOrMac);

// Форматирование MAC из 6 байт.
std::wstring FormatMac(const uint8_t mac[6]);
// Поиск 12 hex-символов (MAC) в строке. Возвращает "AA:BB:CC:DD:EE:FF" или пустую строку.
std::wstring MacFromText(const std::wstring& text);
