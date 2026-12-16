// Обёртка над ViGEmClient: один общий клиент шины и по одному виртуальному
// геймпаду Xbox 360 на реальный DualShock 4.
#pragma once
#include "common.h"
#include "ViGEm/Client.h"

class ViGEmBus {
public:
    ViGEmBus() = default;
    ~ViGEmBus() { Shutdown(); }
    ViGEmBus(const ViGEmBus&) = delete;
    ViGEmBus& operator=(const ViGEmBus&) = delete;

    // Подключение к драйверу ViGEmBus. false — драйвер не установлен/не запущен.
    bool Connect();
    void Shutdown();
    bool Connected() const { return client_ != nullptr; }

    // Создать и подключить виртуальный Xbox 360. Возвращает nullptr при ошибке.
    // cb/userData — обработчик вибрации от игр (вызывается из потока ViGEm).
    PVIGEM_TARGET AddX360(PFN_VIGEM_X360_NOTIFICATION cb, void* userData, VIGEM_ERROR* errOut = nullptr);
    // Отправить состояние кнопок/стиков.
    bool Update(PVIGEM_TARGET t, const XUSB_REPORT& report);
    // Отключить и освободить виртуальный геймпад.
    void RemoveX360(PVIGEM_TARGET t);
    // Номер XInput-слота (0..3) или -1.
    int UserIndex(PVIGEM_TARGET t);

private:
    CRITICAL_SECTION cs_;
    bool csInit_ = false;
    PVIGEM_CLIENT client_ = nullptr;
    void Lock() { EnterCriticalSection(&cs_); }
    void Unlock() { LeaveCriticalSection(&cs_); }
};
