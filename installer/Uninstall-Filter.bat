@echo off
setlocal
title Uninstall CueFrame Virtual Camera

net session >nul 2>&1
if %errorlevel% neq 0 (
    echo [ERROR] Right-click Uninstall-Filter.bat and select "Run as administrator".
    pause
    exit /b 1
)

if exist "%ProgramFiles%\CueFrame\CueFrameVirtualCam.ax" (
    regsvr32.exe /s /u "%ProgramFiles%\CueFrame\CueFrameVirtualCam.ax"
    del /F /Q "%ProgramFiles%\CueFrame\CueFrameVirtualCam.ax"
    echo Unregistered and removed CueFrameVirtualCam.ax.
) else (
    echo CueFrameVirtualCam.ax is not currently installed in %ProgramFiles%\CueFrame.
)

pause
