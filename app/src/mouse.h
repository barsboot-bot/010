// Мышь и клавиатура из тачпада, гироскопа и правого стика (по образцу DS4Windows).
#pragma once
#include "common.h"
#include "config.h"
#include "ds4.h"

// Тачпад как мышь: один палец — курсор, два — прокрутка, нажатие тачпада — клик (ЛКМ).
class TouchMouse {
public:
    // Обновить состояние. st — текущее состояние, settings — настройки. Возвращает true, если был клик или движение.
    void Update(const PadState& st, const Settings& s);
    // Сбросить накопленные остатки и отпустить зажатые кнопки.
    void Reset();

private:
    bool had_[2] = {false, false};
    uint8_t id_[2] = {0, 0};
    double x_[2] = {0, 0}, y_[2] = {0, 0};
    double remX_ = 0, remY_ = 0;
    double scrollRemV_ = 0, scrollRemH_ = 0;
    bool touchDown_ = false;   // тачпад нажат (клик) — удерживаем кнопку мыши
    bool leftHeld_ = false;
    bool rmbHeld_ = false;
};

// Гироскоп как мышь (правый «прицел»).
class GyroMouse {
public:
    void Update(const PadState& st, const Settings& s, double dtMs);
    void Reset() { remH_ = remV_ = 0; smX_ = smY_ = 0; smInit_ = false; }

private:
    double remH_ = 0, remV_ = 0;
    double smX_ = 0, smY_ = 0;
    bool smInit_ = false;
};

// Правый стик как мышь.
class StickMouse {
public:
    void Update(const PadState& st, const Settings& s, double dtMs);

private:
    double accX_ = 0, accY_ = 0; // неотправленные дробные остатки
};
