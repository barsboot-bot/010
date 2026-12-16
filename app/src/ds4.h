// Разбор отчётов DualShock 4, калибровка датчиков, формирование выходных отчётов.
#pragma once
#include "common.h"

// Кнопки в виде битовой маски (совпадает с порядком в состоянии).
enum PadButton : uint32_t {
    B_SQUARE = 1u << 0,
    B_CROSS = 1u << 1,
    B_CIRCLE = 1u << 2,
    B_TRIANGLE = 1u << 3,
    B_L1 = 1u << 4,
    B_R1 = 1u << 5,
    B_L2 = 1u << 6,
    B_R2 = 1u << 7,
    B_SHARE = 1u << 8,
    B_OPTIONS = 1u << 9,
    B_L3 = 1u << 10,
    B_R3 = 1u << 11,
    B_PS = 1u << 12,
    B_TOUCH = 1u << 13,
    B_DPAD_UP = 1u << 14,
    B_DPAD_RIGHT = 1u << 15,
    B_DPAD_DOWN = 1u << 16,
    B_DPAD_LEFT = 1u << 17,
};

struct TouchPoint {
    bool active = false;
    uint8_t id = 0;
    int x = 0, y = 0; // 0..1919, 0..941
};

// Сырые и откалиброванные данные одного входного отчёта.
struct PadState {
    uint8_t lx = 128, ly = 128, rx = 128, ry = 128;
    uint8_t l2 = 0, r2 = 0;
    uint32_t buttons = 0;
    int dpad = 8; // 0..7 по кругу, 8 — нейтраль (как в отчёте)

    bool touchActive[2] = {false, false};
    uint8_t touchId[2] = {0, 0};
    int touchX[2] = {0, 0}, touchY[2] = {0, 0};
    uint8_t touchPacket = 0;
    bool touchButton = false; // нажатие тачпада (клик)

    // Гироскоп, °/с (масштаб 16 ед./°/с, как в DS4Windows: gyroYaw = -X/256 и т. п.)
    int gyroYawFull = 0, gyroPitchFull = 0, gyroRollFull = 0; // «полные» значения (ед. × 16)
    double gyroYaw = 0, gyroPitch = 0, gyroRoll = 0;          // °/с
    double accelX = 0, accelY = 0, accelZ = 0;                // g
    bool haveMotion = false;

    // Батарея.
    int battery = 100;
    bool charging = false;
    bool batteryKnown = true;

    // Аудиоразъёмы (из того же байта состояния, что и заряд): бит 5 — наушники в гнезде,
    // бит 6 — микрофон гарнитуры. audioStatusKnown == false, если байт состояния невалиден
    // (USB: r[31] & 0x04, в т. ч. адаптер без геймпада; BT: r[1] & 0x80 == 0).
    bool audioStatusKnown = false;
    bool headphones = false;
    bool headsetMic = false;

    // Служебное.
    double timestamp = 0; // мс по QPC
    uint32_t reportCounter = 0;
    bool valid = false;
};

// Калибровка датчиков из feature-отчёта.
struct PadCalibration {
    bool valid = false;
    int gyroBias[3] = {0, 0, 0};         // pitch, yaw, roll (сырые смещения)
    int gyroNumer[3] = {1, 1, 1};        // числитель масштаба (p/y/r)
    int gyroDenom[3] = {1, 1, 1};        // знаменатель (единица = без коррекции)
    int accelBias[3] = {0, 0, 0};        // X, Y, Z (сырые смещения)
    int accelNumer[3] = {1, 1, 1};       // 16384 при валидной калибровке
    int accelDenom[3] = {1, 1, 1};       // размах ±g по оси
};

class Ds4Parser {
public:
    // Разобрать калибровочный отчёт: USB — feature 0x02 (37 байт), BT — 0x05 (41 байт с CRC).
    // btOrder — порядок полей как у Bluetooth (у адаптера Sony 0x0BA0 feature 0x02 тоже в этом
    // порядке), hasCrc — последние 4 байта содержат CRC-32 с затравкой 0xA3 (только 0x05 BT).
    static bool ParseCalibration(const uint8_t* report, size_t len, bool btOrder, bool hasCrc, PadCalibration& cal);
    // Калибровка по умолчанию, если отчёт не получен.
    static PadCalibration DefaultCalibration();
    // Разобрать входной отчёт.
    //  report — буфер, начиная с байта номера отчёта (report[0] = ID).
    static bool ParseInput(const uint8_t* report, size_t len, bool bluetooth, const PadCalibration& cal, PadState& st);
    // Проверка CRC BT-пакета (полный пакет с ID 0x11, 78 байт).
    static bool CheckInputCrcBt(const uint8_t* report, size_t len);
    // CRC-32 (zlib).
    static uint32_t Crc32(uint32_t crc, const uint8_t* data, size_t len);
};

// Сборка выходных отчётов.
// outUsb — буфер ≥ 32 байт, outBt — ≥ 78 байт. Возвращает длину отчёта.
size_t Ds4BuildOutputUsb(uint8_t* out, uint8_t smallMotor, uint8_t largeMotor, uint8_t r, uint8_t g, uint8_t b, uint8_t flashOn,
                         uint8_t flashOff);
size_t Ds4BuildOutputBt(uint8_t* out, uint8_t smallMotor, uint8_t largeMotor, uint8_t r, uint8_t g, uint8_t b, uint8_t flashOn,
                        uint8_t flashOff, uint8_t btPollRate);

// --- Звук на геймпад ---------------------------------------------------------

// Bluetooth: байт 2 отчётов 0x11/0x17. 0xA0 — аудиотракт включён, обычные входные отчёты
// продолжают идти; 0x00 — выключен (обычный отчёт 0x11). Значение 0xA2 на CUH-ZCT2 глушит
// входные отчёты — не использовать.
const uint8_t kDs4AudioModeOn = 0xA0;
// Байт 5 отчёта 0x17: куда идёт поток SBC.
const uint8_t kDs4AudioTargetJack = 0x24;
const uint8_t kDs4AudioTargetSpeaker = 0x02;
// Байт 25 отчёта 0x11 (и байт 23 отчёта 0x05 на USB): «защёлка» настроек звука.
const uint8_t kDs4AudioLatch = 0x85;
// Максимум громкости в регистре геймпада: 0x4F (так пишут Chromium, DS4Windows, PadForge).
const uint8_t kDs4VolumeMax = 0x4F;
// Биты валидности громкостей: байт 3 отчёта 0x11 (BT) и байт 1 отчёта 0x05 (USB).
const uint8_t kDs4VolFlagHeadphoneL = 0x10;
const uint8_t kDs4VolFlagHeadphoneR = 0x20;
const uint8_t kDs4VolFlagMic = 0x40;
const uint8_t kDs4VolFlagSpeaker = 0x80;

// Громкость 0..100 % → байт регистра 0..0x4F (0 — выключено).
inline uint8_t Ds4VolumeByte(int percent) {
    int p = ClampI(percent, 0, 100);
    return (uint8_t)RoundI(p * (double)kDs4VolumeMax / 100.0);
}

// Завершить Bluetooth-отчёт: CRC-32 (zlib) по байту транзакции 0xA2 и report[0..totalLen-5]
// записывается в последние 4 байта (little-endian).
void Ds4SignBtReport(uint8_t* report, size_t totalLen);

// Bluetooth 0x11 (78 байт): свет и вибрация, а при audio=true — ещё и включение звука:
// [2]=0xA0, [3] |= 0xF0, громкости [21]=[22] (гнездо) или [24] (динамик), [25]=0x85.
// При audio=false — обычный отчёт: [2]=0, [3]=0x07 (звук выключен).
size_t Ds4BuildOutputBtAudio(uint8_t* out, uint8_t smallMotor, uint8_t largeMotor, uint8_t r, uint8_t g, uint8_t b, uint8_t btPollRate,
                             bool audio, bool speaker, uint8_t volume);

// Bluetooth 0x17 (462 байта): заголовок потока SBC: [0]=0x17, [1]=0x40|poll, [2]=0xA0,
// [3..4] номер первого кадра (LE), [5]=0x24 (гнездо) или 0x02 (динамик). Кадры SBC
// (4 × 109 байт) пишутся в [6..441] отдельно, затем Ds4SignBtReport().
size_t Ds4BuildAudioStreamHeader(uint8_t* out, uint16_t frameNumber, bool speaker, uint8_t btPollRate);
// Готовый 0x17 из четырёх кадров SBC (nullptr — нулевой кадр) с CRC.
size_t Ds4BuildAudioStreamBt(uint8_t* out, uint16_t frameNumber, bool speaker, const uint8_t* const frames[4], uint8_t btPollRate);

// USB 0x05 (32 байта): свет и вибрация, а при audio=true — ещё и громкости с защёлкой:
// route 0 (гнездо): [1]|=0x10|0x20, [19]=[20]=volHp; route 3 (динамик): [1]|=0x80, [22]=volSp,
// [23]=0x85; route 2 (гнездо + динамик): все флаги, [19]=[20]=volHp, [22]=volSp, [23]=0x85.
// Байт 23 = 0x85 нужен в каждом отчёте с динамиком: касание вибрации сбрасывает его громкость.
size_t Ds4BuildOutputUsbAudio(uint8_t* out, uint8_t smallMotor, uint8_t largeMotor, uint8_t r, uint8_t g, uint8_t b, bool audio, uint8_t route,
                              uint8_t volHp, uint8_t volSp);

// USB feature-отчёт 0xE0 «Set Audio Output» (3 байта: E0 00 маршрут). Маршруты: 0 — гнездо
// (левый и правый), 1 — гнездо (только левый), 2 — левый в гнездо и правый в динамик,
// 3 — динамик (только правый), 4 — выключено.
const uint8_t kDs4UsbRouteJack = 0;
const uint8_t kDs4UsbRouteMonoJack = 1;
const uint8_t kDs4UsbRouteBoth = 2;
const uint8_t kDs4UsbRouteSpeaker = 3;
const uint8_t kDs4UsbRouteOff = 4;
size_t Ds4BuildUsbRoute(uint8_t* out, uint8_t route);

// USB: есть ли у геймпада собственный USB-звук — только v2 (0x09CC) и адаптер Sony (0x0BA0).
inline bool Ds4UsbHasAudio(uint16_t pid) { return pid == kPidDs4V2 || pid == kPidDs4Dongle; }

// Имя кнопки для UI.
const wchar_t* ButtonName(uint32_t bit);
