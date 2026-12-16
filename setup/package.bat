@echo off
rem Builds dist\ds4hub.exe, then the installer and the portable zip into dist\.
rem Needs Windows, Visual Studio C++ tools, Inno Setup 6 (iscc - found on PATH or in
rem its default install location) and the bundled driver installers in redist\
rem (downloaded via the GitHub CLI gh when they are missing).
rem The installer itself (..\installer.iss) cannot be built on Linux.
rem Double-click friendly: the window waits for a key (opt out: set DS4HUB_NOPAUSE=1).
setlocal
set NoDefaultCurrentDirectoryInExePath=
cd /d "%~dp0"
set VER=1.0.0
set BUILD_RC=0
if not exist ..\dist mkdir ..\dist

rem --- Prerequisites are checked BEFORE the build so nothing is done in vain. ---
rem Inno Setup 6: iscc on PATH or in its default install location.
set "ISCC="
where iscc >nul 2>nul && set "ISCC=iscc"
if defined ISCC goto iscc_ok
if exist "%ProgramFiles(x86)%\Inno Setup 6\iscc.exe" set "ISCC=%ProgramFiles(x86)%\Inno Setup 6\iscc.exe"
if defined ISCC goto iscc_ok
if exist "%ProgramFiles%\Inno Setup 6\iscc.exe" set "ISCC=%ProgramFiles%\Inno Setup 6\iscc.exe"
if defined ISCC goto iscc_ok
echo.
echo ERROR: Inno Setup 6 (iscc.exe) was not found.
echo Install it from https://jrsoftware.org/isdl.php - the default location
echo "C:\Program Files (x86)\Inno Setup 6" is then detected automatically, PATH not needed.
set BUILD_RC=1
goto finish
:iscc_ok

rem Driver installers: either already in redist\ or downloadable via the GitHub CLI.
if exist redist\ViGEmBus_1.22.0_x64_x86_arm64.exe if exist redist\HidHide_1.5.230_x64.exe goto drivers_ok
where gh >nul 2>nul && goto drivers_ok
echo.
echo ERROR: driver installers are not in setup\redist\ and gh (GitHub CLI) was not found.
echo Download BOTH files into setup\redist\ :
echo   https://github.com/nefarius/ViGEmBus/releases/download/v1.22.0/ViGEmBus_1.22.0_x64_x86_arm64.exe
echo   https://github.com/nefarius/HidHide/releases/download/v1.5.230.0/HidHide_1.5.230_x64.exe
echo or install GitHub CLI: https://cli.github.com/
set BUILD_RC=1
goto finish
:drivers_ok

rem A single pause at the end of THIS script, not inside app\build.bat.
set "DS4HUB_SAVED_NOPAUSE=%DS4HUB_NOPAUSE%"
set DS4HUB_NOPAUSE=1
call ..\app\build.bat "%~dp0..\dist\ds4hub.exe"
set BUILD_RC=%ERRORLEVEL%
set "DS4HUB_NOPAUSE=%DS4HUB_SAVED_NOPAUSE%"
if not %BUILD_RC%==0 goto fail
cd /d "%~dp0"

if not exist redist mkdir redist
if not exist redist\ViGEmBus_1.22.0_x64_x86_arm64.exe (
    gh release download v1.22.0 -R nefarius/ViGEmBus -p ViGEmBus_1.22.0_x64_x86_arm64.exe -D redist || goto fail
)
if not exist redist\HidHide_1.5.230_x64.exe (
    gh release download v1.5.230.0 -R nefarius/HidHide -p HidHide_1.5.230_x64.exe -D redist || goto fail
)

"%ISCC%" /Q /DAppVer=%VER% installer.iss || goto fail

set PORTABLE=..\dist\DS4Hub-%VER%-portable
if exist "%PORTABLE%" rmdir /s /q "%PORTABLE%"
mkdir "%PORTABLE%"
copy /y ..\dist\ds4hub.exe "%PORTABLE%" >nul
copy /y ..\README.md "%PORTABLE%" >nul
copy /y ..\THIRD_PARTY_NOTICES.md "%PORTABLE%" >nul
if exist "%PORTABLE%.zip" del "%PORTABLE%.zip"
powershell -NoProfile -Command "Compress-Archive -Path '%PORTABLE%\*' -DestinationPath '%PORTABLE%.zip'" || goto fail
rmdir /s /q "%PORTABLE%"

echo.
echo Built dist\DS4Hub-Setup-%VER%.exe and dist\DS4Hub-%VER%-portable.zip
goto finish

:fail
if %BUILD_RC%==0 set BUILD_RC=1
echo.
echo ERROR: build or packaging failed - see the messages above.

:finish
if defined DS4HUB_NOPAUSE goto no_pause
set "DS4_CMDLINE=%CMDCMDLINE:"=%"
if "%DS4_CMDLINE%"=="%DS4_CMDLINE:/c=%" goto no_pause
echo.
if %BUILD_RC%==0 echo Done. Press any key to close this window.
if not %BUILD_RC%==0 echo Not finished. Press any key to close this window.
pause
:no_pause
exit /b %BUILD_RC%
