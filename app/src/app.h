// Фоновая часть: менеджер геймпадов, рабочий поток на каждый DualShock 4,
// виртуальные геймпады Xbox 360 (ViGEmBus) и скрытие физического геймпада через HidHide.
#pragma once
#include "common.h"
#include "config.h"
#include "ds4.h"
#include "hid.h"
#include "vigem.h"

// Уведомление UI о том, что что-то изменилось (состав геймпадов, статус).
#define WM_APP_PADS (WM_APP + 2)

struct PadWorker;

struct PadSnapshot {
    PadInfo info;
    PadState state;
    bool connected = false;  // поток геймпада работает и получает отчёты
    bool emulating = false;  // создан виртуальный геймпад Xbox 360
    bool hidden = false;     // устройство сейчас в чёрном списке HidHide
    bool targetFailed = false;
    int battery = -1;        // -1, если неизвестно
    bool charging = false;
    double rateHz = 0;
    int xinputSlot = -1;
    uint32_t seq = 0;
};

class PadManager {
public:
    PadManager();
    ~PadManager();
    PadManager(const PadManager&) = delete;
    PadManager& operator=(const PadManager&) = delete;

    // Запуск фонового потока-менеджера. hwndNotify получает WM_APP_PADS при изменениях.
    void Start(HWND hwndNotify);
    void Stop();

    Settings GetSettings();
    void SetSettings(const Settings& s);

    // Снимки состояния всех известных геймпадов (для UI).
    void Snapshot(std::vector<PadSnapshot>& out);

    bool VigEmReady() const { return vigemReady_; }
    bool HidHideInstalled() const { return hidhideInstalled_; }
    bool HidHideReady() const { return hidhideReady_; }

    // Отключить Bluetooth-геймпад по MAC/instanceId.
    void DisconnectBluetooth(const std::wstring& idOrMac);

    // Уведомить рабочие потоки, что настройки изменились.
    void SettingsChanged() {
        settingsDirty_ = true;
        ++settingsGen_;
    }

    // Для рабочих потоков.
    ViGEmBus& Vigem() { return vigem_; }
    HWND NotifyHwnd() const { return notify_; }
    bool Stopping() const { return stop_; }
    // Поколение настроек: воркер сравнивает со своим и перечитывает копию при расхождении
    // (флаг «грязи» один на всех — он бы «съедался» первым воркером).
    uint32_t SettingsGeneration() const { return settingsGen_; }

private:
    static DWORD WINAPI ManagerThread(LPVOID param);
    static DWORD WINAPI WorkerThread(LPVOID param);
    void ManagerLoop();
    void ApplyHiding(const std::vector<PadWorker*>& active);
    void DeleteFinishedWorkers();

    CRITICAL_SECTION cs_;
    HWND notify_ = nullptr;
    HANDLE thread_ = nullptr;
    HANDLE wake_ = nullptr;
    volatile bool stop_ = false;
    Settings settings_;
    volatile bool settingsDirty_ = false;
    volatile uint32_t settingsGen_ = 1;

    ViGEmBus vigem_;
    volatile bool vigemReady_ = false;
    volatile bool hidhideInstalled_ = false;
    volatile bool hidhideReady_ = false;
    double nextVigemTryMs_ = 0;
    double nextHideSyncMs_ = 0;
    double nextProbeMs_ = 0;

    std::vector<PadWorker*> workers_; // все живые воркеры (менеджерский поток + под cs_)
    std::vector<std::wstring> hiddenIds_; // что мы сейчас скрываем
};
