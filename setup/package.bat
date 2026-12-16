@echo off
rem Builds dist\ds4hub.exe, then the installer and the portable zip into dist\.
rem Needs Windows, Visual Studio C++ tools, Inno Setup 6 (iscc on PATH) and the GitHub CLI (gh)
rem to fetch the bundled driver installers (they are not stored in git).
rem The installer itself (..\installer.iss) cannot be built on Linux.
rem Double-click friendly: the window waits for a key (opt out: set DS4HUB_NOPAUSE=1).
setlocal
set NoDefaultCurrentDirectoryInExePath=
cd /d "%~dp0"
set VER=1.0.0
set BUILD_RC=0
if not exist ..\dist mkdir ..\dist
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

iscc /Q /DAppVer=%VER% installer.iss || goto fail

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
if not %BUILD_RC%==0 echo Build failed. Press any key to close this window.
pause
:no_pause
exit /b %BUILD_RC%
