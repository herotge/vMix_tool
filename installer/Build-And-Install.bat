@echo off
setlocal enabledelayedexpansion
title CueFrame DirectShow Camera Builder & Installer

echo ========================================================
echo  CueFrame Virtual Camera (vMix DirectShow) Installer
echo  Target Camera Name : CueFrame Video Out
echo  Default Format     : 1920x1080 @ 30 fps (NV12)
echo ========================================================
echo.

:: Require Administrator privileges
net session >nul 2>&1
if %errorlevel% neq 0 (
    echo [ERROR] Please right-click Build-And-Install.bat and choose "Run as administrator".
    pause
    exit /b 1
)

set "SCRIPT_DIR=%~dp0"
set "ROOT_DIR=%SCRIPT_DIR%.."
set "SRC_DIR=%ROOT_DIR%\CueFrameVirtualCam"
set "BUILD_DIR=%ROOT_DIR%\build"

where cmake >nul 2>&1
if %errorlevel% neq 0 (
    echo [ERROR] CMake was not found in PATH.
    echo Install Visual Studio 2022 Build Tools (Desktop development with C++) and CMake:
    echo   winget install Microsoft.VisualStudio.2022.BuildTools
    echo   winget install Kitware.CMake
    pause
    exit /b 1
)

echo [1/4] Configuring x64 Release build...
cmake -S "%SRC_DIR%" -B "%BUILD_DIR%" -A x64
if %errorlevel% neq 0 (
    echo [ERROR] CMake configuration failed.
    pause
    exit /b 1
)

echo [2/4] Compiling CueFrameVirtualCam.ax ...
cmake --build "%BUILD_DIR%" --config Release
if %errorlevel% neq 0 (
    echo [ERROR] Build failed. Verify Visual Studio C++ SDK is installed.
    pause
    exit /b 1
)

set "AX_FILE=%BUILD_DIR%\Release\CueFrameVirtualCam.ax"
if not exist "%AX_FILE%" (
    echo [ERROR] Expected output not found: %AX_FILE%
    pause
    exit /b 1
)

echo [3/4] Installing files to %ProgramFiles%\CueFrame ...
if not exist "%ProgramFiles%\CueFrame" mkdir "%ProgramFiles%\CueFrame"
copy /Y "%AX_FILE%" "%ProgramFiles%\CueFrame\CueFrameVirtualCam.ax" >nul
copy /Y "%ROOT_DIR%\cueframe-config.json" "%ProgramFiles%\CueFrame\cueframe-config.json" >nul
copy /Y "%ROOT_DIR%\host\Launch-CueFrame.bat" "%ProgramFiles%\CueFrame\Launch-CueFrame.bat" >nul

echo [4/4] Registering DirectShow Camera filter for vMix...
regsvr32.exe /s "%ProgramFiles%\CueFrame\CueFrameVirtualCam.ax"
if %errorlevel% neq 0 (
    echo [ERROR] regsvr32 registration failed.
    pause
    exit /b 1
)

:: Optional: compile standalone CueFrameSetup.exe if Inno Setup 6 is installed
if exist "%ProgramFiles(x86)%\Inno Setup 6\ISCC.exe" (
    echo.
    echo [BONUS] Found Inno Setup 6 — compiling CueFrameSetup.exe installer...
    "%ProgramFiles(x86)%\Inno Setup 6\ISCC.exe" "%SCRIPT_DIR%CueFrameSetup.iss"
)

echo.
echo [SUCCESS] "CueFrame Video Out" is now registered in Windows DirectShow!
echo Open vMix -^> Add Input -^> Camera -^> select "CueFrame Video Out"
echo Choose 1920x1080, 30 fps, NV12.
echo.
pause
