# CueFrame — Complete DirectShow Virtual Camera & Installer Kit (for vMix)

This package contains the complete Windows C++20 DirectShow Virtual Camera filter source code, build scripts, **Inno Setup installer (`CueFrameSetup.iss`)**, and your live CueFrame studio configuration.

Once built and installed on Windows 10/11 (x64), **`CueFrame Video Out`** appears directly inside **vMix -> Add Input -> Camera** — with **no OBS and no FFmpeg required**.

## Configured Output
- **vMix Camera Name**: `CueFrame Video Out`
- **Resolution & Rate**: `1920x1080 @ 30 fps`
- **Pixel Format**: `NV12` (`Rec.709`)
- **Audio Endpoint Hint**: `CueFrame Audio Out` (48000 Hz, Stereo, 0 ms delay)

## Folder Contents
- `CueFrameVirtualCam/CueFrameVirtualCam.h` — DirectShow filter header & shared memory contract
- `CueFrameVirtualCam/CueFrameVirtualCam.cpp` — Full C++20 COM DirectShow camera filter (zero BaseClasses, zero OBS/FFmpeg)
- `CueFrameVirtualCam/CueFrameVirtualCam.def` — DLL export definitions for `regsvr32`
- `CueFrameVirtualCam/CMakeLists.txt` — CMake x64 build script outputting `CueFrameVirtualCam.ax`
- `installer/Build-And-Install.bat` — **One-click build, install & DirectShow register script**
- `installer/CueFrameSetup.iss` — **Inno Setup 6 script to produce standalone `CueFrameSetup.exe`**
- `installer/Install-Filter.bat` — Double-click installer once `.ax` is built
- `installer/Uninstall-Filter.bat` — Clean unregister & removal script
- `host/Launch-CueFrame.bat` — GPU-accelerated borderless CueFrame launcher (Edge/Chrome)
- `cueframe-config.json` — Your exported studio profile and saved broadcast sources

## How to Get the Real `CueFrameSetup.exe` Installer

### Option A — Build `CueFrameSetup.exe` in the Cloud (No Visual Studio Needed)
1. Extract this ZIP and push the files to a new GitHub repository (public or private).
2. Open the **Actions** tab on GitHub — the included workflow (`.github/workflows/build-windows-exe.yml`) runs automatically on Microsoft's `windows-latest` runner.
3. When it finishes (~1–2 minutes), download **`CueFrameSetup-Windows-x64`** from the Artifacts section and extract **`CueFrameSetup.exe`**.
4. Run `CueFrameSetup.exe` as Administrator on your Windows PC.

### Option B — Build & Install Locally on Windows 10/11
1. Extract this ZIP archive to a folder (e.g., `C:\CueFrameKit`).
2. Make sure Visual Studio Build Tools (C++ workload) and CMake are installed:
   ```cmd
   winget install Microsoft.VisualStudio.2022.BuildTools
   winget install Kitware.CMake
   ```
   *(Optional)* To generate a standalone `CueFrameSetup.exe` installer file for other PCs:
   ```cmd
   winget install JRSoftware.InnoSetup
   ```
3. Right-click **`installer\Build-And-Install.bat`** and choose **Run as administrator**.
   - It compiles `CueFrameVirtualCam.ax`, copies it to `C:\Program Files\CueFrame`, and registers it in Windows DirectShow.
   - If Inno Setup 6 is installed, it also creates `dist-installer\CueFrameSetup.exe`.

## Adding It in vMix (Camera Option)
1. Open **vMix** (restart vMix if it was already open).
2. Click **Add Input** -> **Camera**.
3. Under **Camera**, select **`CueFrame Video Out`**.
4. Set **Resolution** to `1920x1080`, **Frame Rate** to `30`, and **Video Format** to `NV12`.
5. Click **OK**. You will immediately see the live calibrated CueFrame 1080p signal inside vMix.

## Feeding Live Browser Frames into the Camera Filter
The DirectShow filter listens on Windows Named Shared Memory `Local\CueFrameVideoFrame_v1` using the exact `CueFrameSharedHeader` struct inside `CueFrameVirtualCam.h`. When no producer is attached, it renders the built-in Rec.709 SMPTE test signal so you can confirm the vMix camera input immediately.
