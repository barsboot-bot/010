#include "app.h"
#include "audio.h"
#include "mapping.h"
#include "mouse.h"
#include "input.h"
#include "hidhide.h"
#include <atomic>

// ---------------------------------------------------------------------------
// Рабочий поток одного геймпада.

struct PadWorker {
    PadManager* mgr = nullptr;
    PadInfo info;
    HANDLE thread = nullptr;
    std::atomic<bool> stop{false};
    std::atomic<bool> gone{false};
    HANDLE wake = nullptr; // EVENT: будит поток вывода (вибрация изменилась)
    HANDLE done = nullptr; // EVENT: поток завершился

    CRITICAL_SECTION lock = {};
    PadState state;
    uint32_t seq = 0;
    double rateHz = 0;
    double lastReportMs = 0;
    std::atomic<bool> alive{false};
    std::atomic<bool> ready{false}; // получает отчёты

    // Виртуальный геймпад (только в потоке воркера).
    PVIGEM_TARGET target = nullptr;
    std::atomic<bool> targetFailed{false};
    std::atomic<int> xinputSlot{-1};
    std::atomic<int> rumbleStrong{0}, rumbleWeak{0};
    std::atomic<bool> emulating{false};

    // Калибровка датчиков.
    PadCalibration calib;
    bool calibLoaded = false;

    // Мыши.
    TouchMouse touchMouse;
    GyroMouse gyroMouse;
    StickMouse stickMouse;
    double lastLoopMs = 0;

    // Выходной отчёт: последний отправленный и время.
    uint8_t lastOut[78] = {};
    DWORD lastOutLen = 0;
    double lastOutputMs = 0;
    int lastOutBattery = -2;
    bool outInit = false;

    // Звук (только поток воркера).
    bool btAudioActive = false;      // BT-поток 0x17 запущен
    bool usbAudioActive = false;     // звук включён настройками (USB v2 / dongle)
    double audioTryMs = -10000;      // последняя попытка старта BT-потока (первая — сразу)
    bool audioFailLogged = false;
    uint8_t outputRoute = 0xFF;      // последний успешно записанный маршрут E0
    uint8_t routeWindowFor = 0xFF;   // маршрут, для которого открыто окно повторов
    double routeFirstMs = 0, routeLastMs = 0;
    bool routeGaveUp = false;

    // Гироскоп: авто-подстройка смещения, если калибровка не пришла.
    bool gyroOffsetValid = false;
    double gyroOff[3] = {0, 0, 0};
    double gyroOffSum[3] = {0, 0, 0};
    int gyroOffSamples = 0;

    PadWorker() { InitializeCriticalSection(&lock); }
    ~PadWorker() {
        if (wake) CloseHandle(wake);
        if (done) CloseHandle(done);
        DeleteCriticalSection(&lock);
    }
};

static VOID CALLBACK OnX360Notification(PVIGEM_CLIENT, PVIGEM_TARGET, UCHAR largeMotor, UCHAR smallMotor, UCHAR, LPVOID user) {
    PadWorker* w = (PadWorker*)user;
    if (!w) return;
    w->rumbleStrong = largeMotor;
    w->rumbleWeak = smallMotor;
    if (w->wake) SetEvent(w->wake);
}

// Отправка выходного отчёта на реальный геймпад (свет/вибрация).
// Отчёт уходит, только если что-то изменилось или принудительно (force).
// weak/strong — малый и большой мотор. Имена small/large запрещены: small — это
// макрос Windows SDK (rpcndr.h: #define small char), large рядом с ним тоже не использовать.
static void SendPadOutput(HidPad& pad, PadWorker* w, const Settings& s, uint8_t weak, uint8_t strong, double nowMs, bool force) {
    uint8_t rgb[3] = {0, 0, 0};
    bool emu = w->emulating.load();
    int batt = w->lastOutBattery;
    if (!(s.lightOffWhenNotEmulating && !emu)) {
        LightColor(s, batt, batt >= 0, nowMs, rgb);
        double br = ClampI(s.brightness, 0, 100) / 100.0;
        rgb[0] = (uint8_t)(rgb[0] * br);
        rgb[1] = (uint8_t)(rgb[1] * br);
        rgb[2] = (uint8_t)(rgb[2] * br);
    }
    uint8_t buf[78] = {};
    DWORD len = 0;
    // Стиль отчёта: BT и dongle говорят отчётом 0x11; USB v2 — 0x05.
    const bool btStyle = pad.IsBluetooth();
    // Маршрут E0 умеют USB v2 (09CC, по проводу) и dongle (0BA0) — не BT-геймпады.
    const bool e0Capable = w->info.dongle || (!btStyle && Ds4UsbHasAudio(w->info.pid));
    // Включённый аудиотракт: у BT-геймпада это поток 0x17, у USB v2/dongle — звук по USB.
    const bool armAudio = (btStyle && !w->info.dongle) ? w->btAudioActive : w->usbAudioActive;
    uint8_t route = kDs4UsbRouteJack;
    if (e0Capable && armAudio)
        route = (s.audioRoute == kAudioRouteSpeaker) ? kDs4UsbRouteSpeaker : kDs4UsbRouteJack;
    if (btStyle) {
        // Аудиотракт: пока идёт поток 0x17 — poll 0 (как в DS4Native), иначе обычные 4 мс.
        // У dongle потока нет (звук по USB), поэтому его poll всегда 4.
        bool speaker = armAudio && s.audioRoute == kAudioRouteSpeaker;
        int pct = speaker ? s.audioSpeakerVolume : s.audioHeadphoneVolume;
        uint8_t vol = Ds4VolumeByte(ClampI(pct, 0, 100));
        uint8_t poll = w->btAudioActive ? 0 : 4;
        len = (DWORD)Ds4BuildOutputBtAudio(buf, weak, strong, rgb[0], rgb[1], rgb[2], poll, armAudio, speaker, vol);
    } else if (Ds4UsbHasAudio(w->info.pid)) {
        uint8_t volHp = Ds4VolumeByte(ClampI(s.audioHeadphoneVolume, 0, 100));
        uint8_t volSp = Ds4VolumeByte(ClampI(s.audioSpeakerVolume, 0, 100));
        len = (DWORD)Ds4BuildOutputUsbAudio(buf, weak, strong, rgb[0], rgb[1], rgb[2], armAudio, route, volHp, volSp);
    } else {
        len = (DWORD)Ds4BuildOutputUsb(buf, weak, strong, rgb[0], rgb[1], rgb[2], 0, 0);
    }

    // USB-аудио: маршрут E0 пишем feature-отчётом после отчёта с вибрацией (как в PadForge #546).
    // Первую запись делаем сразу при включении звука, повторы — раз в секунду в течение 5 с;
    // устройство не трогаем, если мы его не настраивали и звук не включён.
    bool routeAttempt = false;
    if (e0Capable && (armAudio || w->outputRoute != 0xFF)) {
        if (route != w->routeWindowFor) {
            w->routeWindowFor = route;
            w->routeFirstMs = nowMs;
            w->routeLastMs = 0;
            w->routeGaveUp = false;
        }
        if (route != w->outputRoute && !w->routeGaveUp) {
            if (nowMs - w->routeFirstMs > 5000) {
                w->routeGaveUp = true;
                Log(L"USB-аудио: маршрут E0=%u не записался за 5 с", (unsigned)route);
            } else if (w->routeLastMs == 0 || nowMs - w->routeLastMs >= 1000) {
                routeAttempt = true;
                w->routeLastMs = nowMs;
                force = true;  // гарантированно дойти до записи
            }
        }
    }

    // Не чаще ~40 раз в секунду: геймпад не любит шквал выходных отчётов.
    if (!force && w->outInit && nowMs - w->lastOutputMs < 25) return;
    if (!force && w->outInit && len == w->lastOutLen && memcmp(buf, w->lastOut, len) == 0 && !routeAttempt) return;
    if (pad.WriteOutput(buf, len)) {
        memcpy(w->lastOut, buf, len);
        w->lastOutLen = len;
        w->lastOutputMs = nowMs;
        w->outInit = true;
    }
    if (routeAttempt) {
        if (PadAudioWriteUsbRoute(pad, route)) {
            Log(L"USB-аудио: маршрут E0 = %u", (unsigned)route);
            w->outputRoute = route;
        } else {
            Log(L"USB-аудио: не удалось записать маршрут E0 = %u", (unsigned)route);
        }
    }
}

static bool IsIdleState(const PadState& st) {
    if (st.buttons) return false;
    if (st.l2 > 0 || st.r2 > 0) return false;
    const int slop = 64;
    if (st.lx <= 127 - slop || st.lx >= 128 + slop || st.ly <= 127 - slop || st.ly >= 128 + slop) return false;
    if (st.rx <= 127 - slop || st.rx >= 128 + slop || st.ry <= 127 - slop || st.ry >= 128 + slop) return false;
    if (st.touchActive[0] || st.touchActive[1] || st.touchButton) return false;
    return true;
}

static void SetEmulating(PadWorker* w, PadManager* mgr, bool on) {
    if (!mgr->VigEmReady()) on = false;
    if (on == (w->target != nullptr)) return;
    if (on) {
        w->targetFailed = false;
        PVIGEM_TARGET t = mgr->Vigem().AddX360(OnX360Notification, w);
        if (!t) {
            w->targetFailed = true;
            w->emulating = false;
            w->xinputSlot = -1;
            return;
        }
        w->target = t;
        w->xinputSlot = mgr->Vigem().UserIndex(t);
    } else {
        if (w->target) mgr->Vigem().RemoveX360(w->target);
        w->target = nullptr;
        w->xinputSlot = -1;
        w->rumbleStrong = 0;
        w->rumbleWeak = 0;
    }
    w->emulating = w->target != nullptr;
    if (mgr->NotifyHwnd()) PostMessageW(mgr->NotifyHwnd(), WM_APP_PADS, 0, 0);
}

static bool LoadCalibration(HidPad& pad, PadCalibration& cal) {
    uint8_t buf[64] = {};
    if (pad.IsBluetooth() && !pad.Info().dongle) {
        // Bluetooth: feature 0x05, 41 байт, порядок Plus/Minus как у BT, с CRC (0xA3).
        for (int tries = 0; tries < 5; ++tries) {
            memset(buf, 0, sizeof(buf));
            buf[0] = 0x05;
            if (pad.GetFeature(buf, 41) && Ds4Parser::ParseCalibration(buf, 41, true, true, cal)) return true;
        }
    } else if (pad.Info().dongle) {
        // Dongle: feature 0x02, 37 байт, порядок калибровки как у BT, но без CRC.
        for (int tries = 0; tries < 5; ++tries) {
            memset(buf, 0, sizeof(buf));
            buf[0] = 0x02;
            if (pad.GetFeature(buf, 37) && Ds4Parser::ParseCalibration(buf, 37, true, false, cal)) return true;
        }
    } else {
        memset(buf, 0, sizeof(buf));
        buf[0] = 0x02;
        if (pad.GetFeature(buf, 37) && Ds4Parser::ParseCalibration(buf, 37, false, false, cal)) return true;
    }
    cal = Ds4Parser::DefaultCalibration();
    return false;
}

DWORD WINAPI PadManager::WorkerThread(LPVOID param) {
    PadWorker* w = (PadWorker*)param;
    PadManager* mgr = w->mgr;
    Settings s = mgr->GetSettings();
    uint32_t settingsGen = mgr->SettingsGeneration();
    w->wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    w->done = CreateEventW(nullptr, TRUE, FALSE, nullptr);

    HidPad pad;
    if (!pad.Open(w->info)) {
        w->gone = true;
        SetEvent(w->done);
        return 0;
    }
    w->alive = true;

    w->calibLoaded = LoadCalibration(pad, w->calib);

    // Серийный номер / MAC: USB — через feature 0x12, BT — строка дескриптора.
    if (w->info.serial.empty()) {
        if (pad.IsBluetooth()) {
            wchar_t ser[128] = {};
            if (pad.GetSerialString(ser, 127)) {
                std::wstring mac = MacFromText(ser);
                w->info.serial = mac.empty() ? std::wstring(ser) : mac;
            }
        } else {
            uint8_t ser[64] = {};
            ser[0] = 0x12;
            if (pad.GetFeature(ser, 64)) {
                wchar_t buf[32];
                _snwprintf(buf, 31, L"%02X:%02X:%02X:%02X:%02X:%02X", ser[6], ser[5], ser[4], ser[3], ser[2], ser[1]);
                w->info.serial = buf;
            }
        }
    }
    if (w->info.serial.empty()) w->info.serial = MacFromText(w->info.devicePath);
    if (w->info.serial.empty()) w->info.serial = L"unknown";
    if (mgr->NotifyHwnd()) PostMessageW(mgr->NotifyHwnd(), WM_APP_PADS, 0, 0);

    std::vector<uint8_t> inBuf(std::max<DWORD>(pad.InputReportLen(), 96) + 16);
    const AudioLink audioLink = AudioLinkOf(w->info);
    bool haveState = false;
    PadState state;
    double lastActiveMs = NowMs();
    int crcFails = 0;
    uint64_t rateCount = 0;
    double rateStart = NowMs();
    double lastUiNotify = 0;
    double firstReportMs = 0;

    while (!w->stop && !mgr->Stopping()) {
        DWORD got = 0;
        bool ok = pad.Read(inBuf.data(), pad.InputReportLen(), 100, got);
        if (!ok) break; // устройство отключилось или ошибка
        double now = NowMs();
        if (got > 0) {
            const uint8_t* r = inBuf.data();
            PadState next;
            bool parsed = false;
            if (pad.IsBluetooth()) {
                if (r[0] == 0x11 && got >= 78) {
                    if (Ds4Parser::CheckInputCrcBt(r, 78)) {
                        crcFails = 0;
                        parsed = Ds4Parser::ParseInput(r, 78, true, w->calib, next);
                    } else if (++crcFails >= 50) {
                        // Долгая серия ошибок: возможно, клон с другой CRC — принимаем без проверки.
                        crcFails = 0;
                        parsed = Ds4Parser::ParseInput(r, 78, true, w->calib, next);
                    }
                } else if (r[0] == 0x01 && got >= 10) {
                    parsed = Ds4Parser::ParseInput(r, got, true, w->calib, next);
                }
            } else if (r[0] == 0x01 && got >= 10) {
                parsed = Ds4Parser::ParseInput(r, got, false, w->calib, next);
            }
            if (parsed) {
                if (!haveState) firstReportMs = now;
                state = next;
                haveState = true;
                w->ready = true;
                w->lastReportMs = now;
                ++rateCount;
                if (!IsIdleState(state)) lastActiveMs = now;
                // Если калибровка не пришла из устройства — оцениваем смещение гироскопа по первым отчётам.
                if (!w->calibLoaded && state.haveMotion && !w->gyroOffsetValid) {
                    w->gyroOffSum[0] += state.gyroPitchFull;
                    w->gyroOffSum[1] += state.gyroYawFull;
                    w->gyroOffSum[2] += state.gyroRollFull;
                    if (++w->gyroOffSamples >= 40) {
                        for (int i = 0; i < 3; ++i) w->gyroOff[i] = w->gyroOffSum[i] / w->gyroOffSamples;
                        w->gyroOffsetValid = true;
                    }
                }
            }
        } else {
            // Таймаут: если геймпад молчит слишком долго — отключился.
            if (haveState && now - w->lastReportMs > 3000) break;
            if (!haveState && firstReportMs == 0 && now - rateStart > 4000) break;
        }

        // Настройки: у каждого воркера своя копия, обновляем при смене поколения.
        uint32_t gen = mgr->SettingsGeneration();
        if (gen != settingsGen) {
            settingsGen = gen;
            s = mgr->GetSettings();
            w->outInit = false;
        }

        // Звук: старт/остановка BT-потока и USB-маршрута; неудачный старт повторяем раз в 5 с.
        if (audioLink == AudioLink::Bluetooth) {
            bool want = s.audioStream;
            if (want && !w->btAudioActive) {
                if (now - w->audioTryMs >= 5000) {
                    w->audioTryMs = now;
                    if (PadAudioSyncBt(pad, s)) {
                        w->btAudioActive = true;
                        w->outInit = false;  // отправить 0x11 с включённым трактом
                        w->audioFailLogged = false;
                    } else if (!w->audioFailLogged) {
                        w->audioFailLogged = true;
                        Log(L"Звук: не удалось запустить BT-поток (повтор каждые 5 с)");
                    }
                }
            } else if (want) {
                // Живое обновление цели (гнездо/динамик) при смене настройки.
                PadAudioSyncBt(pad, s);
            } else if (w->btAudioActive) {
                PadAudioStopBt(pad);
                w->btAudioActive = false;
                w->outInit = false;  // отправить 0x11 с выключенным трактом
            }
        } else if (audioLink == AudioLink::UsbAudio) {
            bool want = s.audioStream;
            if (want != w->usbAudioActive) {
                w->usbAudioActive = want;
                w->outInit = false;  // маршрут E0 и громкости — сразу в следующем отчёте
            }
        }

        if (!haveState) {
            if (now - lastUiNotify > 250) {
                lastUiNotify = now;
                if (mgr->NotifyHwnd()) PostMessageW(mgr->NotifyHwnd(), WM_APP_PADS, 0, 0);
            }
            continue;
        }

        int battery = state.batteryKnown ? state.battery : -1;
        if (battery != w->lastOutBattery) w->lastOutBattery = battery;

        if (now - rateStart >= 1000) {
            w->rateHz = rateCount * 1000.0 / (now - rateStart);
            rateCount = 0;
            rateStart = now;
        }

        // Виртуальный геймпад: создать или убрать.
        bool wantEmulate = s.emulate && mgr->VigEmReady() && !w->stop;
        if (wantEmulate != (w->target != nullptr) || (w->targetFailed && wantEmulate)) SetEmulating(w, mgr, wantEmulate);
        if (w->target && w->emulating) {
            X360Report xr = MapToX360(state, s, false);
            XUSB_REPORT rep = {};
            rep.wButtons = xr.buttons;
            rep.bLeftTrigger = xr.leftTrigger;
            rep.bRightTrigger = xr.rightTrigger;
            rep.sThumbLX = xr.lx;
            rep.sThumbLY = xr.ly;
            rep.sThumbRX = xr.rx;
            rep.sThumbRY = xr.ry;
            mgr->Vigem().Update(w->target, rep);
        }

        // Мышь из тачпада, гироскопа, правого стика.
        w->touchMouse.Update(state, s);
        double dt = now - w->lastLoopMs;
        if (w->lastLoopMs == 0 || dt > 100) dt = 5;
        if (dt < 0) dt = 0;
        w->lastLoopMs = now;
        if (s.gyroMouse) {
            if (w->gyroOffsetValid) {
                PadState adj = state;
                adj.gyroPitchFull -= (int)w->gyroOff[0];
                adj.gyroYawFull -= (int)w->gyroOff[1];
                adj.gyroRollFull -= (int)w->gyroOff[2];
                w->gyroMouse.Update(adj, s, dt);
            } else {
                w->gyroMouse.Update(state, s, dt);
            }
        } else {
            w->gyroMouse.Reset();
        }
        if (s.stickMouse) w->stickMouse.Update(state, s, dt);

        // Свет и вибрация.
        uint8_t weak = 0, strong = 0;
        if (s.rumble && w->target) {
            strong = (uint8_t)w->rumbleStrong.load();
            weak = (uint8_t)w->rumbleWeak.load();
        }
        bool force = !w->outInit || now - w->lastOutputMs > 4000;
        SendPadOutput(pad, w, s, weak, strong, now, force);

        // Публикация состояния для UI.
        EnterCriticalSection(&w->lock);
        w->state = state;
        w->seq = w->seq + 1;
        LeaveCriticalSection(&w->lock);

        // Автоотключение Bluetooth-геймпада по простою (10 минут).
        if (pad.IsBluetooth() && !state.charging && now - lastActiveMs > 10.0 * 60 * 1000) {
            Log(L"Простой 10 минут: отключаем %s", w->info.serial.c_str());
            if (!w->info.serial.empty() && w->info.serial != L"unknown") HidDisconnectBluetooth(w->info.serial);
            break;
        }

        if (now - lastUiNotify > 100) {
            lastUiNotify = now;
            if (mgr->NotifyHwnd()) PostMessageW(mgr->NotifyHwnd(), WM_APP_PADS, 0, 0);
        }
    }

    // Звук: остановить поток и снять тракт последним отчётом (audio=false, маршрут — гнездо).
    PadAudioStopBt(pad);
    bool audioWas = w->btAudioActive || w->usbAudioActive;
    w->btAudioActive = false;
    w->usbAudioActive = false;
    if (audioWas) SendPadOutput(pad, w, s, 0, 0, NowMs(), true);

    w->touchMouse.Reset();
    SetEmulating(w, mgr, false);
    w->ready = false;
    w->alive = false;
    w->gone = true;
    pad.Close();
    SetEvent(w->done);
    if (mgr->NotifyHwnd()) PostMessageW(mgr->NotifyHwnd(), WM_APP_PADS, 0, 0);
    return 0;
}

// ---------------------------------------------------------------------------
// PadManager.

PadManager::PadManager() {
    InitializeCriticalSection(&cs_);
    wake_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    SettingsLoad(settings_);
}

PadManager::~PadManager() {
    Stop();
    DeleteFinishedWorkers();
    if (wake_) CloseHandle(wake_);
    DeleteCriticalSection(&cs_);
}

Settings PadManager::GetSettings() {
    EnterCriticalSection(&cs_);
    Settings s = settings_;
    LeaveCriticalSection(&cs_);
    return s;
}

void PadManager::SetSettings(const Settings& s) {
    EnterCriticalSection(&cs_);
    settings_ = s;
    settingsDirty_ = true;
    ++settingsGen_;
    LeaveCriticalSection(&cs_);
    SettingsSave(s);
    if (wake_) SetEvent(wake_);
}

void PadManager::Start(HWND hwndNotify) {
    notify_ = hwndNotify;
    stop_ = false;
    ResetEvent(wake_);
    thread_ = CreateThread(nullptr, 0, ManagerThread, this, 0, nullptr);
    if (thread_) SetThreadPriority(thread_, THREAD_PRIORITY_ABOVE_NORMAL);
}

void PadManager::DeleteFinishedWorkers() {
    for (size_t i = 0; i < workers_.size();) {
        PadWorker* w = workers_[i];
        if (w->gone && !w->alive) {
            if (w->thread) {
                WaitForSingleObject(w->thread, 1000);
                CloseHandle(w->thread);
                w->thread = nullptr;
            }
            delete w;
            workers_.erase(workers_.begin() + i);
        } else {
            ++i;
        }
    }
}

void PadManager::Stop() {
    stop_ = true;
    if (wake_) SetEvent(wake_);
    EnterCriticalSection(&cs_);
    for (PadWorker* w : workers_) w->stop = true;
    LeaveCriticalSection(&cs_);
    if (thread_) {
        WaitForSingleObject(thread_, 3000);
        CloseHandle(thread_);
        thread_ = nullptr;
    }
    // Дождаться воркеров (они сами убирают виртуальные геймпады).
    double deadline = NowMs() + 4000;
    for (;;) {
        bool any = false;
        EnterCriticalSection(&cs_);
        for (PadWorker* w : workers_)
            if (!w->gone) any = true;
        LeaveCriticalSection(&cs_);
        if (!any || NowMs() > deadline) break;
        Sleep(30);
    }
    EnterCriticalSection(&cs_);
    for (PadWorker* w : workers_) {
        if (w->thread) {
            WaitForSingleObject(w->thread, 2000);
            CloseHandle(w->thread);
            w->thread = nullptr;
        }
        if (w->target) {
            vigem_.RemoveX360(w->target);
            w->target = nullptr;
        }
    }
    LeaveCriticalSection(&cs_);
    if (vigemReady_) {
        vigem_.Shutdown();
        vigemReady_ = false;
    }
    hidhide::Sync({}); // гарантированно показать всё, что скрывали
}

void PadManager::Snapshot(std::vector<PadSnapshot>& out) {
    out.clear();
    EnterCriticalSection(&cs_);
    for (PadWorker* w : workers_) {
        if (w->gone && !w->alive) continue;
        PadSnapshot sn;
        sn.info = w->info;
        sn.connected = w->ready.load();
        EnterCriticalSection(&w->lock);
        sn.state = w->state;
        sn.seq = w->seq;
        LeaveCriticalSection(&w->lock);
        sn.emulating = w->emulating.load();
        sn.targetFailed = w->targetFailed.load();
        sn.battery = w->lastOutBattery;
        sn.charging = sn.state.charging;
        sn.rateHz = w->rateHz;
        sn.xinputSlot = w->xinputSlot.load();
        for (const auto& id : hiddenIds_)
            if (!id.empty() && _wcsicmp(id.c_str(), w->info.instanceId.c_str()) == 0) sn.hidden = true;
        out.push_back(sn);
    }
    LeaveCriticalSection(&cs_);
}

void PadManager::DisconnectBluetooth(const std::wstring& idOrMac) { HidDisconnectBluetooth(idOrMac); }

// Собрать список экземпляров, которые нужно скрыть, и синхронизировать HidHide.
void PadManager::ApplyHiding(const std::vector<PadWorker*>& active) {
    if (!hidhideInstalled_) return;
    if (!hidhideReady_) {
        if (!hidhide::Installed()) {
            hidhideInstalled_ = false;
            return;
        }
        hidhideReady_ = hidhide::WhitelistSelf();
        if (!hidhideReady_) return;
    }
    Settings s = GetSettings();
    std::vector<std::wstring> want;
    if (s.hideController && vigemReady_) {
        for (PadWorker* w : active) {
            if (!w->emulating.load()) continue;
            if (w->info.instanceId.empty()) continue;
            if (std::find(want.begin(), want.end(), w->info.instanceId) == want.end()) want.push_back(w->info.instanceId);
        }
    }
    if (want != hiddenIds_) {
        hidhide::Sync(want);
        hiddenIds_ = want;
        if (notify_) PostMessageW(notify_, WM_APP_PADS, 0, 0);
    }
}

DWORD WINAPI PadManager::ManagerThread(LPVOID param) {
    PadManager* m = (PadManager*)param;
    m->ManagerLoop();
    return 0;
}

void PadManager::ManagerLoop() {
    LogOpen();
    hidhideInstalled_ = hidhide::Installed();
    if (hidhideInstalled_) {
        // Подчищаем то, что могли оставить скрытым в прошлый раз (аварийное завершение).
        hidhide::Sync({});
        hidhideReady_ = hidhide::WhitelistSelf();
    }
    nextVigemTryMs_ = 0;
    nextHideSyncMs_ = NowMs() + 500;
    nextProbeMs_ = NowMs() + 4000;

    while (!stop_) {
        double now = NowMs();
        if (!vigemReady_ && now >= nextVigemTryMs_) {
            bool ok = vigem_.Connect();
            vigemReady_ = ok;
            nextVigemTryMs_ = ok ? now : now + 5000;
            if (ok) Log(L"ViGEmBus подключён");
            if (notify_) PostMessageW(notify_, WM_APP_PADS, 0, 0);
        }

        std::vector<PadInfo> found = HidEnumeratePads();
        EnterCriticalSection(&cs_);
        DeleteFinishedWorkers();
        // Новые устройства.
        for (const PadInfo& info : found) {
            bool exists = false;
            for (PadWorker* w : workers_) {
                if (!w->gone && _wcsicmp(w->info.devicePath.c_str(), info.devicePath.c_str()) == 0) {
                    exists = true;
                    break;
                }
            }
            if (exists) continue;
            PadWorker* w = new PadWorker();
            w->mgr = this;
            w->info = info;
            workers_.push_back(w);
            w->thread = CreateThread(nullptr, 0, WorkerThread, w, 0, nullptr);
            if (w->thread) SetThreadPriority(w->thread, THREAD_PRIORITY_ABOVE_NORMAL);
            Log(L"Найден геймпад: %s (%s)", info.displayName.c_str(), info.devicePath.c_str());
            if (notify_) PostMessageW(notify_, WM_APP_PADS, 0, 0);
        }
        // Устройства, которых больше нет в системе, — останавливаем их потоки.
        for (PadWorker* w : workers_) {
            if (w->gone) continue;
            bool still = false;
            for (const PadInfo& info : found) {
                if (_wcsicmp(w->info.devicePath.c_str(), info.devicePath.c_str()) == 0) {
                    still = true;
                    break;
                }
            }
            if (!still) w->stop = true;
        }
        std::vector<PadWorker*> copy = workers_;
        LeaveCriticalSection(&cs_);

        if (now >= nextHideSyncMs_) {
            nextHideSyncMs_ = now + 250;
            ApplyHiding(copy);
        }
        // Раз в 4 с перепроверяем, что установщики драйверов не появились/не исчезли, и
        // пересоздаём виртуальные геймпады, если ViGEmBus стал доступен позже.
        if (now >= nextProbeMs_) {
            nextProbeMs_ = now + 4000;
            bool hh = hidhide::Installed();
            if (hh != hidhideInstalled_) {
                hidhideInstalled_ = hh;
                if (hh && !hidhideReady_) {
                    hidhide::Sync({});
                    hidhideReady_ = hidhide::WhitelistSelf();
                }
                if (!hh) hidhideReady_ = false;
                if (notify_) PostMessageW(notify_, WM_APP_PADS, 0, 0);
            }
        }
        WaitForSingleObject(wake_, 400);
        ResetEvent(wake_);
    }
}
