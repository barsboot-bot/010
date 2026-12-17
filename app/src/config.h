// Настройки DS4 Hub: структура, значения по умолчанию, реестр HKCU\Software\DS4Hub.
#pragma once
#include "common.h"

enum LightMode {
    kLightOff = 0,
    kLightSolid = 1,
    kLightPulse = 2,
    kLightRainbow = 3,
    kLightBattery = 4,
    kLightCount = 5,
};

struct Settings {
    // Эмуляция виртуального геймпада Xbox 360 (ViGEmBus).
    bool emulate = true;
    bool rumble = true;
    int deadzone = 10;       // радиальная мёртвая зона стиков, %
    int antiDeadzone = 20;   // анти-мёртвая зона (линейный старт), %
    int maxZone = 100;       // % хода стика до максимума
    int maxOutput = 100;     // % максимального значения

    // Подсветка.
    int lightMode = kLightSolid;
    int lightR = 40, lightG = 130, lightB = 255;
    int brightness = 100;    // яркость светодиодов, %

    // Тачпад как мышь.
    bool touchMouse = true;
    int touchSensitivity = 100;   // %
    int scrollSensitivity = 100;  // %
    bool touchInvertX = false;
    bool touchInvertY = false;

    // Гироскоп как мышь.
    bool gyroMouse = false;
    int gyroSensitivity = 100;    // % (100 = как в DS4Windows)
    bool gyroInvertX = false;
    bool gyroInvertY = false;
    bool gyroHorizontal = false;  // держать геймпад горизонтально (румбинг вместо рыскания)
    int gyroDeadzone = 10;        // мёртвая зона, °/с (после масштаба)
    bool gyroSmooth = true;

    // Правый стик как мышь.
    bool stickMouse = false;
    int mouseSensitivity = 100;   // %
    int mouseDeadzone = 15;       // % от стика
    bool mouseInvertY = false;

    // HidHide: скрывать физический геймпад от других программ, пока идёт эмуляция.
    bool hideController = true;

    // Поведение.
    bool startMinimized = false;
    bool lowBatteryFlash = true;
    bool lightOffWhenNotEmulating = false;

    // Звук: передача системного аудио на геймпад (динамик / наушники).
    bool audioStream = false;          // включить звук на геймпаде
    int audioRoute = 0;                // kAudioRouteJack или kAudioRouteSpeaker
    int audioHeadphoneVolume = 60;     // % громкости гарнитуры (0..100)
    int audioSpeakerVolume = 60;       // % громкости динамика геймпада (0..100)
    std::wstring audioProcess;         // захватывать звук только этого .exe; пусто = весь системный
};

// Куда выводить звук на геймпаде (аудио-настройки).
enum { kAudioRouteJack = 0, kAudioRouteSpeaker = 1 };

// Имя приложения для ключа реестра настроек.
#define REG_APP_KEY L"Software\\DS4 Hub"

void SettingsLoad(Settings& s);
void SettingsSave(const Settings& s);
