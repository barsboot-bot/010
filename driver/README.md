# DS4Vhid — виртуальный геймпад DualShock 4 (UMDF 2.0)

Свой виртуальный геймпад **вместо ViGEmBus**: драйвер создаёт в системе
HID-устройство, полностью идентичное DualShock 4 (дескриптор байт-в-байт
как у ViGEmBus), плюс второе скрытое HID-устройство-«контроллер», через
которое приложение передаёт ввод и забирает вибро/подсветку.

```
  ваше приложение (DS4Hub / padctl)
        |  HidD_SetFeature / HidD_GetFeature  на CTL-устройстве (1209:0001)
        v
  DS4Vhid.dll  (UMDF 2.0, HID-минидрайвер на основе vhidmini2)
        |  общий статус (один UMDF-процесс на оба устройства)
        v
  HID-устройство DS4Vhid Virtual DualShock 4 (054C:09CC)
        -> Steam / прямые игры (DInput) / joy.cpl
```

## Требования

- Windows 11 (сборка 22000 и новее — INF использует `MsHidUmdf`, как и
  современный vhidmini2);
- Visual Studio + «Разработка классических приложений на C++»
  (Build Tools 2026 хватает) — как для сборки основного приложения;
- **Windows Driver Kit (WDK)** — ставится компонентом Visual Studio:
  <https://learn.microsoft.com/windows-hardware/drivers/download-the-wdk>;
- тестовая подпись (см. ниже).

## Сборка

```
driver\build.bat
```

(двойной клик или из `x64 Native Tools`-командной строки). MSBuild найдётся
через vswhere, в том же скрипте собирается тестовый клиент. На выходе в
`driver\dist\`:

| Файл | Что это |
|---|---|
| `DS4Vhid.dll` | UMDF 2.0 HID-минидрайвер |
| `DS4Vhid.inf` + `.cat` | INF с тестовой подписью (TestSign) |
| `padctl.exe` | тестовый клиент (см. ниже) |

## Тестовая подпись

Драйверы с корневой подписью запускаются только в режиме тестовой
подписи (один раз, перезагрузка):

```
bcdedit /set testsigning on
```

После перезагрузки в правом углу рабочего стола появится надпись
«Test Mode» — это нормально.

## Установка

Из папки `driver\dist\` (нужен devcon из WDK —
`C:\Program Files (x86)\Windows Kits\10\Tools\x64\devcon.exe`; можно
скопировать рядом с INF):

```
devcon install DS4Vhid.inf root\DS4VhidPad
devcon install DS4Vhid.inf root\DS4VhidCtl
```

(Повторный запуск тех же команд = переустановка, ошибки «already exist»
можно не читать.)

## Проверка

1. `joy.cpl` → в списке должно появиться
   **«DS4Vhid Virtual DualShock 4»** (HID-совместимое устройство).
2. Из `driver\dist\`:

   ```
   padctl.exe
   ```

   Клиент находит оба устройства, пишет тест-паттерн (двигаются стики,
   мигает крестик) и печатает output-отчёты (вибро/подсветка), которые
   пишут клиенты. В `joy.cpl` оси должны двигаться в такт.
3. Инжект ввода программно: откройте CTL-устройство (`1209:0001`) и
   вызывайте `HidD_SetFeature` с буфером `[0x01][64 байта отчёта 0x01]`;
   вибро/LED читаются `HidD_GetFeature` с буфером `[0x02][32 байта]`.
   Контракт — в `inc\ds4vhid_protocol.h`.

## Удаление

```
devcon remove root\DS4VhidPad
devcon remove root\DS4VhidCtl
```

(после удаления второго устройства DLL выгружается сама).

## Ограничения v1

- **Не XInput**: устройство HID/DirectInput. XInput-игры и игры без
  переключателя геймпада его не увидят (как и Linux-эмуляция) — обходной
  путь: трансляция виртуального DS4 в XInput остаётся заботой
  ViGEmBus-scale ядра (см. README репозитория).
  Steam и эмуляторы, понимающие нативные DS4, работают.
- Строка-продукт («Wireless Controller») не реализована — TODO.
- Один виртуальный пад на систему.
- Второй шаг — интеграция в DS4Hub: замена `app/src/vigem.cpp`
  (hidsend/hidrecv поверх этого же контракта).

## Благодарности

- [Windows-driver-samples / vhidmini2](https://github.com/microsoft/Windows-driver-samples/tree/main/hid/vhidmini2)
  (MIT) — основа драйвера (UMDF 2 HID-минидрайвер, IOCTL-обработка).
- [ViGEmBus](https://github.com/nefarius/ViGEmBus) (BSD-3-Clause) —
  дескриптор HID-отчёта `G_Ds4ReportDescriptor` (467 байт) и раскладка
  отчётов DualShock 4.
