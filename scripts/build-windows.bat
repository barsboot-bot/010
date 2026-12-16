@echo off
rem Builds dist\ds4hub.exe on Windows (Visual Studio C++ tools required, x64).
rem The actual compilation lives in app\build.bat; this wrapper only fixes the output path.
rem Double-click friendly: the window waits for a key (opt out: set DS4HUB_NOPAUSE=1).
setlocal
set NoDefaultCurrentDirectoryInExePath=
cd /d "%~dp0.."
if not exist dist mkdir dist
rem Keep a single pause at the end of THIS script, not inside app\build.bat.
set "DS4HUB_SAVED_NOPAUSE=%DS4HUB_NOPAUSE%"
set DS4HUB_NOPAUSE=1
call app\build.bat "%~dp0..\dist\ds4hub.exe"
set BUILD_RC=%ERRORLEVEL%
set "DS4HUB_NOPAUSE=%DS4HUB_SAVED_NOPAUSE%"

if defined DS4HUB_NOPAUSE goto no_pause
set "DS4_CMDLINE=%CMDCMDLINE:"=%"
if "%DS4_CMDLINE%"=="%DS4_CMDLINE:/c=%" goto no_pause
echo.
if %BUILD_RC%==0 echo Done: dist\ds4hub.exe. Press any key to close this window.
if not %BUILD_RC%==0 echo Build failed - see the messages above. Press any key to close this window.
pause
:no_pause
exit /b %BUILD_RC%
