; Build the programs first (make OS=windows). The version is written in src\version.h only, so it has to be passed in:
;   ISCC /DAppVersion=X.Y.Z packaging\windows\installer.iss
#ifndef AppVersion
  #error Pass the version with /DAppVersion=
#endif

[Setup]
AppId={{8E9B7B32-4F55-4E6B-8D9A-2F6C5D7A4E01}
AppName=AsusDisplay
AppVersion={#AppVersion}
AppPublisher=Dipendra Kharal
AppPublisherURL=https://github.com/KharalDipendra/AsusDisplay
AppSupportURL=https://github.com/KharalDipendra/AsusDisplay/issues
DefaultDirName={autopf}\AsusDisplay
DefaultGroupName=AsusDisplay
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
LicenseFile=..\..\LICENSE
SetupIconFile=..\..\assets\icon.ico
UninstallDisplayIcon={app}\asusdisplay-gui.exe
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
CloseApplications=yes
RestartApplications=yes
OutputDir=..\..\dist
OutputBaseFilename=AsusDisplay-{#AppVersion}-Setup-x86_64

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; GroupDescription: "Additional options:"; Flags: unchecked
Name: "autostart"; Description: "Start AsusDisplay in the system tray when Windows starts"; GroupDescription: "Additional options:"; Flags: unchecked

[Files]
Source: "..\..\build\windows\asusdisplay-gui.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\..\build\windows\asusdisplay.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\..\README.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\..\LICENSE"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\AsusDisplay"; Filename: "{app}\asusdisplay-gui.exe"
Name: "{group}\Uninstall AsusDisplay"; Filename: "{uninstallexe}"
Name: "{autodesktop}\AsusDisplay"; Filename: "{app}\asusdisplay-gui.exe"; Tasks: desktopicon

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "AsusDisplay"; ValueData: """{app}\asusdisplay-gui.exe"" --tray"; Flags: uninsdeletevalue; Tasks: autostart

[Run]
Filename: "{app}\asusdisplay-gui.exe"; Description: "Launch AsusDisplay"; Flags: nowait postinstall skipifsilent
