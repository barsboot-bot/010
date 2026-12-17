# Уведомления о сторонних компонентах (Third-party notices)

DS4 Hub (исходный код в `app/`) распространяется по лицензии MIT:

```
MIT License

Copyright (c) 2026 DS4 Hub contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## ViGEmClient (встроен в исходники и в ds4hub.exe)

`app/third_party/ViGEmClient` — клиентская библиотека из
[nefarius/ViGEmClient](https://github.com/nefarius/ViGEmClient) (файлы `include/ViGEm/*`,
`src/ViGEmClient.cpp`, `src/Internal.h`, `src/UniUtil.h`, лицензия — `LICENSE`). Через неё
DS4 Hub общается с драйвером ViGEmBus. Используется без изменений кода (кроме
компиляции с другими ключами).

```
MIT License

Copyright (c) 2018 Benjamin Höglinger-Stelzer

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## DS4-Sound-Link (SBC-кодировальщик и протокол звука, портировано)

`app/src/audio.cpp` содержит SBC-кодировальщик (`SbcEncoder`), портированный из
[abh1shekbana/DS4-Sound-Link](https://github.com/abh1shekbana/DS4-Sound-Link) (файлы
`src/ControllerAudioSwitcher.Core/Codec/DualShock4SbcEncoder.cs`, `SbcEncoderTables.cs`,
`SbcBitStream.cs`), а также раскладку и константы звукового потока Bluetooth
(отчёт 0x17, `DualShock4BluetoothAudioProtocol.cs`) и мягкий лимитер ресамплера
(`AudioResampler.cs`). Портировано на C++ с изменениями (структура кода, имена,
комментарии, интеграция с потоками приложения); алгоритм, таблицы и численные константы
сохранены. Сборка `Ds4BuildAudioStreamBt` в `app/src/ds4.cpp` повторяет их раскладку
отчёта 0x17.

```
MIT License

Copyright (c) 2026 ControllerAudioSwitcher Contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## ViGEmBus и HidHide (в установщике и дескрипторе драйвера)

Установщик `DS4Hub-Setup-*.exe` (собирается из `setup/installer.iss` командой
`setup/package.bat`) несёт **неизменённые, подписанные** установщики драйверов Nefarius и
запускает их молча (`/exenoui /qn /norestart`), только если соответствующий драйвер не
установлен. В git эти бинарники не хранятся; `setup/package.bat` скачивает их с GitHub
Releases. Контрольные суммы — те, что опубликованы/указаны в манифестах пакетов:

Кроме того, собственный виртуальный геймпад `driver/ds4vhid.c` использует **без изменений**
дескриптор HID-отчёта `G_Ds4ReportDescriptor` (467 байт) из `sys/Ds4Pdo.cpp` проекта
ViGEmBus — лицензия BSD-3-Clause приведена ниже, распространяется и на этот файл.

| Компонент | Файл | Размер | SHA-256 |
|---|---|---|---|
| [ViGEmBus](https://github.com/nefarius/ViGEmBus/releases/tag/v1.22.0) 1.22.0 | `ViGEmBus_1.22.0_x64_x86_arm64.exe` | 6 278 576 | `89220a7865076b342892f98865f3499fb7c4cfd673159e89d352c360fd014c6a` |
| [HidHide](https://github.com/nefarius/HidHide/releases/tag/v1.5.230.0) 1.5.230 | `HidHide_1.5.230_x64.exe` | 8 078 016 | `F4BBBCB82E6258641B887C74BC81C4C5F66E4AA811808DFC304347687B7605F6` |

### ViGEmBus — BSD-3-Clause

```
BSD 3-Clause License

Copyright (c) 2016-2020, Nefarius Software Solutions e.U.
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice, this
   list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.

3. Neither the name of the copyright holder nor the names of its
   contributors may be used to endorse or promote products derived from
   this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

### HidHide — MIT

```
MIT License

Copyright (c) 2020 Eric Korff de Gidts
Copyright (c) 2021-2024 Benjamin Höglinger-Stelzer

Permission is hereby granted, free of charge, to any person obtaining a copy of this software and
associated documentation files (the "Software"), to deal in the Software without restriction,
including without limitation the rights to use, copy, modify, merge, publish, distribute,
sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or
substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT
NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES
OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
```

## Драйвер DS4Vhid — vhidmini2 из Windows-driver-samples

`driver/` — виртуальный HID-геймпад (UMDF 2.0). Драйвер построен на образце
[hid/vhidmini2](https://github.com/microsoft/Windows-driver-samples/tree/main/hid/vhidmini2)
проекта Windows-driver-samples (MIT, ниже): структура `DriverEntry`/`EvtDeviceAdd`,
обработка IOCTL HID-минидрайвера, обёртки `RequestGetHidXferPacket`, макросы
`GOTO_CLEANUP` и секции INF. Содержимое адаптировано под наши устройства, статусную
область и feature-отчёты; структура и отдельные решения — оттуда.

```
MIT License

Copyright (c) Microsoft Corporation. All rights reserved.

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## Ссылки на другие проекты (код не взят)

Алгоритмы DS4 Hub написаны с нуля, но их поведение сверялось с открытыми проектами:

- [DS4Windows](https://github.com/ds4windowsapp/DS4Windows) (MIT) — формулы радиальной мёртвой
  зоны/анти-мёртвой зоны и кривой стика, логика тачпада-мыши, гироскопа-мыши, стика-мыши,
  тайминги отчётов и автоотключение Bluetooth по простою, формат калибровки датчиков.
  Код DS4Windows в DS4 Hub не копировался.
- [DS4-Native](https://github.com/toasty-wheeler/ds4-native) (лицензия в репозитории не указана) —
  общая схема приложения-трея (менеджер геймпадов + потоки чтения/записи + HidHide + ViGEm)
  и структура звукового конвейера (отставание буфера захвата, темп 16 мс, кадры тишины при
  просадке) — использованы как справочник; собственный код не копировался, алгоритм SBC
  взят из лицензированного DS4-Sound-Link (см. выше).
- [HidHide](https://github.com/nefarius/HidHide) — протокол управляющего устройства
  `\\.\HidHide` (IOCTL белого/чёрного списков и активности) по исходникам драйвера.
- Спецификация HID DualShock 4 (SONY, `hid-playstation.c` в ядре Linux, SDL2 `SDL_ps4.c`) —
  структуры отчётов, расположение полей, CRC-32.
- Драйверы ViGEmBus и HidHide — разработка Nefarius Software Solutions e.U.

## Инструменты сборки

Исходники собираются Visual Studio (MSVC) / MinGW-w64, либо zig (кросс-компиляция из Linux,
см. `scripts/build-zig.sh`). Установщик — Inno Setup 6. Ни один из этих инструментов в
состав поставки не входит; их лицензии на результат сборки не распространяются.
