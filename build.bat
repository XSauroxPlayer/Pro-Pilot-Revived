@echo off
rem Builds wrapper\build\out\Release\dinput.dll (32-bit) and copies it, with the default ProPilotRevived.ini, into
rem game\Flight\ (made by tools\build.py). Needs Visual Studio 2022 with the C++ desktop tools.
setlocal
set "CMAKE=%ProgramFiles%\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
if not exist "%CMAKE%" set CMAKE=cmake
cd /d "%~dp0"
if not exist wrapper\build\CMakeCache.txt (
    "%CMAKE%" -S wrapper -B wrapper\build -A Win32 || exit /b 1
)
"%CMAKE%" --build wrapper\build --config Release -- /m /v:minimal || exit /b 1
if exist game\Flight\Flight.exe (
    copy /y wrapper\build\out\Release\dinput.dll game\Flight\ >nul
    if not exist game\Flight\ProPilotRevived.ini copy /y wrapper\ProPilotRevived.ini game\Flight\ >nul
    echo game\Flight\dinput.dll updated
) else (
    echo game\ not built yet: run python tools\build.py
)
