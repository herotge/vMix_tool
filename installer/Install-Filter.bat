@echo off
setlocal
title Install CueFrame Virtual Camera

net session >nul 2>&1
if %errorlevel% neq 0 (
    echo [ERROR] Right-click Install-Filter.bat and select "Run as administrator".
    pause
    exit /b 1
)

set "AX_PATH=%~dp0..\build\Release\CueFrameVirtualCam.ax"
if not exist "%AX_PATH%" set "AX_PATH=%~dp0CueFrameVirtualCam.ax"
if not exist "%AX_PATH%" (
    echo [ERROR] CueFrameVirtualCam.ax not found yet.
    echo Run Build-And-Install.bat first to compile it with Visual Studio Build Tools.
    pause
    exit /b 1
)

if not exist "%ProgramFiles%\CueFrame" mkdir "%ProgramFiles%\CueFrame"
copy /Y "%AX_PATH%" "%ProgramFiles%\CueFrame\CueFrameVirtualCam.ax" >nul
regsvr32.exe /s "%ProgramFiles%\CueFrame\CueFrameVirtualCam.ax"

echo Installed "CueFrame Video Out" for vMix Camera input.
echo Restart vMix and click Add Input -^> Camera -^> "CueFrame Video Out".
pause
