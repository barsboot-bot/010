#include "mapping.h"
#include "ViGEm/Common.h"

const wchar_t* ActionName(int action) {
    switch (action) {
        case A_DISCONNECT: return U16("Отключить геймпад");
        case A_EMULATION: return U16("Эмуляция Xbox 360");
        case A_LIGHT_NEXT: return U16("Следующая подсветка");
        case A_SHOW: return U16("Показать окно");
        case A_TPMOUSE: return U16("Тачпад-мышь");
    }
    return L"";
}

void HsvToRgb(double h, double s, double v, uint8_t rgb[3]) {
    if (s <= 0) {
        uint8_t g = (uint8_t)ClampI(RoundI(v * 255.0), 0, 255);
        rgb[0] = rgb[1] = rgb[2] = g;
        return;
    }
    h = std::fmod(h, 360.0);
    if (h < 0) h += 360.0;
    double c = v * s;
    double x = c * (1.0 - std::fabs(std::fmod(h / 60.0, 2.0) - 1.0));
    double m = v - c;
    double r = 0, g = 0, b = 0;
    if (h < 60) { r = c; g = x; }
    else if (h < 120) { r = x; g = c; }
    else if (h < 180) { g = c; b = x; }
    else if (h < 240) { g = x; b = c; }
    else if (h < 300) { r = x; b = c; }
    else { r = c; b = x; }
    rgb[0] = (uint8_t)ClampI(RoundI((r + m) * 255.0), 0, 255);
    rgb[1] = (uint8_t)ClampI(RoundI((g + m) * 255.0), 0, 255);
    rgb[2] = (uint8_t)ClampI(RoundI((b + m) * 255.0), 0, 255);
}

// Один стик: радиальная мёртвая зона и масштабирование, как SetCurveAndDeadzone (Radial) в DS4Windows.
// На выходе — отклонения от центра в диапазоне примерно -128..127.
static void ScaleStick(uint8_t rawX, uint8_t rawY, const Settings& s, double& outX, double& outY) {
    double dx = (double)rawX - 128.0, dy = (double)rawY - 128.0;
    double dead = (double)s.deadzone;
    double dist2 = dx * dx + dy * dy;
    if (s.deadzone > 0 && dist2 <= dead * dead) {
        outX = outY = 0.0;
        return;
    }
    double maxXValue = rawX >= 128 ? 127.0 : -128.0;
    double maxYValue = rawY >= 128 ? 127.0 : -128.0;
    double ratio = (double)s.maxZone / 100.0;
    double maxOutRatio = (double)s.maxOutput / 100.0;
    double maxZoneXNegValue = ratio * -128.0 + 128.0;
    double maxZoneXPosValue = ratio * 127.0 + 128.0;
    double maxZoneX = rawX >= 128 ? (maxZoneXPosValue - 128.0) : (maxZoneXNegValue - 128.0);
    double maxZoneY = rawY >= 128 ? (maxZoneXPosValue - 128.0) : (maxZoneXNegValue - 128.0);

    double r = std::atan2(-dy, dx);
    double cosr = std::fabs(std::cos(r)), sinr = std::fabs(std::sin(r));
    double curX = ClampD((double)rawX, maxZoneXNegValue, maxZoneXPosValue);
    double curY = ClampD((double)rawY, maxZoneXNegValue, maxZoneXPosValue);
    double tx = 0, ty = 0;
    if (s.deadzone > 0) {
        double deadX = cosr * (dead / 127.0) * maxXValue; // со знаком, как в DS4Windows
        double deadY = sinr * (dead / 127.0) * maxYValue;
        if (dist2 > dead * dead) {
            tx = (curX - 128.0 - deadX) / (maxZoneX - deadX);
            ty = (curY - 128.0 - deadY) / (maxZoneY - deadY);
        }
    } else {
        tx = (curX - 128.0) / maxZoneX;
        ty = (curY - 128.0) / maxZoneY;
    }
    if (s.maxOutput != 100) {
        double maxOutXRatio = std::min(cosr * maxOutRatio / 0.99, 1.0);
        double maxOutYRatio = std::min(sinr * maxOutRatio / 0.99, 1.0);
        tx = ClampD(tx, 0.0, maxOutXRatio);
        ty = ClampD(ty, 0.0, maxOutYRatio);
    }
    double antiX = s.antiDeadzone > 0 ? (s.antiDeadzone * 0.01) * cosr : 0.0;
    double antiY = s.antiDeadzone > 0 ? (s.antiDeadzone * 0.01) * sinr : 0.0;
    outX = tx > 0.0 ? (((1.0 - antiX) * tx + antiX) * maxXValue) : 0.0;
    outY = ty > 0.0 ? (((1.0 - antiY) * ty + antiY) * maxYValue) : 0.0;
}

static int16_t ToXInputAxis(double v, bool flip) {
    // v в диапазоне -128..127 (как отклонение байта от 128), перевод в -32768..32767.
    if (v >= 0) v = v * (32767.0 / 127.0);
    else v = v * (32768.0 / 128.0);
    if (flip) v = -v;
    return (int16_t)ClampI((int)std::lround(v), -32768, 32767);
}

void StickToXInput(uint8_t x, uint8_t y, const Settings& s, int& outX, int& outY) {
    double sx = 0, sy = 0;
    ScaleStick(x, y, s, sx, sy);
    outX = ToXInputAxis(sx, false);
    outY = ToXInputAxis(sy, true); // в XInput вверх = плюс, а у стика вверх = 0
}

X360Report MapToX360(const PadState& st, const Settings& s, bool guideHeld) {
    X360Report r;
    uint32_t b = st.buttons;
    if (b & B_CROSS) r.buttons |= XUSB_GAMEPAD_A;
    if (b & B_CIRCLE) r.buttons |= XUSB_GAMEPAD_B;
    if (b & B_SQUARE) r.buttons |= XUSB_GAMEPAD_X;
    if (b & B_TRIANGLE) r.buttons |= XUSB_GAMEPAD_Y;
    if (b & B_L1) r.buttons |= XUSB_GAMEPAD_LEFT_SHOULDER;
    if (b & B_R1) r.buttons |= XUSB_GAMEPAD_RIGHT_SHOULDER;
    if (b & B_SHARE) r.buttons |= XUSB_GAMEPAD_BACK;
    if (b & B_OPTIONS) r.buttons |= XUSB_GAMEPAD_START;
    if (b & B_L3) r.buttons |= XUSB_GAMEPAD_LEFT_THUMB;
    if (b & B_R3) r.buttons |= XUSB_GAMEPAD_RIGHT_THUMB;
    if ((b & (B_PS | B_TOUCH)) || guideHeld) r.buttons |= XUSB_GAMEPAD_GUIDE;
    if (b & B_DPAD_UP) r.buttons |= XUSB_GAMEPAD_DPAD_UP;
    if (b & B_DPAD_RIGHT) r.buttons |= XUSB_GAMEPAD_DPAD_RIGHT;
    if (b & B_DPAD_DOWN) r.buttons |= XUSB_GAMEPAD_DPAD_DOWN;
    if (b & B_DPAD_LEFT) r.buttons |= XUSB_GAMEPAD_DPAD_LEFT;
    r.leftTrigger = st.l2;
    r.rightTrigger = st.r2;
    int lx, ly, rx, ry;
    StickToXInput(st.lx, st.ly, s, lx, ly);
    StickToXInput(st.rx, st.ry, s, rx, ry);
    r.lx = (int16_t)lx;
    r.ly = (int16_t)ly;
    r.rx = (int16_t)rx;
    r.ry = (int16_t)ry;
    return r;
}

void LightColor(const Settings& s, int batteryPercent, bool batteryKnown, double tickMs, uint8_t rgb[3]) {
    switch (s.lightMode) {
        case kLightOff:
            rgb[0] = rgb[1] = rgb[2] = 0;
            return;
        case kLightSolid:
            HsvToRgb(0, 0, 0, rgb);
            rgb[0] = (uint8_t)s.lightR;
            rgb[1] = (uint8_t)s.lightG;
            rgb[2] = (uint8_t)s.lightB;
            return;
        case kLightPulse:
        case kLightRainbow: {
            // Радуга: полный оборот за 10 с (как в DS4-Native: 0.0036 °/мс при скорости 1).
            double deg = std::fmod(tickMs * 0.036, 360.0);
            if (s.lightMode == kLightRainbow) {
                HsvToRgb(deg, 1.0, 1.0, rgb);
            } else {
                // Пульсация выбранного цвета: плавное дыхание 0.35..1.0.
                double phase = 0.5 + 0.5 * std::sin(tickMs * 0.0025);
                double level = 0.35 + 0.65 * phase;
                rgb[0] = (uint8_t)(s.lightR * level);
                rgb[1] = (uint8_t)(s.lightG * level);
                rgb[2] = (uint8_t)(s.lightB * level);
            }
            return;
        }
        case kLightBattery:
            if (!batteryKnown) { rgb[0] = 10; rgb[1] = 132; rgb[2] = 255; }
            else if (batteryPercent < 15) { rgb[0] = 255; rgb[1] = 40; rgb[2] = 30; }
            else if (batteryPercent < 35) { rgb[0] = 255; rgb[1] = 190; rgb[2] = 0; }
            else { rgb[0] = 30; rgb[1] = 220; rgb[2] = 70; }
            return;
    }
    rgb[0] = rgb[1] = rgb[2] = 0;
}
