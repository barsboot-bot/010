#include "mouse.h"
#include "mapping.h"
#include "input.h"

// ---------------------------------------------------------------------------
// Тачпад как мышь (по мотивам DS4Windows MouseCursor / MouseWheel).

void TouchMouse::Reset() {
    if (leftHeld_) input::MouseButton(L"LR");
    if (rmbHeld_) input::MouseButton(L"RR");
    leftHeld_ = rmbHeld_ = false;
    touchDown_ = false;
    had_[0] = had_[1] = false;
    remX_ = remY_ = 0;
    scrollRemV_ = scrollRemH_ = 0;
}

// Плавная «антидрожь»: маленькие сдвиги ослабляются нелинейно (DS4Windows, exp 1.408).
static double Jitter(double motion, double norm, int sign, double threshold) {
    if (sign == 0) return 0;
    double absM = std::fabs(motion);
    if (absM <= norm * threshold) return sign * std::pow(absM / threshold, 1.408) * threshold;
    return motion;
}

void TouchMouse::Update(const PadState& st, const Settings& s) {
    bool t0 = st.touchActive[0], t1 = st.touchActive[1];
    int fingers = (t0 ? 1 : 0) + (t1 ? 1 : 0);

    if (!s.touchMouse) {
        if (leftHeld_) { input::MouseButton(L"LR"); leftHeld_ = false; }
        if (rmbHeld_) { input::MouseButton(L"RR"); rmbHeld_ = false; }
        had_[0] = had_[1] = false;
        touchDown_ = false;
        return;
    }

    // Клик тачпада (нажатие) = левая кнопка, пока держим; с двумя пальцами — правая.
    bool clickDown = st.touchButton && fingers > 0;
    if (clickDown && !touchDown_) {
        if (fingers >= 2) {
            rmbHeld_ = true;
            input::MouseButton(L"RR");
        } else {
            leftHeld_ = true;
            input::MouseButton(L"LL");
        }
    } else if (!clickDown && touchDown_) {
        if (leftHeld_) { input::MouseButton(L"LR"); leftHeld_ = false; }
        if (rmbHeld_) { input::MouseButton(L"RR"); rmbHeld_ = false; }
    }
    touchDown_ = clickDown;

    // Сдвиги пальцев, которые уже были на тачпаде в прошлом отчёте (тот же TouchID).
    double dx = 0, dy = 0;
    int same = 0;
    for (int i = 0; i < 2; ++i) {
        bool nowActive = i == 0 ? t0 : t1;
        if (!nowActive) {
            had_[i] = false;
            continue;
        }
        int curX = st.touchX[i], curY = st.touchY[i];
        if (had_[i] && id_[i] == st.touchId[i]) {
            dx += curX - x_[i];
            dy += curY - y_[i];
            ++same;
        }
        x_[i] = curX;
        y_[i] = curY;
        id_[i] = st.touchId[i];
        had_[i] = true;
    }
    if (fingers == 0) {
        remX_ = remY_ = 0;
        scrollRemV_ = scrollRemH_ = 0;
        return;
    }
    if (same == 0) return;

    if (fingers == 2) {
        // Два пальца — прокрутка: коэффициент зависит от чувствительности и расстояния между пальцами.
        if (same == 2) {
            double base = s.scrollSensitivity / 100.0;
            double dist = std::hypot((double)(st.touchX[1] - st.touchX[0]), (double)(st.touchY[1] - st.touchY[0]));
            double coeff = base * (dist / 960.0);
            double avgDx = dx / 2.0, avgDy = dy / 2.0;
            // Контент следует за пальцами: движение вверх — прокрутка вверх (положительное колесо).
            double xM = coeff * avgDx;
            double yM = coeff * (-avgDy);
            if ((xM > 0 && scrollRemH_ > 0) || (xM < 0 && scrollRemH_ < 0)) xM += scrollRemH_;
            int xa = (int)xM;
            scrollRemH_ = xM - xa;
            if ((yM > 0 && scrollRemV_ > 0) || (yM < 0 && scrollRemV_ < 0)) yM += scrollRemV_;
            int ya = (int)yM;
            scrollRemV_ = yM - ya;
            if (ya) input::Wheel(ya * 120);
            if (xa) input::HWheel(xa * 120);
        }
        return;
    }

    // Один палец — курсор.
    double coeff = s.touchSensitivity * 0.01; // чувствительность 100 % = 1.0
    double angle = std::atan2(-dy, dx);
    double normX = std::fabs(std::cos(angle)), normY = std::fabs(std::sin(angle));
    int signX = dx > 0 ? 1 : (dx < 0 ? -1 : 0);
    int signY = dy > 0 ? 1 : (dy < 0 ? -1 : 0);
    double xM = dx != 0 ? coeff * dx + (normX * 0.015 * signX) : 0.0;
    double yM = dy != 0 ? coeff * dy + (normY * 0.015 * signY) : 0.0;
    xM = Jitter(xM, normX, signX, 0.15);
    yM = Jitter(yM, normY, signY, 0.15);
    // Накапливаем дробные остатки только в ту же сторону.
    if ((xM > 0 && remX_ > 0) || (xM < 0 && remX_ < 0)) xM += remX_;
    else if (xM == 0) remX_ = 0;
    if ((yM > 0 && remY_ > 0) || (yM < 0 && remY_ < 0)) yM += remY_;
    else if (yM == 0) remY_ = 0;
    int ax = (int)xM, ay = (int)yM;
    remX_ = xM - ax;
    remY_ = yM - ay;
    if (s.touchInvertX) ax = -ax;
    if (s.touchInvertY) ay = -ay;
    if (ax || ay) input::MouseMove(ax, ay);
}

// ---------------------------------------------------------------------------
// Гироскоп как мышь (по DS4Windows MouseCursor.sixaxisMoved).

void GyroMouse::Update(const PadState& st, const Settings& s, double dtMs) {
    if (!s.gyroMouse || !st.haveMotion) return;
    double deltaX = s.gyroHorizontal ? (double)st.gyroRollFull : (double)st.gyroYawFull;
    double deltaY = -(double)st.gyroPitchFull;

    // Базовый шаг — 5 мс (как в DS4Windows: tempDouble = elapsed * 200).
    double timeScale = dtMs * 200.0 * 0.005;
    double coefficient = (s.gyroSensitivity * 0.01) * 0.012;
    double offset = 0.2;

    double angle = std::atan2(-deltaY, deltaX);
    double normX = std::fabs(std::cos(angle)), normY = std::fabs(std::sin(angle));
    int signX = deltaX > 0 ? 1 : (deltaX < 0 ? -1 : 0);
    int signY = deltaY > 0 ? 1 : (deltaY < 0 ? -1 : 0);

    // Мёртвая зона в °/с переводится в «полные» единицы (16 ед. на °/с, как gyroYawFull).
    double dzFull = (double)s.gyroDeadzone * 16.0;
    double deadX = std::fabs(normX * dzFull), deadY = std::fabs(normY * dzFull);
    if (std::fabs(deltaX) > deadX) deltaX -= signX * deadX; else { deltaX = 0; signX = 0; }
    if (std::fabs(deltaY) > deadY) deltaY -= signY * deadY; else { deltaY = 0; signY = 0; }

    double xMotion = signX != 0 ? coefficient * (deltaX * timeScale) + (normX * (offset * signX)) : 0.0;
    double yMotion = signY != 0 ? coefficient * (deltaY * timeScale) + (normY * (offset * signY)) : 0.0;

    const double threshold = 0.26;
    if (signX != 0) {
        double absX = std::fabs(xMotion);
        if (absX <= normX * threshold) xMotion = signX * std::pow(absX / threshold, 1.408) * threshold;
    }
    if (signY != 0) {
        double absY = std::fabs(yMotion);
        if (absY <= normY * threshold) yMotion = signY * std::pow(absY / threshold, 1.408) * threshold;
    }

    if (xMotion != 0.0) xMotion += remH_; else remH_ = 0.0;
    if (yMotion != 0.0) yMotion += remV_; else remV_ = 0.0;
    remH_ = remV_ = 0.0;

    if (s.gyroSmooth) {
        if (!smInit_) { smX_ = xMotion; smY_ = yMotion; smInit_ = true; }
        smX_ = smX_ * 0.5 + xMotion * 0.5;
        smY_ = smY_ * 0.5 + yMotion * 0.5;
        xMotion = smX_;
        yMotion = smY_;
    }

    // Отрезаем дробную часть до сотых (remainderCutoff в DS4Windows), сохраняя остаток.
    auto cut = [](double v) { double s100 = v * 100.0; return (s100 - (int)s100) / 100.0; };
    xMotion -= cut(xMotion);
    yMotion -= cut(yMotion);

    int ax = (int)xMotion, ay = (int)yMotion;
    remH_ = xMotion - ax;
    remV_ = yMotion - ay;
    if (s.gyroInvertX) ax = -ax;
    if (s.gyroInvertY) ay = -ay;
    if (ax || ay) input::MouseMove(ax, ay);
}

// ---------------------------------------------------------------------------
// Правый стик как мышь.

void StickMouse::Update(const PadState& st, const Settings& s, double dtMs) {
    if (!s.stickMouse) return;
    double dx = (double)st.rx - 128.0, dy = (double)st.ry - 128.0;
    double mag = std::hypot(dx, dy);
    double dead = s.mouseDeadzone * 1.28; // % -> отсчёты (128 ед. = 100 %)
    if (mag <= dead) return;              // остаток сохраняем
    double t = std::min(1.0, (mag - dead) / (128.0 - dead));
    double speed = t * (0.3 + 0.7 * t); // плавное ускорение
    double gain = (s.mouseSensitivity / 100.0) * 1600.0; // пикселей в секунду при полном отклонении
    double dt = dtMs > 0 ? dtMs / 1000.0 : 0.008;
    double xM = (dx / mag) * speed * gain * dt + accX_;
    double yM = (dy / mag) * speed * gain * dt + accY_;
    int ax = (int)xM, ay = (int)yM;
    accX_ = xM - ax;
    accY_ = yM - ay;
    if (s.mouseInvertY) ay = -ay;
    if (ax || ay) input::MouseMove(ax, ay);
}
