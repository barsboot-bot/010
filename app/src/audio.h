// Аудио-модуль: передача системного звука на DualShock 4.
//
// * Bluetooth / Sony Wireless Adapter: WASAPI loopback → линейный ресамплер 32 кГц →
//   SBC-кодировальщик (109 байт на 128 сэмплов) → отчёт 0x17 (4 кадра, 16 мс) с постоянным
//   темпом; при нехватке буфера отправляются кадры тишины, чтобы DSP не «хлопал».
// * USB v2 (09CC): Windows сама воспроизводит звук на геймпаде (USB Audio); модуль
//   выставляет маршрут feature-отчётом E0 (гнездо/динамик) и громкость в 0x05.
#pragma once
#include "common.h"
#include "config.h"
#include "hid.h"

// Каким способом устройство принимает звук от ПК.
enum class AudioLink {
    None,       // передача звука не поддерживается (USB v1)
    Bluetooth,  // BT или dongle: поток SBC-кадров отчётом 0x17
    UsbAudio,   // USB v2: маршрут E0 + громкость, звук идёт по стеку USB Audio
};

AudioLink AudioLinkOf(const PadInfo& info);

// Записать маршрут аудио геймпада (feature-отчёт 0xE0: 0 — гнездо, 3 — динамик, 4 — выкл).
// Сначала пробуем короткий 3-байтовый отчёт, затем — во всю длину FeatureReport.
bool PadAudioWriteUsbRoute(HidPad& pad, uint8_t route);

// Синхронизировать BT-поток звука с настройками:
//   s.audioStream == false → остановить поток (если запущен);
//   true → запустить (если ещё не запущен) и обновить цель (гнездо/динамик).
// Возвращает false, если запустить не удалось (причина — в логе, повтор по таймеру).
bool PadAudioSyncBt(HidPad& pad, const Settings& s);

// Остановить BT-поток геймпада (идемпотентно) — вызывается при отключении и перед выходом.
void PadAudioStopBt(HidPad& pad);

// «Процессный» захват: имя .exe (например «cs2.exe»), пусто = весь системный звук.
// На геймпад пойдёт звук только этого процесса и его дочерних (Windows 10 20348+ /
// Windows 11); остальные приложения на геймпаде не слышны. Работает для BT-потока.
void SetCaptureProcess(const std::wstring& name);

// Все запущенные имена .exe (без путей), без дублей, отсортированы — для списка в настройках.
void EnumProcessNames(std::vector<std::wstring>& out);
