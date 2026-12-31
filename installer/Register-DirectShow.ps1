# CueFrame Native DirectShow Registration Helper (Windows 10/11 x64)
# Registers CueFrameVirtualCam.ax directly under Video Input Devices so vMix -> Camera lists it.

param(
    [ValidateSet("Install", "Uninstall", "Status")]
    [string]$Action = "Install",
    [string]$FilterDll = "$PSScriptRoot\..\build\Release\CueFrameVirtualCam.ax"
)

$ErrorActionPreference = "Stop"

function Assert-Admin {
    $identity = [Security.Principal.WindowsIdentity]::GetCurrent()
    $principal = New-Object Security.Principal.WindowsPrincipal($identity)
    if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
        throw "Administrator privileges are required to register DirectShow COM filters."
    }
}

$VideoDevice = "CueFrame Video Out"
$AudioDevice = "CueFrame Audio Out"
$TargetProfile = "1920x1080 @ 30 fps (NV12, Rec.709)"

Write-Host "CueFrame DirectShow Camera Manager" -ForegroundColor Cyan
Write-Host "Camera Name  : $VideoDevice ($TargetProfile)"
Write-Host "Audio Hint   : $AudioDevice (48000 Hz, 2 ch, delay 0 ms)"
Write-Host ""

switch ($Action) {
    "Install" {
        Assert-Admin
        if (-not (Test-Path $FilterDll)) {
            $fallback = Join-Path "$env:ProgramFiles\CueFrame" "CueFrameVirtualCam.ax"
            if (Test-Path $fallback) { $FilterDll = $fallback }
            else { throw "Filter binary not found: $FilterDll. Run installer\Build-And-Install.bat first." }
        }
        Write-Host "Registering $FilterDll ..."
        Start-Process -FilePath "regsvr32.exe" -ArgumentList "/s", "`"$FilterDll`"" -Wait -NoNewWindow
        Write-Host "Done! Restart vMix -> Add Input -> Camera -> select '$VideoDevice'." -ForegroundColor Green
    }
    "Uninstall" {
        Assert-Admin
        $installed = Join-Path "$env:ProgramFiles\CueFrame" "CueFrameVirtualCam.ax"
        $target = if (Test-Path $installed) { $installed } else { $FilterDll }
        if (Test-Path $target) {
            Start-Process -FilePath "regsvr32.exe" -ArgumentList "/s", "/u", "`"$target`"" -Wait -NoNewWindow
            Write-Host "Unregistered $target" -ForegroundColor Yellow
        } else {
            Write-Host "Filter binary not found."
        }
    }
    "Status" {
        $regPath = "HKLM:\SOFTWARE\Classes\CLSID\{860BB310-5D01-11d0-BD3B-00A0C911CE86}\Instance"
        $found = $false
        if (Test-Path $regPath) {
            Get-ChildItem $regPath | ForEach-Object {
                $props = Get-ItemProperty $_.PSPath -ErrorAction SilentlyContinue
                if ($props.FriendlyName -like "*CueFrame*" -or $props.FriendlyName -eq $VideoDevice) {
                    Write-Host "FOUND in vMix Camera list: $($props.FriendlyName)" -ForegroundColor Green
                    $found = $true
                }
            }
        }
        if (-not $found) {
            Write-Host "Not registered yet. Run installer\Build-And-Install.bat as Administrator." -ForegroundColor Yellow
        }
    }
}
