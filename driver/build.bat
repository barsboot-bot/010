@echo off
rem Builds the DS4Vhid UMDF 2.0 virtual gamepad driver and the padctl test tool.
rem Needs: Visual Studio C++ tools (Build Tools is enough) + WDK for Windows 11,
rem installed as a Visual Studio component. See driver\README.md.
rem Outputs: dist\DS4Vhid.dll, dist\DS4Vhid.inf, dist\DS4Vhid.cat, dist\padctl.exe
rem Double-click friendly: the window waits for a key (opt out: DS4HUB_NOPAUSE=1).
setlocal
set NoDefaultCurrentDirectoryInExePath=
cd /d "%~dp0"
set BUILD_RC=0
if not exist dist mkdir dist

rem Find MSBuild through vswhere (same approach as app\build.bat finds cl).
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "VSDIR="
if exist "%VSWHERE%" for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR goto no_vs
if not exist "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" goto no_vs
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul || goto no_vs
where msbuild >nul 2>nul || goto no_vs

msbuild ds4vhid.vcxproj /nologo /m /p:Configuration=Release /p:Platform=x64 || goto fail
where cl >nul 2>nul || goto fail
cl /nologo /O2 /W3 /utf-8 /D_CRT_SECURE_NO_WARNINGS /Iinc tools\padctl.c /Fo:build\padctl.obj /Fe:dist\padctl.exe /link /SUBSYSTEM:CONSOLE hid.lib setupapi.lib || goto fail

echo.
echo Built dist\DS4Vhid.dll, dist\DS4Vhid.inf, dist\DS4Vhid.cat and dist\padctl.exe
goto finish

:no_vs
echo.
echo ERROR: Visual Studio with C++ tools (or WDK) was not found.
echo Install Visual Studio Build Tools with "Desktop development with C++"
echo and the Windows Driver Kit (WDK): https://learn.microsoft.com/windows-hardware/drivers/download-the-wdk
set BUILD_RC=1
goto finish

:fail
echo.
echo BUILD FAILED - see the compiler/linker messages above.
set BUILD_RC=1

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
