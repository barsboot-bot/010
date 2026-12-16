#include "input.h"

namespace input {

static void Send(const INPUT& in) { SendInput(1, (LPINPUT)&in, sizeof(INPUT)); }

void MouseMove(long dx, long dy) {
    if (dx == 0 && dy == 0) return;
    INPUT in = {};
    in.type = INPUT_MOUSE;
    in.mi.dx = dx;
    in.mi.dy = dy;
    in.mi.dwFlags = MOUSEEVENTF_MOVE;
    Send(in);
}

void MouseButton(const wchar_t* downUp) {
    INPUT in = {};
    in.type = INPUT_MOUSE;
    if (downUp[0] == L'L') in.mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    else if (downUp[0] == L'R') in.mi.dwFlags = MOUSEEVENTF_RIGHTDOWN;
    else in.mi.dwFlags = MOUSEEVENTF_MIDDLEDOWN;
    Send(in);
    if (downUp[1] == L'L') in.mi.dwFlags = MOUSEEVENTF_LEFTUP;
    else if (downUp[1] == L'R') in.mi.dwFlags = MOUSEEVENTF_RIGHTUP;
    else in.mi.dwFlags = MOUSEEVENTF_MIDDLEUP;
    Send(in);
}

void Wheel(int delta) {
    if (!delta) return;
    INPUT in = {};
    in.type = INPUT_MOUSE;
    in.mi.dwFlags = MOUSEEVENTF_WHEEL;
    in.mi.mouseData = (DWORD)delta;
    Send(in);
}

void HWheel(int delta) {
    if (!delta) return;
    INPUT in = {};
    in.type = INPUT_MOUSE;
    in.mi.dwFlags = MOUSEEVENTF_HWHEEL;
    in.mi.mouseData = (DWORD)delta;
    Send(in);
}

void SendVk(WORD vk) {
    INPUT in = {};
    in.type = INPUT_KEYBOARD;
    in.ki.wVk = vk;
    Send(in);
    in.ki.dwFlags = KEYEVENTF_KEYUP;
    Send(in);
}

void KeyCombo(std::initializer_list<WORD> keys) {
    INPUT in[16] = {};
    int n = 0;
    for (WORD k : keys) {
        if (n >= 8) break;
        in[n].type = INPUT_KEYBOARD;
        in[n].ki.wVk = k;
        ++n;
    }
    // Отпускаем в обратном порядке.
    int start = n;
    for (int i = start - 1; i >= 0 && n < 16; --i) {
        in[n] = in[i];
        in[n].ki.dwFlags = KEYEVENTF_KEYUP;
        ++n;
    }
    SendInput((UINT)n, in, sizeof(INPUT));
}

}  // namespace input
