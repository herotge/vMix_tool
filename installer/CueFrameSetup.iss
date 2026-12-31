; CueFrame Virtual Camera — Inno Setup 6 Installer Script
; Produces a single distributable Windows installer: CueFrameSetup.exe
; Build with: ISCC.exe installer\CueFrameSetup.iss

#define MyAppName "CueFrame Virtual Camera"
#define MyAppVersion "1.0.0"
#define MyAppPublisher "CueFrame Broadcast"
#define MyCameraName "CueFrame Video Out"

[Setup]
AppId={{C4E9F1A2-7B3D-4E58-9A21-6D0F8E3B5C01}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppPublisher={#MyAppPublisher}
DefaultDirName={autopf}\CueFrame
DefaultGroupName=CueFrame
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
OutputDir=..\dist-installer
OutputBaseFilename=CueFrameSetup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern

[Files]
Source: "..\build\Release\CueFrameVirtualCam.ax"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\cueframe-config.json"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\host\Launch-CueFrame.bat"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autodesktop}\CueFrame Studio"; Filename: "{app}\Launch-CueFrame.bat"
Name: "{group}\CueFrame Studio"; Filename: "{app}\Launch-CueFrame.bat"

[Run]
Filename: "{sys}\regsvr32.exe"; Parameters: "/s ""{app}\CueFrameVirtualCam.ax"""; StatusMsg: "Registering DirectShow Camera for vMix..."; Flags: runhidden waituntilterminated

[UninstallRun]
Filename: "{sys}\regsvr32.exe"; Parameters: "/s /u ""{app}\CueFrameVirtualCam.ax"""; Flags: runhidden waituntilterminated; RunOnceId: "UnregCueFrameCam"

[Messages]
FinishedLabel=CueFrame Virtual Camera has been installed.%n%nRestart vMix and choose Add Input -> Camera -> {#MyCameraName}.
