#include "ui.h"
#include "audio.h"
#include "mapping.h"
#include "hidhide.h"
#include <cwchar>

const wchar_t* const kUiWindowClass = L"DS4HubMainWindow";

// ---------------------------------------------------------------------------
// Идентификаторы контролов.

enum {
    IDC_TAB = 1000,
    IDC_PAD_COMBO,
    IDC_STATUS,
    // Настройки: эмуляция
    IDC_CHK_EMULATE,
    IDC_CHK_RUMBLE,
    IDC_CHK_HIDE,
    IDC_SLD_DEADZONE,
    IDC_SLD_ANTIDEAD,
    IDC_SLD_MAXZONE,
    // Подсветка
    IDC_CMB_LIGHT,
    IDC_BTN_COLOR,
    IDC_SWATCH,
    IDC_SLD_BRIGHT,
    // Тачпад
    IDC_CHK_TOUCH,
    IDC_CHK_TINVX,
    IDC_CHK_TINVY,
    IDC_SLD_TSENS,
    IDC_SLD_SCROLL,
    // Гироскоп
    IDC_CHK_GYRO,
    IDC_CHK_GYRO_H,
    IDC_CHK_GYRO_SMOOTH,
    IDC_CHK_GINVX,
    IDC_CHK_GINVY,
    IDC_SLD_GSENS,
    IDC_SLD_GDZ,
    // Стик-мышь
    IDC_CHK_STICK,
    IDC_CHK_MINVY,
    IDC_SLD_MSENS,
    IDC_SLD_MDZ,
    // Прочее
    IDC_CHK_STARTMIN,
    IDC_CHK_LIGHTOFF,
    // Звук
    IDC_CHK_AUDIO,
    IDC_CMB_ROUTE,
    IDC_CMB_PROCESS,
    IDC_SLD_HPVOL,
    IDC_SLD_SPVOL,
    // Меню трея
    ID_TRAY_OPEN = 400,
    ID_TRAY_EMULATE,
    ID_TRAY_AUTOSTART,
    ID_TRAY_EXIT,
};

static const wchar_t* const kRunKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const wchar_t* const kRunValue = L"DS4Hub";

// ---------------------------------------------------------------------------
// Глобальное состояние UI.

static HINSTANCE g_inst = nullptr;
static HWND g_hwnd = nullptr;
static HINSTANCE g_prevInst = nullptr;
static PadManager* g_mgr = nullptr;
static Settings g_set;
static std::vector<PadSnapshot> g_snaps;
static int g_selPad = 0;
static int g_tab = 0;
static bool g_exiting = false;
static bool g_trayAdded = false;
static HFONT g_font = nullptr;
static HFONT g_fontBold = nullptr;
static HBRUSH g_swatchBrush = nullptr;
static UINT g_taskbarCreatedMsg = 0;
static HICON g_iconBig = nullptr, g_iconSmall = nullptr;
static std::vector<int> g_padComboIds; // соответствие индекс комбо -> индекс в g_snaps

struct SliderInfo {
    int id;
    int Settings::*field;
    int lo, hi;
    const wchar_t* label;
    const wchar_t* unit;
};
static const SliderInfo kSliders[] = {
    {IDC_SLD_DEADZONE, &Settings::deadzone, 0, 100, U16("Мёртвая зона стиков"), L"%" },
    {IDC_SLD_ANTIDEAD, &Settings::antiDeadzone, 0, 100, U16("Анти-мёртвая зона"), L"%"},
    {IDC_SLD_MAXZONE, &Settings::maxZone, 50, 100, U16("Максимальный ход стика"), L"%"},
    {IDC_SLD_BRIGHT, &Settings::brightness, 0, 100, U16("Яркость подсветки"), L"%"},
    {IDC_SLD_TSENS, &Settings::touchSensitivity, 10, 300, U16("Чувствительность тачпада"), L"%"},
    {IDC_SLD_SCROLL, &Settings::scrollSensitivity, 10, 300, U16("Чувствительность прокрутки"), L"%"},
    {IDC_SLD_GSENS, &Settings::gyroSensitivity, 10, 1000, U16("Чувствительность гироскопа"), L"%"},
    {IDC_SLD_GDZ, &Settings::gyroDeadzone, 0, 100, U16("Мёртвая зона гироскопа"), U16("°/с")},
    {IDC_SLD_MSENS, &Settings::mouseSensitivity, 10, 500, U16("Чувствительность стика-мыши"), L"%"},
    {IDC_SLD_MDZ, &Settings::mouseDeadzone, 0, 90, U16("Мёртвая зона стика-мыши"), L"%" },
    {IDC_SLD_HPVOL, &Settings::audioHeadphoneVolume, 0, 100, U16("Громкость гарнитуры"), L"%"},
    {IDC_SLD_SPVOL, &Settings::audioSpeakerVolume, 0, 100, U16("Громкость динамика геймпада"), L"%"},
};
static const size_t kSliderCount = sizeof(kSliders) / sizeof(kSliders[0]);

struct CheckInfo {
    int id;
    bool Settings::*field;
    const wchar_t* label;
};
static const CheckInfo kChecks[] = {
    {IDC_CHK_EMULATE, &Settings::emulate, U16("Виртуальный геймпад Xbox 360 (ViGEmBus)")},
    {IDC_CHK_RUMBLE, &Settings::rumble, U16("Передавать вибрацию")},
    {IDC_CHK_HIDE, &Settings::hideController, U16("Скрывать геймпад от игр (HidHide)")},
    {IDC_CHK_TOUCH, &Settings::touchMouse, U16("Тачпад как мышь")},
    {IDC_CHK_TINVX, &Settings::touchInvertX, U16("Инверсия X")},
    {IDC_CHK_TINVY, &Settings::touchInvertY, U16("Инверсия Y")},
    {IDC_CHK_GYRO, &Settings::gyroMouse, U16("Гироскоп как мышь")},
    {IDC_CHK_GYRO_H, &Settings::gyroHorizontal, U16("Горизонтально (румбинг)")},
    {IDC_CHK_GYRO_SMOOTH, &Settings::gyroSmooth, U16("Сглаживание")},
    {IDC_CHK_GINVX, &Settings::gyroInvertX, U16("Инверсия X")},
    {IDC_CHK_GINVY, &Settings::gyroInvertY, U16("Инверсия Y")},
    {IDC_CHK_STICK, &Settings::stickMouse, U16("Правый стик как мышь")},
    {IDC_CHK_MINVY, &Settings::mouseInvertY, U16("Инверсия Y")},
    {IDC_CHK_STARTMIN, &Settings::startMinimized, U16("Запускать свёрнутым в трей")},
    {IDC_CHK_LIGHTOFF, &Settings::lightOffWhenNotEmulating, U16("Гасить подсветку без эмуляции")},
    {IDC_CHK_AUDIO, &Settings::audioStream, U16("Передавать системный звук на геймпад")},
};
static const size_t kCheckCount = sizeof(kChecks) / sizeof(kChecks[0]);

static std::vector<HWND> g_tab0Controls, g_tab1Controls, g_tab2Controls;

static HWND Ctl(int id) { return GetDlgItem(g_hwnd, id); }

// ---------------------------------------------------------------------------
// Вспомогательные функции.

static bool RunAtStartup() {
    return RegGetValueW(HKEY_CURRENT_USER, kRunKey, kRunValue, RRF_RT_REG_SZ, nullptr, nullptr, nullptr) == ERROR_SUCCESS;
}
static void SetRunAtStartup(bool on) {
    if (on) {
        std::wstring cmd = L"\"" + ExePath() + L"\" /tray";
        RegSetKeyValueW(HKEY_CURRENT_USER, kRunKey, kRunValue, REG_SZ, cmd.c_str(), (DWORD)((cmd.size() + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteKeyValueW(HKEY_CURRENT_USER, kRunKey, kRunValue);
    }
}

static void UpdateSwatch() {
    if (g_swatchBrush) DeleteObject(g_swatchBrush);
    g_swatchBrush = CreateSolidBrush(RGB(g_set.lightR, g_set.lightG, g_set.lightB));
    HWND sw = Ctl(IDC_SWATCH);
    if (sw) InvalidateRect(sw, nullptr, TRUE);
}

static void UpdateSliderLabel(const SliderInfo& si) {
    HWND lab = Ctl(si.id + 10000); // метка имеет id = id слайдера + 10000
    if (!lab) return;
    std::wstring t = std::wstring(si.label) + L": " + Format(L"%d %s", g_set.*(si.field), si.unit);
    SetWindowTextW(lab, t.c_str());
}

static const wchar_t* const kProcAllText = U16("(весь системный звук)");

// Список процессов для комбобокса «только процесс»: первый пункт — весь звук.
static void FillProcessCombo() {
    HWND cb = Ctl(IDC_CMB_PROCESS);
    if (!cb) return;
    SendMessageW(cb, CB_RESETCONTENT, 0, 0);
    SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)kProcAllText);
    std::vector<std::wstring> names;
    EnumProcessNames(names);
    for (const auto& n : names) SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)n.c_str());
}

// Текст комбобокса → имя процесса («весь звук» → пусто; «cs2» → «cs2.exe»).
static std::wstring ProcessComboValue() {
    wchar_t buf[128] = L"";
    GetWindowTextW(Ctl(IDC_CMB_PROCESS), buf, 127);
    std::wstring v = buf;
    while (!v.empty() && (v.front() == L' ' || v.front() == L'\t')) v.erase(v.begin());
    while (!v.empty() && (v.back() == L' ' || v.back() == L'\t')) v.pop_back();
    if (v == kProcAllText) v.clear();
    if (!v.empty()) {
        std::wstring low = v;
        for (auto& c : low)
            if (c >= L'A' && c <= L'Z') c = (wchar_t)(c + 32);
        if (low.size() < 4 || low.compare(low.size() - 4, 4, L".exe") != 0) v += L".exe";
    }
    return v;
}

static void LoadControlsFromSettings() {
    for (const auto& c : kChecks) SendDlgItemMessageW(g_hwnd, c.id, BM_SETCHECK, (g_set.*(c.field)) ? BST_CHECKED : BST_UNCHECKED, 0);
    for (const auto& si : kSliders) {
        SendDlgItemMessageW(g_hwnd, si.id, TBM_SETRANGE, TRUE, MAKELONG(si.lo, si.hi));
        SendDlgItemMessageW(g_hwnd, si.id, TBM_SETPOS, TRUE, g_set.*(si.field));
        UpdateSliderLabel(si);
    }
    int lightIdx = ClampI(g_set.lightMode, 0, kLightCount - 1);
    SendDlgItemMessageW(g_hwnd, IDC_CMB_LIGHT, CB_SETCURSEL, lightIdx, 0);
    SendDlgItemMessageW(g_hwnd, IDC_CMB_ROUTE, CB_SETCURSEL, ClampI(g_set.audioRoute, kAudioRouteJack, kAudioRouteSpeaker), 0);
    if (g_set.audioProcess.empty())
        SendDlgItemMessageW(g_hwnd, IDC_CMB_PROCESS, CB_SETCURSEL, 0, 0);
    else
        SetWindowTextW(Ctl(IDC_CMB_PROCESS), g_set.audioProcess.c_str());
    UpdateSwatch();
}

static void ApplySettingsChange() {
    SetCaptureProcess(g_set.audioProcess);  // поток захвата подхватит цель сам (≤2 с)
    g_mgr->SetSettings(g_set);
    InvalidateRect(g_hwnd, nullptr, FALSE);
}

static void ShowTab(int tab) {
    g_tab = tab;
    for (HWND h : g_tab0Controls) ShowWindow(h, tab == 0 ? SW_SHOW : SW_HIDE);
    for (HWND h : g_tab1Controls) ShowWindow(h, tab == 1 ? SW_SHOW : SW_HIDE);
    for (HWND h : g_tab2Controls) ShowWindow(h, tab == 2 ? SW_SHOW : SW_HIDE);
    InvalidateRect(g_hwnd, nullptr, TRUE);
}

// ---------------------------------------------------------------------------
// Отрисовка схемы геймпада (GDI).

static void FillRound(HDC dc, int x, int y, int w, int h, int r, COLORREF fill, COLORREF border, int bw = 1) {
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, bw, border);
    HGDIOBJ ob = SelectObject(dc, br), op = SelectObject(dc, pen);
    RoundRect(dc, x, y, x + w, y + h, r, r);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(br);
    DeleteObject(pen);
}

static void FillCircle(HDC dc, int cx, int cy, int r, COLORREF fill, COLORREF border, int bw = 1) {
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, bw, border);
    HGDIOBJ ob = SelectObject(dc, br), op = SelectObject(dc, pen);
    Ellipse(dc, cx - r, cy - r, cx + r, cy + r);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(br);
    DeleteObject(pen);
}

static std::wstring ShortName(const PadInfo& info) {
    if (info.dongle) return U16("DualShock 4 (USB)");
    return info.bluetooth ? U16("DualShock 4 (Bluetooth)") : U16("DualShock 4 (USB)");
}

static void DrawPadScheme(HDC dc, const RECT& area, const PadSnapshot* sn) {
    int W = area.right - area.left, H = area.bottom - area.top;
    // Фон панели предпросмотра.
    FillRound(dc, area.left, area.top, W, H, 14, RGB(0x14, 0x1F, 0x3D), RGB(0x35, 0x55, 0x9A));
    SetBkMode(dc, TRANSPARENT);
    if (!sn) {
        HGDIOBJ of = SelectObject(dc, g_fontBold);
        SetTextColor(dc, RGB(0x9F, 0xB8, 0xE8));
        RECT r = area;
        DrawTextW(dc, U16("Геймпад DualShock 4 не подключён\nПодключите его по USB или Bluetooth"), -1, &r,
                  DT_CENTER | DT_VCENTER | DT_WORDBREAK);
        SelectObject(dc, of);
        return;
    }
    const PadState& s = sn->state;
    bool on = sn->connected;

    // Заголовок: имя и адрес.
    HGDIOBJ of = SelectObject(dc, g_fontBold);
    SetTextColor(dc, RGB(0xEA, 0xF1, 0xFF));
    std::wstring title = ShortName(sn->info);
    if (!sn->info.serial.empty() && sn->info.serial != L"unknown") title += L"  \u00B7  " + sn->info.serial;
    RECT tr = {area.left + 16, area.top + 10, area.right - 16, area.top + 34};
    DrawTextW(dc, title.c_str(), -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    std::wstring info;
    if (sn->battery >= 0) info = Format(U16("Заряд: %d%%%s"), sn->battery, sn->charging ? U16(" (заряжается)") : L"");
    else info = U16("Заряд: —");
    if (sn->emulating) {
        if (sn->xinputSlot >= 0) info += Format(U16("   \u00B7   XInput №%d"), sn->xinputSlot + 1);
        else info += U16("   \u00B7   Xbox 360");
    } else if (!sn->connected) {
        info += U16("   \u00B7   нет данных");
    } else if (sn->targetFailed) {
        info += U16("   \u00B7   виртуальный геймпад не создан");
    }
    if (sn->hidden) info += U16("   \u00B7   скрыт (HidHide)");
    SelectObject(dc, g_font);
    SetTextColor(dc, RGB(0x9F, 0xB8, 0xE8));
    RECT ir = {area.left + 16, area.top + 34, area.right - 16, area.top + 56};
    DrawTextW(dc, info.c_str(), -1, &ir, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    // Схема геймпада.
    int bw = std::min(W - 80, 500);
    int bh = (int)(bw * 0.48);
    int top = area.top + 62;
    int bot = area.bottom - 34;
    int bx = area.left + (W - bw) / 2;
    int by = top + std::max(24, (bot - top - (int)(bh * 1.25)) / 2);
    COLORREF body = on ? RGB(0x22, 0x35, 0x66) : RGB(0x1C, 0x27, 0x45);
    COLORREF edge = on ? RGB(0x6F, 0x9C, 0xFF) : RGB(0x3A, 0x4A, 0x78);
    COLORREF lit = RGB(0x53, 0xB6, 0xFF), dim = RGB(0x2C, 0x42, 0x7C), ink = RGB(0xEA, 0xF1, 0xFF);
    // Ручки по бокам.
    FillRound(dc, bx - bw / 16, by + bh / 4, bw / 6, bh / 2 + bh / 8, bw / 12, body, edge, 2);
    FillRound(dc, bx + bw - bw / 6 + bw / 16, by + bh / 4, bw / 6, bh / 2 + bh / 8, bw / 12, body, edge, 2);
    FillRound(dc, bx, by, bw, bh, bh / 4, body, edge, 2);

    int cx = bx + bw / 2;
    // Тачпад.
    int tw = (int)(bw * 0.36), th = (int)(bh * 0.40);
    int tx = cx - tw / 2, ty = by + (int)(bh * 0.07);
    FillRound(dc, tx, ty, tw, th, 8, RGB(0x15, 0x22, 0x47), on ? lit : edge, 2);
    if (on) {
        for (int i = 0; i < 2; ++i) {
            if (!s.touchActive[i]) continue;
            int fx = tx + (int)((double)s.touchX[i] / 1920.0 * tw);
            int fy = ty + (int)((double)s.touchY[i] / 942.0 * th);
            fx = ClampI(fx, tx + 7, tx + tw - 7);
            fy = ClampI(fy, ty + 7, ty + th - 7);
            FillCircle(dc, fx, fy, 7, lit, ink, 1);
        }
        if (s.touchButton) FillRound(dc, tx + 4, ty + th - 7, tw - 8, 5, 2, lit, lit);
    }
    // Share / Options.
    int soY = by + (int)(bh * 0.36);
    FillRound(dc, tx - 30, soY - 6, 22, 12, 5, (on && (s.buttons & B_SHARE)) ? lit : dim, edge, 1);
    FillRound(dc, tx + tw + 8, soY - 6, 22, 12, 5, (on && (s.buttons & B_OPTIONS)) ? lit : dim, edge, 1);

    // Стики.
    int stickR = std::max(12, (int)(bh * 0.16));
    int stickY = by + (int)(bh * 0.62);
    int lsX = bx + (int)(bw * 0.21), rsX = bx + (int)(bw * 0.79);
    struct StickDesc { int cx, cy; int x, y; bool l3; } sticks[2] = {
        {lsX, stickY, (int)s.lx, (int)s.ly, on && (s.buttons & B_L3)},
        {rsX, stickY, (int)s.rx, (int)s.ry, on && (s.buttons & B_R3)},
    };
    for (const auto& st : sticks) {
        FillCircle(dc, st.cx, st.cy, stickR, RGB(0x12, 0x1C, 0x38), st.l3 ? lit : edge, 2);
        int kx = st.cx + (int)(((double)st.x - 128.0) / 128.0 * (stickR - 7));
        int ky = st.cy + (int)(((double)st.y - 128.0) / 128.0 * (stickR - 7));
        FillCircle(dc, kx, ky, std::max(4, stickR / 2), st.l3 ? lit : RGB(0x2F, 0x48, 0x88), RGB(0x9F, 0xB8, 0xE8), 1);
    }

    // D-pad.
    int dpX = bx + (int)(bw * 0.41), dpY = by + (int)(bh * 0.22), dpS = std::max(4, (int)(bh * 0.05));
    bool up = on && (s.buttons & B_DPAD_UP), dn = on && (s.buttons & B_DPAD_DOWN);
    bool lf = on && (s.buttons & B_DPAD_LEFT), rt = on && (s.buttons & B_DPAD_RIGHT);
    FillRound(dc, dpX - dpS, dpY - dpS * 3, dpS * 2, dpS * 2, 3, up ? lit : dim, edge, 1);
    FillRound(dc, dpX - dpS, dpY + dpS, dpS * 2, dpS * 2, 3, dn ? lit : dim, edge, 1);
    FillRound(dc, dpX - dpS * 3, dpY - dpS, dpS * 2, dpS * 2, 3, lf ? lit : dim, edge, 1);
    FillRound(dc, dpX + dpS, dpY - dpS, dpS * 2, dpS * 2, 3, rt ? lit : dim, edge, 1);

    // Кнопки-символы.
    int fx = bx + (int)(bw * 0.82), fy = by + (int)(bh * 0.34), fr = std::max(9, (int)(bh * 0.09)), gap = (int)(fr * 0.8);
    struct FaceDesc { int dx, dy; uint32_t bit; COLORREF col; const wchar_t* sym; } faces[4] = {
        {0, -gap, B_TRIANGLE, RGB(0x35, 0xD0, 0x7A), L"\u25B2"},
        {gap, 0, B_CIRCLE, RGB(0xFF, 0x5A, 0x66), L"\u25CB"},
        {0, gap, B_CROSS, RGB(0x4A, 0x9B, 0xFF), L"\u2715"},
        {-gap, 0, B_SQUARE, RGB(0xFF, 0x8F, 0xC7), L"\u25A0"},
    };
    for (const auto& f : faces) {
        bool pressed = on && (s.buttons & f.bit);
        FillCircle(dc, fx + f.dx, fy + f.dy, fr, pressed ? f.col : RGB(0x14, 0x1F, 0x3D), pressed ? ink : f.col, 2);
        SelectObject(dc, g_fontBold);
        SetTextColor(dc, pressed ? RGB(0x0B, 0x12, 0x2A) : f.col);
        RECT rr = {fx + f.dx - fr, fy + f.dy - fr, fx + f.dx + fr, fy + f.dy + fr};
        DrawTextW(dc, f.sym, -1, &rr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

    // PS.
    int psX = cx, psY = by + (int)(bh * 0.80);
    bool ps = on && (s.buttons & (B_PS | B_TOUCH));
    FillCircle(dc, psX, psY, std::max(5, (int)(bh * 0.055)), ps ? lit : dim, edge, 1);

    // L1/R1 с полосами L2/R2.
    int sw = (int)(bw * 0.15), sh = (int)(bh * 0.085);
    auto shoulder = [&](int x, int y, const wchar_t* name, bool pressed, int axis) {
        FillRound(dc, x, y, sw, sh, 7, pressed ? lit : dim, edge, 1);
        SelectObject(dc, g_font);
        SetTextColor(dc, pressed ? RGB(0x0B, 0x12, 0x2A) : RGB(0x9F, 0xB8, 0xE8));
        RECT rr = {x, y, x + sw, y + sh};
        DrawTextW(dc, name, -1, &rr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        int barW = (int)(sw * 0.86), barX = x + (sw - barW) / 2, barY = y + sh + 4;
        FillRound(dc, barX, barY, barW, 7, 3, RGB(0x12, 0x1C, 0x38), edge, 1);
        if (axis > 0) FillRound(dc, barX, barY, std::max(4, barW * axis / 255), 7, 3, lit, lit, 1);
    };
    shoulder(bx + (int)(bw * 0.02), by - sh - 20, L"L1", on && (s.buttons & B_L1), on ? (int)s.l2 : 0);
    shoulder(bx + bw - (int)(bw * 0.02) - sw, by - sh - 20, L"R1", on && (s.buttons & B_R1), on ? (int)s.r2 : 0);
    SelectObject(dc, of);

    // Нижняя строка: частота отчётов и датчики.
    std::wstring foot = Format(U16("Отчётов/с: %.0f"), sn->rateHz);
    if (s.haveMotion) {
        foot += Format(U16("   \u00B7   гироскоп: рыскание %.1f, тангаж %.1f, крен %.1f °/с"), (double)s.gyroYaw, (double)s.gyroPitch, (double)s.gyroRoll);
        foot += Format(U16("   \u00B7   ускорение: %.2f %.2f %.2f g"), (double)s.accelX, (double)s.accelY, (double)s.accelZ);
    }
    SelectObject(dc, g_font);
    SetTextColor(dc, RGB(0x7F, 0x98, 0xC8));
    RECT fr2 = {area.left + 16, area.bottom - 26, area.right - 16, area.bottom - 8};
    DrawTextW(dc, foot.c_str(), -1, &fr2, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
}

// ---------------------------------------------------------------------------
// Строка состояния (под предпросмотром).

static std::wstring BuildStatusText() {
    std::wstring t;
    t += Format(U16("ViGEmBus: %s\n"), g_mgr->VigEmReady() ? U16("подключён, виртуальные геймпады Xbox 360 готовы")
                                                          : U16("не найден (установите драйвер ViGEmBus)"));
    if (!g_mgr->HidHideInstalled())
        t += U16("HidHide: не установлен (физический геймпад не скрывается от игр)\n");
    else if (g_mgr->HidHideReady())
        t += U16("HidHide: подключён, приложение в белом списке\n");
    else
        t += U16("HidHide: установлен, но недоступен\n");

    if (g_snaps.empty()) {
        t += U16("\nГеймпады DualShock 4 не найдены. Подключите геймпад по USB или Bluetooth.\n");
        t += U16("Bluetooth: зажмите Share + PS ~5 секунд до двойного мигания подсветки.");
        return t;
    }
    int i = ClampI(g_selPad, 0, (int)g_snaps.size() - 1);
    const PadSnapshot& sn = g_snaps[i];
    t += Format(U16("\n%s\n"), sn.info.displayName.c_str());
    if (!sn.info.serial.empty()) t += Format(U16("Серийный номер / MAC: %s\n"), sn.info.serial.c_str());
    if (!sn.info.instanceId.empty()) t += Format(U16("Экземпляр: %s\n"), sn.info.instanceId.c_str());
    if (!sn.connected) {
        t += U16("Ожидание данных от геймпада…\n");
    } else {
        if (sn.emulating) {
            if (sn.xinputSlot >= 0) t += Format(U16("Эмуляция: Xbox 360, слот XInput %d\n"), sn.xinputSlot + 1);
            else t += U16("Эмуляция: Xbox 360\n");
        } else if (sn.targetFailed) {
            t += U16("Эмуляция: не удалось создать виртуальный геймпад\n");
        } else {
            t += U16("Эмуляция: выключена\n");
        }
    }
    if (sn.state.touchButton) t += U16("Нажатие тачпада\n");
    if (g_set.audioStream) {
        AudioLink link = AudioLinkOf(sn.info);
        if (link == AudioLink::Bluetooth)
            t += Format(U16("Звук: BT-поток → %s\n"),
                        g_set.audioRoute == kAudioRouteSpeaker ? U16("динамик геймпада") : U16("гнездо наушников"));
        else if (link == AudioLink::UsbAudio)
            t += U16("Звук: USB — маршрут E0, воспроизведение на геймпаде\n");
        else
            t += U16("Звук: это устройство не поддерживает передачу звука (USB v1)\n");
    }
    return t;
}

// ---------------------------------------------------------------------------
// Список геймпадов в комбобоксе.

static void RefreshPadList() {
    HWND cb = Ctl(IDC_PAD_COMBO);
    if (!cb) return;
    std::vector<std::wstring> names;
    for (const auto& sn : g_snaps) {
        std::wstring n = sn.info.displayName;
        if (!sn.info.serial.empty() && sn.info.serial != L"unknown") n += L" \u00B7 " + sn.info.serial;
        if (sn.battery >= 0) n += Format(U16(" \u00B7 %d%%"), sn.battery);
        names.push_back(n);
    }
    int count = (int)SendMessageW(cb, CB_GETCOUNT, 0, 0);
    bool same = count == (int)names.size();
    for (int i = 0; same && i < count; ++i) {
        wchar_t cur[256] = L"";
        SendMessageW(cb, CB_GETLBTEXT, (WPARAM)i, (LPARAM)cur);
        if (names[i] != cur) same = false;
    }
    if (!same) {
        SendMessageW(cb, CB_RESETCONTENT, 0, 0);
        for (const auto& n : names) SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)n.c_str());
    }
    if (g_snaps.empty()) g_selPad = 0;
    else g_selPad = ClampI(g_selPad, 0, (int)g_snaps.size() - 1);
    SendMessageW(cb, CB_SETCURSEL, g_snaps.empty() ? (WPARAM)-1 : (WPARAM)g_selPad, 0);
    EnableWindow(cb, !g_snaps.empty());
}

// ---------------------------------------------------------------------------
// Трей.

static void TrayAdd() {
    NOTIFYICONDATAW nid = {};
    nid.cbSize = sizeof(nid);
    nid.hWnd = g_hwnd;
    nid.uID = 1;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = WM_APP_TRAY;
    nid.hIcon = g_iconSmall;
    wcscpy_s(nid.szTip, U16("DS4 Hub — геймпады DualShock 4"));
    Shell_NotifyIconW(NIM_ADD, &nid);
    g_trayAdded = true;
}

static void TrayRemove() {
    if (!g_trayAdded) return;
    NOTIFYICONDATAW nid = {};
    nid.cbSize = sizeof(nid);
    nid.hWnd = g_hwnd;
    nid.uID = 1;
    Shell_NotifyIconW(NIM_DELETE, &nid);
    g_trayAdded = false;
}

static void TrayMenu() {
    POINT pt;
    GetCursorPos(&pt);
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, ID_TRAY_OPEN, U16("Открыть DS4 Hub"));
    AppendMenuW(m, MF_STRING | (g_mgr->GetSettings().emulate ? MF_CHECKED : 0), ID_TRAY_EMULATE, U16("Эмуляция Xbox 360"));
    AppendMenuW(m, MF_STRING | (RunAtStartup() ? MF_CHECKED : 0), ID_TRAY_AUTOSTART, U16("Запускать с Windows"));
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, ID_TRAY_EXIT, U16("Выход"));
    SetForegroundWindow(g_hwnd);
    TrackPopupMenu(m, TPM_RIGHTBUTTON, pt.x, pt.y, 0, g_hwnd, nullptr);
    DestroyMenu(m);
}

static void ShowMainWindow() {
    ShowWindow(g_hwnd, SW_SHOW);
    ShowWindow(g_hwnd, SW_RESTORE);
    SetForegroundWindow(g_hwnd);
}

// ---------------------------------------------------------------------------
// Создание контролов.

static HWND MakeCtl(const wchar_t* cls, const wchar_t* text, DWORD style, DWORD exStyle, int id, int x, int y, int w, int h, int tab) {
    HWND c = CreateWindowExW(exStyle, cls, text, WS_CHILD | style, x, y, w, h, g_hwnd, (HMENU)(INT_PTR)id, g_inst, nullptr);
    if (c) {
        SendMessageW(c, WM_SETFONT, (WPARAM)g_font, TRUE);
        if (tab == 0) g_tab0Controls.push_back(c);
        else if (tab == 1) g_tab1Controls.push_back(c);
        else if (tab == 2) g_tab2Controls.push_back(c);
    }
    return c;
}

static void AddGroup(int x, int y, int w, int h, const wchar_t* title, int tab = 1) {
    MakeCtl(L"BUTTON", title, BS_GROUPBOX, 0, 0, x, y, w, h, tab);
}

static void AddCheck(int id, int x, int y, int w, const wchar_t* text, int tab = 1) {
    MakeCtl(L"BUTTON", text, BS_AUTOCHECKBOX | WS_TABSTOP, 0, id, x, y, w, 22, tab);
}

static void AddSlider(const SliderInfo& si, int x, int y, int w, int tab = 1) {
    MakeCtl(L"STATIC", L"", SS_LEFT, 0, si.id + 10000, x, y, w, 18, tab);
    MakeCtl(L"msctls_trackbar32", L"", TBS_HORZ | TBS_NOTICKS | WS_TABSTOP, 0, si.id, x, y + 18, w, 26, tab);
}

static void CreateControls() {
    // Вкладки.
    HWND tabs = CreateWindowExW(0, WC_TABCONTROLW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | TCS_FIXEDWIDTH, 8, 8, 744, 588, g_hwnd,
                                (HMENU)IDC_TAB, g_inst, nullptr);
    SendMessageW(tabs, WM_SETFONT, (WPARAM)g_font, TRUE);
    TCITEMW ti = {};
    ti.mask = TCIF_TEXT;
    ti.pszText = (LPWSTR)U16("Геймпад");
    SendMessageW(tabs, TCM_INSERTITEMW, 0, (LPARAM)&ti);
    ti.pszText = (LPWSTR)U16("Настройки");
    SendMessageW(tabs, TCM_INSERTITEMW, 1, (LPARAM)&ti);
    ti.pszText = (LPWSTR)U16("Звук");
    SendMessageW(tabs, TCM_INSERTITEMW, 2, (LPARAM)&ti);
    // Фиксированная ширина вкладок, чтобы не растягивались на всю ширину.
    SendMessageW(tabs, TCM_SETITEMSIZE, 0, MAKELPARAM(130, 26));

    // --- Вкладка «Геймпад».
    MakeCtl(L"STATIC", U16("Геймпад:"), SS_LEFT, 0, 0, 22, 52, 70, 20, 0);
    HWND combo = MakeCtl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 0, IDC_PAD_COMBO, 96, 48, 420, 220, 0);
    (void)combo;
    MakeCtl(L"STATIC", L"", SS_LEFT, 0, IDC_STATUS, 22, 462, 716, 120, 0);

    // --- Вкладка «Настройки».
    AddGroup(22, 46, 350, 252, U16("Эмуляция Xbox 360"));
    AddCheck(IDC_CHK_EMULATE, 34, 68, 330, U16("Виртуальный геймпад Xbox 360"));
    AddCheck(IDC_CHK_RUMBLE, 34, 90, 330, U16("Передавать вибрацию"));
    AddCheck(IDC_CHK_HIDE, 34, 112, 330, U16("Скрывать геймпад от игр (HidHide)"));
    AddSlider(kSliders[0], 34, 138, 326);
    AddSlider(kSliders[1], 34, 186, 326);
    AddSlider(kSliders[2], 34, 234, 326);

    AddGroup(22, 306, 350, 146, U16("Подсветка"));
    MakeCtl(L"STATIC", U16("Режим:"), SS_LEFT, 0, 0, 34, 330, 70, 20, 1);
    HWND light = MakeCtl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 0, IDC_CMB_LIGHT, 108, 326, 200, 200, 1);
    const wchar_t* const lightNames[] = {U16("Выкл"), U16("Постоянный цвет"), U16("Пульсация"), U16("Радуга"), U16("Заряд батареи")};
    for (const wchar_t* n : lightNames) SendMessageW(light, CB_ADDSTRING, 0, (LPARAM)n);
    MakeCtl(L"BUTTON", U16("Цвет…"), BS_PUSHBUTTON | WS_TABSTOP, 0, IDC_BTN_COLOR, 34, 354, 90, 24, 1);
    MakeCtl(L"STATIC", L"", SS_SUNKEN, 0, IDC_SWATCH, 132, 354, 80, 24, 1);
    AddSlider(kSliders[3], 34, 384, 326);

    AddGroup(22, 460, 350, 112, U16("Прочее"));
    AddCheck(IDC_CHK_STARTMIN, 34, 482, 330, U16("Запускать свёрнутым в трей"));
    AddCheck(IDC_CHK_LIGHTOFF, 34, 506, 330, U16("Гасить подсветку без эмуляции"));
    MakeCtl(L"STATIC", U16("Настройки сохраняются автоматически."), SS_LEFT, 0, 0, 34, 536, 326, 24, 1);

    // Правая колонка.
    AddGroup(388, 46, 350, 170, U16("Тачпад"));
    AddCheck(IDC_CHK_TOUCH, 400, 68, 150, U16("Тачпад как мышь"));
    AddCheck(IDC_CHK_TINVX, 552, 68, 80, U16("Инв. X"));
    AddCheck(IDC_CHK_TINVY, 636, 68, 80, U16("Инв. Y"));
    AddSlider(kSliders[4], 400, 96, 326);
    AddSlider(kSliders[5], 400, 144, 326);

    AddGroup(388, 224, 350, 196, U16("Гироскоп"));
    AddCheck(IDC_CHK_GYRO, 400, 246, 140, U16("Гироскоп как мышь"));
    AddCheck(IDC_CHK_GYRO_H, 548, 246, 180, U16("Горизонтально"));
    AddCheck(IDC_CHK_GYRO_SMOOTH, 400, 268, 140, U16("Сглаживание"));
    AddCheck(IDC_CHK_GINVX, 552, 268, 80, U16("Инв. X"));
    AddCheck(IDC_CHK_GINVY, 636, 268, 80, U16("Инв. Y"));
    AddSlider(kSliders[6], 400, 294, 326);
    AddSlider(kSliders[7], 400, 342, 326);

    AddGroup(388, 428, 350, 152, U16("Правый стик — мышь"));
    AddCheck(IDC_CHK_STICK, 400, 450, 160, U16("Правый стик как мышь"));
    AddCheck(IDC_CHK_MINVY, 600, 450, 120, U16("Инверсия Y"));
    AddSlider(kSliders[8], 400, 478, 326);
    AddSlider(kSliders[9], 400, 526, 326);

    // --- Вкладка «Звук» ---
    AddGroup(22, 46, 350, 300, U16("Передача звука на геймпад"), 2);
    AddCheck(IDC_CHK_AUDIO, 34, 68, 330, U16("Включить звук на геймпаде"), 2);
    MakeCtl(L"STATIC", U16("Вывод:"), SS_LEFT, 0, 0, 34, 96, 70, 20, 2);
    HWND route = MakeCtl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 0, IDC_CMB_ROUTE, 108, 92, 230, 200, 2);
    SendMessageW(route, CB_ADDSTRING, 0, (LPARAM)U16("Гнездо наушников 3.5 мм"));
    SendMessageW(route, CB_ADDSTRING, 0, (LPARAM)U16("Динамик геймпада"));
    AddSlider(kSliders[10], 34, 126, 326, 2);
    AddSlider(kSliders[11], 34, 174, 326, 2);
    MakeCtl(L"STATIC", U16("Только процесс:"), SS_LEFT, 0, 0, 34, 206, 80, 20, 2);
    MakeCtl(L"COMBOBOX", L"", CBS_DROPDOWN | WS_VSCROLL | WS_TABSTOP, 0, IDC_CMB_PROCESS, 108, 202, 230, 220, 2);
    MakeCtl(L"STATIC",
            U16("На геймпад пойдёт звук только этого процесса (и его дочерних),\n"
                "остальные приложения — нет. Пусто = весь системный звук.\n"
                "Работает при передаче по Bluetooth."),
            SS_LEFT, 0, 0, 34, 230, 326, 54, 2);
    MakeCtl(L"STATIC", U16("Громкость применяется к геймпаду сразу, Windows-громкость остаётся как есть."),
           SS_LEFT, 0, 0, 34, 286, 326, 40, 2);
    FillProcessCombo();

    AddGroup(388, 46, 350, 400, U16("Как это работает"), 2);
    MakeCtl(L"STATIC",
            U16("Bluetooth:\n"
                "Windows-звук захватывается (WASAPI loopback), кодируется в SBC и посылается "
                "на геймпад отчётом 0x17 каждые 16 мс — работает и гнездо 3.5 мм, и динамик.\n"
                "\n"
                "USB v2 и Sony Wireless Adapter:\n"
                "звук идёт по самому USB (Windows воспроизводит его на геймпаде); здесь "
                "выставляется маршрут E0 (гнездо/динамик) и громкость.\n"
                "\n"
                "Основное устройство вывода Windows (динамики/наушники) — то, что будет "
                "слышно на геймпаде. На USB v1 (05C4 по проводу) передача звука не "
                "поддерживается."),
            SS_LEFT, 0, 0, 400, 70, 326, 366, 2);
}

// ---------------------------------------------------------------------------
// Оконная процедура.

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: {
            g_hwnd = hwnd;
            g_taskbarCreatedMsg = RegisterWindowMessageW(L"TaskbarCreated");
            CreateControls();
            LoadControlsFromSettings();
            ShowTab(0);
            TrayAdd();
            DragAcceptFiles(hwnd, FALSE);
            return 0;
        }
        case WM_APP_PADS: {
            g_mgr->Snapshot(g_snaps);
            RefreshPadList();
            std::wstring st = BuildStatusText();
            SetDlgItemTextW(hwnd, IDC_STATUS, st.c_str());
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_APP_TRAY: {
            if (lp == WM_RBUTTONUP || lp == WM_CONTEXTMENU) TrayMenu();
            else if (lp == WM_LBUTTONDBLCLK) ShowMainWindow();
            return 0;
        }
        case WM_APP_SHOW: {
            ShowMainWindow();
            return 0;
        }
        case WM_APP_EXIT: {
            g_exiting = true;
            DestroyWindow(hwnd);
            return 0;
        }
        case WM_COMMAND: {
            int id = LOWORD(wp), code = HIWORD(wp);
            if (id == ID_TRAY_OPEN) {
                ShowMainWindow();
                return 0;
            }
            if (id == ID_TRAY_EXIT) {
                g_exiting = true;
                DestroyWindow(hwnd);
                return 0;
            }
            if (id == ID_TRAY_EMULATE) {
                g_set.emulate = !g_set.emulate;
                LoadControlsFromSettings();
                ApplySettingsChange();
                return 0;
            }
            if (id == ID_TRAY_AUTOSTART) {
                SetRunAtStartup(!RunAtStartup());
                return 0;
            }
            if (id == IDC_PAD_COMBO && code == CBN_SELCHANGE) {
                g_selPad = (int)SendDlgItemMessageW(hwnd, IDC_PAD_COMBO, CB_GETCURSEL, 0, 0);
                std::wstring st = BuildStatusText();
                SetDlgItemTextW(hwnd, IDC_STATUS, st.c_str());
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (id == IDC_CMB_LIGHT && code == CBN_SELCHANGE) {
                g_set.lightMode = (int)SendDlgItemMessageW(hwnd, IDC_CMB_LIGHT, CB_GETCURSEL, 0, 0);
                ApplySettingsChange();
                return 0;
            }
            if (id == IDC_CMB_ROUTE && code == CBN_SELCHANGE) {
                g_set.audioRoute = ClampI((int)SendDlgItemMessageW(hwnd, IDC_CMB_ROUTE, CB_GETCURSEL, 0, 0),
                                          kAudioRouteJack, kAudioRouteSpeaker);
                ApplySettingsChange();
                return 0;
            }
            if (id == IDC_CMB_PROCESS && code == CBN_DROPDOWN) {
                // Свежий список процессов при каждом раскрытии; текущий текст сохраняем.
                wchar_t cur[128] = L"";
                GetWindowTextW(Ctl(IDC_CMB_PROCESS), cur, 127);
                FillProcessCombo();
                SetWindowTextW(Ctl(IDC_CMB_PROCESS), cur);
                return 0;
            }
            if (id == IDC_CMB_PROCESS && (code == CBN_SELCHANGE || code == CBN_KILLFOCUS)) {
                std::wstring v = ProcessComboValue();
                if (v != g_set.audioProcess) {
                    g_set.audioProcess = v;
                    ApplySettingsChange();
                }
                return 0;
            }
            if (id == IDC_BTN_COLOR) {
                static COLORREF custom[16] = {};
                CHOOSECOLORW cc = {};
                cc.lStructSize = sizeof(cc);
                cc.hwndOwner = hwnd;
                cc.rgbResult = RGB(g_set.lightR, g_set.lightG, g_set.lightB);
                cc.lpCustColors = custom;
                cc.Flags = CC_FULLOPEN | CC_RGBINIT | CC_ANYCOLOR;
                if (ChooseColorW(&cc)) {
                    g_set.lightR = GetRValue(cc.rgbResult);
                    g_set.lightG = GetGValue(cc.rgbResult);
                    g_set.lightB = GetBValue(cc.rgbResult);
                    if (g_set.lightMode == kLightOff) {
                        g_set.lightMode = kLightSolid;
                        SendDlgItemMessageW(hwnd, IDC_CMB_LIGHT, CB_SETCURSEL, kLightSolid, 0);
                    }
                    UpdateSwatch();
                    ApplySettingsChange();
                }
                return 0;
            }
            for (const auto& c : kChecks) {
                if (c.id == id && code == BN_CLICKED) {
                    bool on = SendDlgItemMessageW(hwnd, id, BM_GETCHECK, 0, 0) == BST_CHECKED;
                    g_set.*(c.field) = on;
                    ApplySettingsChange();
                    return 0;
                }
            }
            break;
        }
        case WM_HSCROLL: {
            HWND ctl = (HWND)lp;
            if (ctl) {
                int id = GetDlgCtrlID(ctl);
                for (const auto& si : kSliders) {
                    if (si.id == id) {
                        int pos = (int)SendMessageW(ctl, TBM_GETPOS, 0, 0);
                        if (g_set.*(si.field) != pos) {
                            g_set.*(si.field) = pos;
                            UpdateSliderLabel(si);
                            ApplySettingsChange();
                        }
                        break;
                    }
                }
            }
            return 0;
        }
        case WM_NOTIFY: {
            NMHDR* nm = (NMHDR*)lp;
            if (nm && nm->idFrom == IDC_TAB && nm->code == TCN_SELCHANGE) {
                ShowTab((int)SendMessageW(nm->hwndFrom, TCM_GETCURSEL, 0, 0));
                return 0;
            }
            break;
        }
        case WM_CTLCOLORSTATIC: {
            HWND ctl = (HWND)lp;
            if (ctl && GetDlgCtrlID(ctl) == IDC_SWATCH && g_swatchBrush) return (LRESULT)g_swatchBrush;
            SetBkMode((HDC)wp, TRANSPARENT);
            SetBkColor((HDC)wp, GetSysColor(COLOR_BTNFACE));
            return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
        }
        case WM_CTLCOLORBTN:
        case WM_CTLCOLORLISTBOX: {
            SetBkColor((HDC)wp, GetSysColor(COLOR_BTNFACE));
            return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);
            HDC mem = CreateCompatibleDC(dc);
            HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
            HGDIOBJ oldBmp = SelectObject(mem, bmp);
            HBRUSH bg = CreateSolidBrush(GetSysColor(COLOR_BTNFACE));
            FillRect(mem, &rc, bg);
            DeleteObject(bg);
            if (g_tab == 0) {
                RECT preview = {22, 84, 738, 452};
                const PadSnapshot* sn = nullptr;
                if (!g_snaps.empty()) {
                    int i = ClampI(g_selPad, 0, (int)g_snaps.size() - 1);
                    sn = &g_snaps[i];
                }
                DrawPadScheme(mem, preview, sn);
            }
            BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
            SelectObject(mem, oldBmp);
            DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_CLOSE: {
            if (g_exiting) {
                DestroyWindow(hwnd);
            } else {
                ShowWindow(hwnd, SW_HIDE); // в трей
            }
            return 0;
        }
        case WM_QUERYENDSESSION:
            g_exiting = true;
            return TRUE;
        case WM_ENDSESSION:
            if (wp) g_exiting = true;
            return 0;
        case WM_DESTROY: {
            TrayRemove();
            PostQuitMessage(0);
            return 0;
        }
    }
    if (msg == g_taskbarCreatedMsg && g_taskbarCreatedMsg) {
        g_trayAdded = false;
        TrayAdd();
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// ---------------------------------------------------------------------------
// Точка входа UI.

bool UiSignalExisting(bool exitInstead) {
    HWND existing = FindWindowW(kUiWindowClass, nullptr);
    if (!existing) return false;
    PostMessageW(existing, exitInstead ? WM_APP_EXIT : WM_APP_SHOW, 0, 0);
    return true;
}

int UiRun(HINSTANCE inst, int showCmd, bool startInTray, PadManager& mgr) {
    g_inst = inst;
    g_mgr = &mgr;
    g_set = mgr.GetSettings();

    // Шрифты из системных настроек.
    NONCLIENTMETRICSW ncm = {};
    ncm.cbSize = sizeof(ncm);
    if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0)) {
        g_font = CreateFontIndirectW(&ncm.lfMessageFont);
        LOGFONTW lf = ncm.lfMessageFont;
        lf.lfWeight = FW_BOLD;
        g_fontBold = CreateFontIndirectW(&lf);
    } else {
        g_font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
        g_fontBold = g_font;
    }
    g_swatchBrush = CreateSolidBrush(RGB(g_set.lightR, g_set.lightG, g_set.lightB));
    g_iconBig = LoadIconW(inst, MAKEINTRESOURCEW(1));
    g_iconSmall = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0);
    if (!g_iconSmall) g_iconSmall = g_iconBig;

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hIcon = g_iconBig;
    wc.hIconSm = g_iconSmall;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kUiWindowClass;
    wc.style = CS_HREDRAW | CS_VREDRAW;
    if (!RegisterClassExW(&wc)) return 1;

    RECT wr = {0, 0, 760, 604};
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    AdjustWindowRectEx(&wr, style, FALSE, 0);
    g_hwnd = CreateWindowExW(0, kUiWindowClass, U16("DS4 Hub — геймпады DualShock 4"), style, CW_USEDEFAULT, CW_USEDEFAULT,
                             wr.right - wr.left, wr.bottom - wr.top, nullptr, nullptr, inst, nullptr);
    if (!g_hwnd) return 1;

    mgr.Start(g_hwnd);

    if (!startInTray) {
        ShowWindow(g_hwnd, showCmd == SW_HIDE ? SW_SHOWNORMAL : showCmd);
        UpdateWindow(g_hwnd);
    }

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    mgr.Stop();
    if (g_swatchBrush) DeleteObject(g_swatchBrush);
    if (g_fontBold && g_fontBold != g_font) DeleteObject(g_fontBold);
    if (g_font && g_font != GetStockObject(DEFAULT_GUI_FONT)) DeleteObject(g_font);
    return (int)msg.wParam;
}
