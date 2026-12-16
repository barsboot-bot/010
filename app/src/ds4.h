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
    // Разобрать калибровочный отчёт: USB — feature 0x02 (37 байт), BT — 0x05 (41 байт).
    static bool ParseCalibration(const uint8_t* report, size_t len, bool bluetooth, PadCalibration& cal);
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

// Имя кнопки для UI.
const wchar_t* ButtonName(uint32_t bit);
