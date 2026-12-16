// Карта действий: состояние DualShock 4 -> виртуальный Xbox 360 (XUSB), свет, мышь, сочетания кнопок.
#pragma once
#include "common.h"
#include "config.h"
#include "ds4.h"

// Коды действий, которые можно повесить на сочетание кнопок (как в DS4-Native).
enum ShortAction {
    A_DISCONNECT = 0, // отключить Bluetooth-геймпад
    A_EMULATION,      // вкл/выкл эмуляцию Xbox 360
    A_LIGHT_NEXT,     // следующая подсветка
    A_SHOW,           // показать окно
    A_TPMOUSE,        // вкл/выкл тачпад-мышь
    A_COUNT
};
const wchar_t* ActionName(int action);

// Сочетание: битовая маска кнопок (PadButton), которые надо удерживать вместе.
struct Shortcut {
    uint32_t buttons = 0;
    int action = 0;
    int arg = 0;
};

// Преобразование стика в XInput-ось (радиальная мёртвая зона, анти-зона, максимум) — как в DS4Windows.
// Возвращает значения -32768..32767 (Y уже инвертирован: вверх = +32767).
void StickToXInput(uint8_t x, uint8_t y, const Settings& s, int& outX, int& outY);

// Сборка XUSB_REPORT (без вибрации) из состояния геймпада.
struct X360Report {
    uint16_t buttons = 0;
    uint8_t leftTrigger = 0, rightTrigger = 0;
    int16_t lx = 0, ly = 0, rx = 0, ry = 0;
    bool operator==(const X360Report& o) const {
        return buttons == o.buttons && leftTrigger == o.leftTrigger && rightTrigger == o.rightTrigger && lx == o.lx && ly == o.ly &&
               rx == o.rx && ry == o.ry;
    }
    bool operator!=(const X360Report& o) const { return !(*this == o); }
};
X360Report MapToX360(const PadState& st, const Settings& s, bool guideHeld);

// Цвет подсветки по настройкам и заряду. tickMs — для радуги.
void LightColor(const Settings& s, int batteryPercent, bool batteryKnown, double tickMs, uint8_t rgb[3]);

// HSV (h 0..360, s 0..1, v 0..1) -> RGB.
void HsvToRgb(double h, double s, double v, uint8_t rgb[3]);
