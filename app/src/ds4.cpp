#include "ds4.h"

static int16_t Le16(const uint8_t* p) { return (int16_t)(uint16_t)(p[0] | (p[1] << 8)); }

uint32_t Ds4Parser::Crc32(uint32_t crc, const uint8_t* data, size_t len) {
    static uint32_t table[256];
    static bool init = false;
    if (!init) {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            table[i] = c;
        }
        init = true;
    }
    for (size_t i = 0; i < len; ++i) crc = (crc >> 8) ^ table[(crc ^ data[i]) & 0xFF];
    return crc;
}

bool Ds4Parser::CheckInputCrcBt(const uint8_t* report, size_t len) {
    if (len < 78) return false;
    // CRC считается как zlib.crc32(0xA1 ‖ report[0..73]): seed 0xFFFFFFFF, затравка байтом 0xA1, инверсия в конце.
    uint32_t crc = Crc32(0xFFFFFFFFu, (const uint8_t*)"\xA1", 1);
    crc = ~Crc32(crc, report, 74);
    uint32_t stored = (uint32_t)report[74] | ((uint32_t)report[75] << 8) | ((uint32_t)report[76] << 16) | ((uint32_t)report[77] << 24);
    return crc == stored;
}

PadCalibration Ds4Parser::DefaultCalibration() {
    PadCalibration c;
    c.valid = false;
    return c;
}

bool Ds4Parser::ParseCalibration(const uint8_t* r, size_t len, bool btOrder, bool hasCrc, PadCalibration& cal) {
    size_t need = hasCrc ? 41 : 37;
    if (len < need) return false;
    if (hasCrc) {
        // BT feature 0x05: последние 4 байта — CRC-32 (zlib) с затравкой 0xA3.
        uint32_t crc = Crc32(0xFFFFFFFFu, (const uint8_t*)"\xA3", 1);
        crc = ~Crc32(crc, r, 37);
        uint32_t stored = (uint32_t)r[37] | ((uint32_t)r[38] << 8) | ((uint32_t)r[39] << 16) | ((uint32_t)r[40] << 24);
        if (crc != stored) return false;
        if (r[0] != 0x05) return false;
    } else if (r[0] != 0x02) {
        return false;
    }
    bool bluetooth = btOrder;

    int gyroPitchBias = Le16(r + 1), gyroYawBias = Le16(r + 3), gyroRollBias = Le16(r + 5);
    int gyroPitchPlus, gyroPitchMinus, gyroYawPlus, gyroYawMinus, gyroRollPlus, gyroRollMinus;
    if (!bluetooth) {
        gyroPitchPlus = Le16(r + 7);
        gyroPitchMinus = Le16(r + 9);
        gyroYawPlus = Le16(r + 11);
        gyroYawMinus = Le16(r + 13);
        gyroRollPlus = Le16(r + 15);
        gyroRollMinus = Le16(r + 17);
    } else {
        // Bluetooth (и донгл): плюсовые значения идут подряд, затем минусовые.
        gyroPitchPlus = Le16(r + 7);
        gyroYawPlus = Le16(r + 9);
        gyroRollPlus = Le16(r + 11);
        gyroPitchMinus = Le16(r + 13);
        gyroYawMinus = Le16(r + 15);
        gyroRollMinus = Le16(r + 17);
    }
    int gyroSpeedPlus = Le16(r + 19);
    int gyroSpeedMinus = Le16(r + 21);
    int accXPlus = Le16(r + 23), accXMinus = Le16(r + 25);
    int accYPlus = Le16(r + 27), accYMinus = Le16(r + 29);
    int accZPlus = Le16(r + 31), accZMinus = Le16(r + 33);

    PadCalibration c;
    c.gyroBias[0] = gyroPitchBias;
    c.gyroBias[1] = gyroYawBias;
    c.gyroBias[2] = gyroRollBias;
    int speed2x = gyroSpeedPlus + gyroSpeedMinus;
    // Как в DS4Windows: sensNumer = (speed+ + speed-) * 16, sensDenom = plus - minus.
    int numer = speed2x * 16;
    int den[3] = {gyroPitchPlus - gyroPitchMinus, gyroYawPlus - gyroYawMinus, gyroRollPlus - gyroRollMinus};
    // Исправление перевёрнутой оси рыскания у части ревизий DS4 v1.
    if (numer > 0 && den[1] < 0 && den[0] > 0 && den[2] > 0) den[1] = -den[1];
    bool gyroOk = den[0] != 0 && den[1] != 0 && den[2] != 0 && speed2x != 0;
    if (gyroOk) {
        for (int i = 0; i < 3; ++i) {
            c.gyroNumer[i] = numer;
            c.gyroDenom[i] = den[i];
        }
    }
    int range[3] = {accXPlus - accXMinus, accYPlus - accYMinus, accZPlus - accZMinus};
    int bias[3] = {accXPlus - range[0] / 2, accYPlus - range[1] / 2, accZPlus - range[2] / 2};
    bool accOk = range[0] != 0 && range[1] != 0 && range[2] != 0;
    for (int i = 0; i < 3; ++i) {
        if (accOk) {
            c.accelBias[i] = bias[i];
            c.accelNumer[i] = 2 * 8192;
            c.accelDenom[i] = range[i];
        }
    }
    c.valid = gyroOk || accOk;
    // Если какая-то часть невалидна — оставляем значения по умолчанию (без коррекции).
    if (!gyroOk) {
        c.gyroBias[0] = c.gyroBias[1] = c.gyroBias[2] = 0;
    }
    if (!accOk) {
        c.accelBias[0] = c.accelBias[1] = c.accelBias[2] = 0;
    }
    cal = c;
    return cal.valid;
}

bool Ds4Parser::ParseInput(const uint8_t* b, size_t len, bool bluetooth, const PadCalibration& cal, PadState& st) {
    const uint8_t* d = nullptr;
    bool full = false;
    if (bluetooth) {
        if (len < 3) return false;
        if (b[0] == 0x11) {
            if (len < 78) return false;
            d = b + 2;
            full = true;
        } else if (b[0] == 0x01) {
            if (len < 10) return false;
            d = b;
            full = false;
        } else {
            return false;
        }
    } else {
        if (b[0] != 0x01 || len < 10) return false;
        d = b;
        full = len >= 44;
        // На USB встречается только полный отчёт 0x01; если пришло меньше — разбираем как минимальный.
    }

    PadState s;
    s.lx = d[1];
    s.ly = d[2];
    s.rx = d[3];
    s.ry = d[4];
    uint8_t b5 = d[5];
    s.dpad = b5 & 0x0F;
    uint32_t btns = 0;
    if (b5 & 0x10) btns |= B_SQUARE;
    if (b5 & 0x20) btns |= B_CROSS;
    if (b5 & 0x40) btns |= B_CIRCLE;
    if (b5 & 0x80) btns |= B_TRIANGLE;
    uint8_t b6 = d[6];
    if (b6 & 0x01) btns |= B_L1;
    if (b6 & 0x02) btns |= B_R1;
    if (b6 & 0x04) btns |= B_L2;
    if (b6 & 0x08) btns |= B_R2;
    if (b6 & 0x10) btns |= B_SHARE;
    if (b6 & 0x20) btns |= B_OPTIONS;
    if (b6 & 0x40) btns |= B_L3;
    if (b6 & 0x80) btns |= B_R3;
    uint8_t b7 = d[7];
    if (b7 & 0x01) btns |= B_PS;
    if (b7 & 0x02) btns |= B_TOUCH;
    s.touchButton = (b7 & 0x02) != 0;
    s.reportCounter = (uint32_t)(b7 >> 2);
    s.l2 = d[8];
    s.r2 = d[9];
    // D-pad по кругу (0 = вверх, 1 = вверх-вправо, ... 8 = нейтраль).
    static const uint32_t kHat[9] = {B_DPAD_UP, B_DPAD_UP | B_DPAD_RIGHT, B_DPAD_RIGHT, B_DPAD_RIGHT | B_DPAD_DOWN, B_DPAD_DOWN,
                                     B_DPAD_DOWN | B_DPAD_LEFT, B_DPAD_LEFT, B_DPAD_LEFT | B_DPAD_UP, 0};
    btns |= kHat[s.dpad < 8 ? s.dpad : 8];
    s.buttons = btns;
    s.timestamp = NowMs();
    s.valid = true;

    if (full) {
        int gyroRaw[3] = {Le16(d + 13), Le16(d + 15), Le16(d + 17)}; // pitch, yaw, roll
        int accelRaw[3] = {Le16(d + 19), Le16(d + 21), Le16(d + 23)};
        // Калибровка датчиков (как в DS4Windows applyCalibs).
        int gyroC[3] = {gyroRaw[0] - cal.gyroBias[0], gyroRaw[1] - cal.gyroBias[1], gyroRaw[2] - cal.gyroBias[2]};
        for (int i = 0; i < 3; ++i) {
            if (cal.gyroDenom[i] != 0)
                gyroC[i] = (int)(gyroC[i] * (cal.gyroNumer[i] / (float)cal.gyroDenom[i]));
        }
        int accelC[3];
        for (int i = 0; i < 3; ++i) {
            int v = accelRaw[i] - cal.accelBias[i];
            if (cal.accelDenom[i] != 0) v = (int)(v * (cal.accelNumer[i] / (float)cal.accelDenom[i]));
            accelC[i] = v;
        }
        // Как в DS4Windows SixAxis.populate: yaw = -X/256, pitch = Y/256, roll = -Z/256;
        // полные значения (16 ед. на °/с): yaw = -X, pitch = Y, roll = -Z.
        s.gyroPitchFull = gyroC[0];
        s.gyroYawFull = -gyroC[1];
        s.gyroRollFull = -gyroC[2];
        s.gyroYaw = s.gyroYawFull / 16.0;
        s.gyroPitch = s.gyroPitchFull / 16.0;
        s.gyroRoll = s.gyroRollFull / 16.0;
        s.accelX = -accelC[0] / 8192.0;
        s.accelY = -accelC[1] / 8192.0;
        s.accelZ = accelC[2] / 8192.0;
        s.haveMotion = true;

        uint8_t pw = d[30];
        s.charging = (pw & 0x10) != 0;
        int level = pw & 0x0F;
        int pct = level * 100 / (s.charging ? 11 : 8);
        s.battery = ClampI(pct, 0, 100);
        s.batteryKnown = true;

        for (int i = 0; i < 2; ++i) {
            const uint8_t* t = d + 35 + i * 4;
            s.touchActive[i] = (t[0] & 0x80) == 0;
            s.touchId[i] = t[0] & 0x7F;
            s.touchX[i] = t[1] | ((t[2] & 0x0F) << 8);
            s.touchY[i] = (t[2] >> 4) | (t[3] << 4);
        }
        s.touchPacket = d[34];
        // Состояние разъёмов: d[30] — байт 30 (USB r[30], BT r[32]). Бит 5 — наушники в
        // гнезде, бит 6 — микрофон гарнитуры. На USB поля валидны, только если отчёт полной
        // длины и r[31] & 0x04 == 0 (у адаптера Sony этот бит = «геймпад не подключён»);
        // на Bluetooth полный отчёт 0x11 с валидным CRC уже проверен вызывающим кодом.
        if (bluetooth) s.audioStatusKnown = true;
        else if (len >= 64 && (d[31] & 0x04) == 0) s.audioStatusKnown = true;
        s.headphones = (d[30] & 0x20) != 0;
        s.headsetMic = (d[30] & 0x40) != 0;
    } else {
        s.battery = 99;
        s.batteryKnown = false;
        s.haveMotion = false;
    }
    st = s;
    return true;
}

static void PutLe32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

size_t Ds4BuildOutputUsb(uint8_t* out, uint8_t smallMotor, uint8_t largeMotor, uint8_t r, uint8_t g, uint8_t b, uint8_t flashOn,
                         uint8_t flashOff) {
    memset(out, 0, 32);
    out[0] = 0x05; // report ID
    out[1] = 0x07; // valid flags: rumble | lightbar | flash
    out[2] = 0x04; // haptics select: classic rumble
    out[4] = smallMotor;
    out[5] = largeMotor;
    out[6] = r;
    out[7] = g;
    out[8] = b;
    out[9] = flashOn;
    out[10] = flashOff;
    return 32;
}

size_t Ds4BuildOutputBt(uint8_t* out, uint8_t smallMotor, uint8_t largeMotor, uint8_t r, uint8_t g, uint8_t b, uint8_t flashOn,
                        uint8_t flashOff, uint8_t btPollRate) {
    memset(out, 0, 78);
    out[0] = 0x11;                    // report ID
    out[1] = (uint8_t)(0xC0 | (btPollRate & 0x3F)); // HID + CRC + poll interval
    out[3] = 0x07;                    // valid flags
    out[4] = 0x04;                    // haptics select
    out[6] = smallMotor;
    out[7] = largeMotor;
    out[8] = r;
    out[9] = g;
    out[10] = b;
    out[11] = flashOn;
    out[12] = flashOff;
    // CRC-32 как zlib.crc32(0xA2 ‖ out[0..73]); seed 0xFFFFFFFF, затравка 0xA2, инверсия в конце.
    uint32_t crc = Ds4Parser::Crc32(0xFFFFFFFFu, (const uint8_t*)"\xA2", 1);
    crc = ~Ds4Parser::Crc32(crc, out, 74);
    PutLe32(out + 74, crc);
    return 78;
}

void Ds4SignBtReport(uint8_t* report, size_t totalLen) {
    if (totalLen < 5) return;
    // CRC-32 как zlib.crc32(0xA2 ‖ report[0..totalLen-5]); seed 0xFFFFFFFF, затравка 0xA2, инверсия в конце.
    uint32_t crc = Ds4Parser::Crc32(0xFFFFFFFFu, (const uint8_t*)"\xA2", 1);
    crc = ~Ds4Parser::Crc32(crc, report, totalLen - 4);
    PutLe32(report + totalLen - 4, crc);
}

size_t Ds4BuildOutputBtAudio(uint8_t* out, uint8_t smallMotor, uint8_t largeMotor, uint8_t r, uint8_t g, uint8_t b, uint8_t btPollRate,
                             bool audio, bool speaker, uint8_t volume) {
    memset(out, 0, 78);
    out[0] = 0x11;
    out[1] = (uint8_t)(0xC0 | (btPollRate & 0x3F));
    out[2] = audio ? kDs4AudioModeOn : 0x00; // 0xA0 — аудиотракт включён; 0 — обычный отчёт
    out[3] = audio ? (uint8_t)(0x07 | 0xF0) : (uint8_t)0x07; // валидность: вибрация/свет/вспышка (+ громкости)
    out[4] = 0x04; // haptics select: классическая вибрация
    out[6] = smallMotor;
    out[7] = largeMotor;
    out[8] = r;
    out[9] = g;
    out[10] = b;
    if (audio) {
        uint8_t vol = volume > kDs4VolumeMax ? kDs4VolumeMax : volume;
        if (speaker) {
            out[21] = 0;
            out[22] = 0;
            out[24] = vol; // громкость встроенного динамика
        } else {
            out[21] = vol; // громкость гнезда, левый
            out[22] = vol; // правый
            out[24] = 0;
        }
        out[25] = kDs4AudioLatch; // защёлка: громкости/маршрут вступают в силу
    } else {
        out[25] = 0x00;
    }
    Ds4SignBtReport(out, 78);
    return 78;
}

size_t Ds4BuildAudioStreamHeader(uint8_t* out, uint16_t frameNumber, bool speaker, uint8_t btPollRate) {
    memset(out, 0, 462);
    out[0] = 0x17;
    out[1] = (uint8_t)(0x40 | (btPollRate & 0x3F)); // HID + poll interval (CRC выключен на время потока)
    out[2] = kDs4AudioModeOn;                        // 0xA0: входные отчёты продолжают идти
    out[3] = (uint8_t)(frameNumber & 0xFF);
    out[4] = (uint8_t)(frameNumber >> 8);
    out[5] = speaker ? kDs4AudioTargetSpeaker : kDs4AudioTargetJack;
    return 462;
}

size_t Ds4BuildAudioStreamBt(uint8_t* out, uint16_t frameNumber, bool speaker, const uint8_t* const frames[4], uint8_t btPollRate) {
    Ds4BuildAudioStreamHeader(out, frameNumber, speaker, btPollRate);
    for (int i = 0; i < 4; ++i)
        if (frames[i]) memcpy(out + 6 + i * 109, frames[i], 109);
    Ds4SignBtReport(out, 462);
    return 462;
}

size_t Ds4BuildOutputUsbAudio(uint8_t* out, uint8_t smallMotor, uint8_t largeMotor, uint8_t r, uint8_t g, uint8_t b, bool audio, uint8_t route,
                              uint8_t volHp, uint8_t volSp) {
    Ds4BuildOutputUsb(out, smallMotor, largeMotor, r, g, b, 0, 0);
    if (!audio) return 32;
    bool hp = route == kDs4UsbRouteJack || route == kDs4UsbRouteMonoJack || route == kDs4UsbRouteBoth;
    bool sp = route == kDs4UsbRouteSpeaker || route == kDs4UsbRouteBoth;
    uint8_t flags = 0x07; // вибрация, свет, вспышка
    if (hp) {
        flags |= (uint8_t)(kDs4VolFlagHeadphoneL | kDs4VolFlagHeadphoneR);
        out[19] = volHp > kDs4VolumeMax ? kDs4VolumeMax : volHp;
        out[20] = out[19];
    }
    if (sp) {
        flags |= kDs4VolFlagSpeaker;
        out[22] = volSp > kDs4VolumeMax ? kDs4VolumeMax : volSp;
        out[23] = kDs4AudioLatch; // 0x85: маршрут на динамик защёлкивается, иначе вибрация его сбрасывает
    }
    out[1] = flags;
    return 32;
}

size_t Ds4BuildUsbRoute(uint8_t* out, uint8_t route) {
    memset(out, 0, 3);
    out[0] = 0xE0; // report ID «Set Audio Output»
    out[1] = 0x00;
    out[2] = route;
    return 3;
}

const wchar_t* ButtonName(uint32_t bit) {
    switch (bit) {
        case B_SQUARE: return U16("Квадрат");
        case B_CROSS: return U16("Крест");
        case B_CIRCLE: return U16("Круг");
        case B_TRIANGLE: return U16("Треугольник");
        case B_L1: return L"L1";
        case B_R1: return L"R1";
        case B_L2: return L"L2";
        case B_R2: return L"R2";
        case B_SHARE: return U16("Share");
        case B_OPTIONS: return U16("Options");
        case B_L3: return L"L3";
        case B_R3: return L"R3";
        case B_PS: return L"PS";
        case B_TOUCH: return U16("Тачпад");
        case B_DPAD_UP: return U16("Вверх");
        case B_DPAD_RIGHT: return U16("Вправо");
        case B_DPAD_DOWN: return U16("Вниз");
        case B_DPAD_LEFT: return U16("Влево");
    }
    return L"";
}
