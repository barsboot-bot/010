@echo off
rem Builds ds4hub.exe with the MSVC command-line tools (Visual Studio 2019 or newer, x64).
rem Works from any prompt: finds Visual Studio's x64 tools itself.
rem   build.bat [name.exe]   builds under another name (default: ds4hub.exe next to this file).
rem Sources are plain C++17 + Win32; third_party\ViGEmClient is compiled in.
rem
rem Set CC to use a MinGW-w64 g++ on PATH instead of MSVC:  set CC=g++  &  app\build.bat
rem If MSVC is not found but g++ is on PATH, the script builds with MinGW-w64 automatically.
rem Double-click friendly: when launched by Explorer (cmd /c ...), the window waits for a
rem key so the output can be read. Opt out with: set DS4HUB_NOPAUSE=1
setlocal
set NoDefaultCurrentDirectoryInExePath=
set BUILD_RC=0
cd /d "%~dp0"

if not "%CC%"=="" goto mingw
where cl >nul 2>nul && goto msvc
rem MSVC is not active in this shell - look for Visual Studio via vswhere.
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto try_mingw
set "VSDIR="
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR goto try_mingw
if not exist "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" goto try_mingw
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul || goto try_mingw
goto msvc

:try_mingw
rem No Visual Studio - fall back to MinGW-w64 g++ from PATH when available.
where g++ >nul 2>nul || goto no_compiler
echo MSVC not found - using MinGW-w64 g++ from PATH.
set "CC=g++"
goto mingw

:no_compiler
echo.
echo ERROR: neither MSVC nor g++ was found.
echo Install ONE of the following:
echo   - Build Tools for Visual Studio (any VS 2019 or newer), workload
echo     "Desktop development with C++" (x64) - direct download:
echo     https://aka.ms/vs/stable/vs_BuildTools.exe
echo     (all downloads: https://visualstudio.microsoft.com/ru/downloads/ )
echo   - MinGW-w64 (g++ and windres on PATH).
echo.
echo See docs\BUILD.md for details.
set BUILD_RC=1
goto finish

:msvc
set "OUT=%~1"
if "%OUT%"=="" set "OUT=ds4hub.exe"
if not exist obj mkdir obj
rem The icon, manifest and version info (app.rc references app.manifest).
rc /nologo /fo obj\app.res app.rc || goto fail
cl /nologo /EHsc /O2 /W3 /std:c++17 /DUNICODE /D_UNICODE /utf-8 /D_CRT_SECURE_NO_WARNINGS ^
   /I"src" /I"third_party\ViGEmClient\include" ^
   /Foobj\ ^
   src\config.cpp src\ds4.cpp src\hid.cpp src\mapping.cpp ^
   src\vigem.cpp src\hidhide.cpp src\input.cpp src\mouse.cpp src\audio.cpp src\app.cpp ^
   src\ui.cpp src\main.cpp ^
   third_party\ViGEmClient\src\ViGEmClient.cpp ^
   obj\app.res ^
   /Fe:"%OUT%" ^
   /link /SUBSYSTEM:WINDOWS /MANIFEST:NO ^
   comctl32.lib comdlg32.lib ole32.lib oleaut32.lib uuid.lib shell32.lib shlwapi.lib advapi32.lib gdi32.lib user32.lib bthprops.lib hid.lib setupapi.lib winmm.lib || goto fail
echo.
echo Built %OUT%
goto finish

:mingw
rem Alternate compiler given via CC (MinGW-w64 g++ + windres + GNU ld).
set "OUT=%~1"
if "%OUT%"=="" set "OUT=ds4hub.exe"
if not exist obj mkdir obj
windres --input app.rc --output obj\app.res --output-format=coff || goto fail
%CC% -O2 -std=c++17 -DUNICODE -D_UNICODE -static-libgcc -static-libstdc++ ^
   -Isrc -Ithird_party\ViGEmClient\include ^
   src\config.cpp src\ds4.cpp src\hid.cpp src\mapping.cpp ^
   src\vigem.cpp src\hidhide.cpp src\input.cpp src\mouse.cpp src\audio.cpp src\app.cpp ^
   src\ui.cpp src\main.cpp ^
   third_party\ViGEmClient\src\ViGEmClient.cpp ^
   obj\app.res ^
   -municode -mwindows -o "%OUT%" ^
   -lcomctl32 -lcomdlg32 -lole32 -loleaut32 -luuid -lshell32 -lshlwapi -ladvapi32 -lgdi32 -luser32 -lbthprops -lhid -lsetupapi -lwinmm || goto fail
echo.
echo Built %OUT%
goto finish

:fail
echo.
echo BUILD FAILED - see the compiler/linker messages above.
set BUILD_RC=1
goto finish

:finish
rem A window opened by a double-click (cmd.exe /c ...) waits for a key, or the output is lost.
if defined DS4HUB_NOPAUSE goto no_pause
set "DS4_CMDLINE=%CMDCMDLINE:"=%"
if "%DS4_CMDLINE%"=="%DS4_CMDLINE:/c=%" goto no_pause
echo.
if %BUILD_RC%==0 echo Done. Press any key to close this window.
if not %BUILD_RC%==0 echo Build failed. Press any key to close this window.
pause
:no_pause
exit /b %BUILD_RC%
