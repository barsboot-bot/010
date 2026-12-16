// Ввод: относительное движение мыши, клики, колесо и синтетические нажатия клавиш.
#pragma once
#include "common.h"

namespace input {

// Флаги SendInput для кнопок мыши.
void MouseMove(long dx, long dy);
void MouseButton(const wchar_t* downUp); // L/R/M
void Wheel(int delta);
void HWheel(int delta);
void KeyCombo(std::initializer_list<WORD> keys);
void SendVk(WORD vk);

}  // namespace input
