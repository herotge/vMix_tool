@echo off
setlocal
title CueFrame Broadcast Window

:: Launches CueFrame in a clean, borderless GPU-accelerated Chromium app window
set "APP_URL=https://ais-dev-472zfg7my6qesi64b4emoh-985165676527.asia-southeast1.run.app"
set "FLAGS=--app=%APP_URL% --window-size=1920,1080 --enable-gpu-rasterization --enable-zero-copy --autoplay-policy=no-user-gesture-required --disable-background-timer-throttling --disable-renderer-backgrounding"

where msedge >nul 2>&1
if %errorlevel% equ 0 (
    start "" msedge %FLAGS%
    exit /b 0
)

if exist "%ProgramFiles(x86)%\Microsoft\Edge\Application\msedge.exe" (
    start "" "%ProgramFiles(x86)%\Microsoft\Edge\Application\msedge.exe" %FLAGS%
    exit /b 0
)

if exist "%ProgramFiles%\Google\Chrome\Application\chrome.exe" (
    start "" "%ProgramFiles%\Google\Chrome\Application\chrome.exe" %FLAGS%
    exit /b 0
)

start "" "%APP_URL%"
