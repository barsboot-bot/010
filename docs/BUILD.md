# Сборка и проверка

## Что нужно

- **Windows 10/11 x64** + один из компиляторов: **Visual Studio 2019/2022** с рабочей
  нагрузкой «Разработка классических приложений на C++» (компиляторы `cl.exe` и `rc.exe`) —
  `app\build.bat` находит VS через `vswhere.exe` сам, запускать из Developer Command Prompt не
  обязательно; либо **MinGW-w64** (g++ с поддержкой C++17 и `windres`) в PATH — если MSVC не
  найден, скрипт собирает через g++ автоматически.
- Либо **zig 0.17+** (кросс-сборка из Linux, macOS): `sh scripts/build-zig.sh <zig> <out.exe>`.
  zig несёт заголовки и библиотеки mingw-w64, `rc` для ресурсов и `lld` для линковки; ничего
  доустанавливать не нужно. В репозитории это единственный способ, которым проверялась сборка
  (в окружении, где готовился код, не было MSVC, MinGW и Wine).
- **Inno Setup 6** (только Windows) и GitHub CLI `gh` — для установщика (`setup\package.bat`).

## Команды

```bat
app\build.bat                         :: app\ds4hub.exe (MSVC; сам вызывает vcvars64)
app\build.bat ..\dist\ds4hub.exe      :: другой путь
set CC=g++ & app\build.bat            :: MinGW-w64 g++ из PATH
scripts\build-windows.bat             :: dist\ds4hub.exe
setup\package.bat                     :: dist\ds4hub.exe + dist\DS4Hub-Setup-1.0.0.exe + portable zip
```

```sh
sh scripts/build-zig.sh /path/to/zig dist/ds4hub.exe   # Linux/macOS → PE64
```

**Двойной клик**: все три `.bat` (`app\build.bat`, `scripts\build-windows.bat`,
`setup\package.bat`) при запуске из Проводника (`cmd /c ...`) не закрывают окно сразу — печатают
итог (или ошибку с указанием, чего не хватает: MSVC/Build Tools либо g++) и ждут клавишу.
Пауза отключается `DS4HUB_NOPAUSE=1`; вложенный `call app\build.bat` из обёрток тоже идёт без
паузы — общая остаётся у обёртки.

`app\build.bat` компилирует:

- `app/src/*.cpp`: `config`, `ds4`, `hid`, `mapping`, `vigem`, `hidhide`, `input`, `mouse`,
  `audio`, `app`, `ui`, `main` (12 модулей);
- `app/third_party/ViGEmClient/src/ViGEmClient.cpp` (с `-Iapp/third_party/ViGEmClient/include`);
- `app/app.rc` (`rc.exe` → `.res`): значок `ds4hub.ico`, манифест `app.manifest`,
  VERSIONINFO 1.0.0.0.

и линкует GUI-приложение (`/SUBSYSTEM:WINDOWS`, `/MANIFEST:NO` — манифест уже внутри `.res`)
с библиотеками: `comctl32 comdlg32 ole32 oleaut32 uuid shell32 shlwapi advapi32 gdi32 user32
bthprops hid setupapi winmm` (`winmm` — `timeBeginPeriod` для потока захвата звука;
WASAPI — через `ole32`).

## Что проверять в готовом exe

- `dumpbin /headers ds4hub.exe` (или `objdump -p`): машина `8664`, подсистема `Windows GUI`
  (2), точки входа `wWinMainCRTStartup` (MSVC/MinGW) или аналог.
- `sigcheck`/`strings`: манифест содержит `PerMonitorV2` и `Common-Controls 6.0.0.0`,
  VERSIONINFO — `DS4 Hub` и `1.0.0.0`, значок — ID 1 (тот же, что грузит `LoadIconW(1)`).
- Запуск: появляется окно «DS4 Hub — геймпады DualShock 4», в трее значок. Без геймпада
  вкладка показывает «Геймпад DualShock 4 не подключён», статус — «ViGEmBus: не найден»
  (если драйвер не установлен) и «Геймпады DualShock 4 не найдены».
- `ds4hub.log` рядом с exe: строки о найденных геймпадах, ошибках ViGEm/HidHide; при
  включённом звуке — «Звук: захват системного звука запущен…», «Звук: BT-поток запущен → …»,
  «USB-аудио: маршрут E0 = …».
- `ds4hub.exe /exit` закрывает работающую копию (используется установщиком и деинсталлятором).

## Драйвер виртуального геймпада (`driver/`)

UMDF 2.0 HID-минидрайвер (свой виртуальный DualShock 4 вместо ViGEmBus), плюс
тестовый клиент `padctl.exe`. Подробная инструкция — `driver/README.md`; кратко:

- Требуется **WDK** (компонент Visual Studio, <https://learn.microsoft.com/windows-hardware/drivers/download-the-wdk>)
  и Windows 11 (≥22000, INF использует `MsHidUmdf`). Сборка: `driver\build.bat` →
  `driver\dist\{DS4Vhid.dll,DS4Vhid.inf,DS4Vhid.cat,padctl.exe}` (TestSign-подпись).
- Тестовая подпись один раз: `bcdedit /set testsigning on` + перезагрузка.
- Установка из `driver\dist\`:

  ```
  devcon install DS4Vhid.inf root\DS4VhidPad
  devcon install DS4Vhid.inf root\DS4VhidCtl
  ```

  (devcon — из `Windows Kits\10\Tools\x64\`).
- Проверка: `joy.cpl` (устройство «DS4Vhid Virtual DualShock 4»), затем
  `dist\padctl.exe` — гоняет тест-паттерн через feature-отчёты и печатает
  вибро/подсветку. Удаление: `devcon remove root\DS4VhidPad` / `root\DS4VhidCtl`.
- Ограничения v1: устройство HID/DirectInput, **не XInput** (XInput-игры не видят
  без внешней трансляции, как и на Linux-эмуляции); строка-продукт не реализована;
  один пад. Интеграция с DS4Hub (замена `app/src/vigem.cpp`) — следующий шаг.

## Проверка кросс-сборки (Linux)

`scripts/build-zig.sh` проверялся с zig 0.17.1: результат — `dist/ds4hub.exe` ~720 КБ,
PE32+ x64, подсистема 2 (GUI), внутри найдены манифест (`PerMonitorV2`), VERSIONINFO
(`DS4 Hub`, `1.0.0.0`) и значок. Запустить exe в Linux-окружении без Wine невозможно,
поэтому поведение проверяется на Windows; логика разбора отчётов (CRC, калибровка) сверялась
с DS4Windows и эталонными реализациями на Python.

Замечания по компиляторам:

- В `ViGEmClient.cpp` заголовки подключены как `<Windows.h>` и `<SetupAPI.h>` (заглавные буквы).
  На Windows и на MSVC/MinGW это нормально; на регистрозависимой файловой системе при
  кросс-сборке `scripts/build-zig.sh` создаёт каталог `shim` с `Windows.h`/`SetupAPI.h`.
- Исходники в UTF-8 без BOM; строки UI — через `U16("...")` (`u"..."`), поэтому кодовая
  страница компилятора не важна. Для MSVC добавлен `/utf-8` (корректные string literal в
  `Format` и лог-сообщениях).
- Функции доступны только в Windows 10+: `SetProcessDpiAwarenessContext`
  (PerMonitorV2), `CancelIoEx` (Vista+). Целевая ОС — Windows 10/11.
