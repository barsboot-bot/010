@echo off
rem Builds ds4hub.exe with the MSVC command-line tools (Visual Studio 2019/2022, x64).
rem Works from any prompt: finds Visual Studio's x64 tools itself.
rem   build.bat [name.exe]   builds under another name (default: ds4hub.exe next to this file).
rem Sources are plain C++17 + Win32; third_party\ViGEmClient is compiled in.
rem
rem Set CC to use a MinGW-w64 g++ on PATH instead of MSVC:  set CC=g++  &  app\build.bat
setlocal
set NoDefaultCurrentDirectoryInExePath=
cd /d "%~dp0"
if not "%CC%"=="" goto mingw
where cl >nul 2>nul && goto msvc
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (echo Visual Studio C++ tools not found. & exit /b 1)
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -property installationPath`) do set "VSDIR=%%i"
if not exist "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" (echo Visual Studio C++ tools not found. & exit /b 1)
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul
:msvc
set "OUT=%~1"
if "%OUT%"=="" set "OUT=ds4hub.exe"
if not exist obj mkdir obj
rem The icon, manifest and version info (app.rc references app.manifest).
rc /nologo /fo obj\app.res app.rc || exit /b 1
cl /nologo /EHsc /O2 /W3 /std:c++17 /DUNICODE /D_UNICODE /utf-8 ^
   /I"src" /I"third_party\ViGEmClient\include" ^
   /Foobj\ ^
   src\config.cpp src\ds4.cpp src\hid.cpp src\mapping.cpp ^
   src\vigem.cpp src\hidhide.cpp src\input.cpp src\mouse.cpp src\audio.cpp src\app.cpp ^
   src\ui.cpp src\main.cpp ^
   third_party\ViGEmClient\src\ViGEmClient.cpp ^
   obj\app.res ^
   /Fe:"%OUT%" ^
   /link /SUBSYSTEM:WINDOWS /MANIFEST:NO ^
   comctl32.lib comdlg32.lib ole32.lib oleaut32.lib uuid.lib shell32.lib shlwapi.lib advapi32.lib gdi32.lib user32.lib bthprops.lib hid.lib setupapi.lib winmm.lib || exit /b 1
echo.
echo Built %OUT%
exit /b 0

:mingw
rem Alternate compiler given via CC (MinGW-w64 g++ + windres + GNU ld).
set "OUT=%~1"
if "%OUT%"=="" set "OUT=ds4hub.exe"
if not exist obj mkdir obj
windres --input app.rc --output obj\app.res --output-format=coff || exit /b 1
%CC% -O2 -std=c++17 -DUNICODE -D_UNICODE -static-libgcc -static-libstdc++ ^
   -Isrc -Ithird_party\ViGEmClient\include ^
   src\config.cpp src\ds4.cpp src\hid.cpp src\mapping.cpp ^
   src\vigem.cpp src\hidhide.cpp src\input.cpp src\mouse.cpp src\audio.cpp src\app.cpp ^
   src\ui.cpp src\main.cpp ^
   third_party\ViGEmClient\src\ViGEmClient.cpp ^
   obj\app.res ^
   -municode -mwindows -o "%OUT%" ^
   -lcomctl32 -lcomdlg32 -lole32 -loleaut32 -luuid -lshell32 -lshlwapi -ladvapi32 -lgdi32 -luser32 -lbthprops -lhid -lsetupapi -lwinmm || exit /b 1
echo.
echo Built %OUT%
