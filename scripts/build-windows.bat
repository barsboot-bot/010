@echo off
rem Builds dist\ds4hub.exe on Windows (Visual Studio C++ tools required, x64).
rem The actual compilation lives in app\build.bat; this wrapper only fixes the output path.
setlocal
set NoDefaultCurrentDirectoryInExePath=
cd /d "%~dp0.."
if not exist dist mkdir dist
call app\build.bat "%~dp0..\dist\ds4hub.exe" || exit /b 1
