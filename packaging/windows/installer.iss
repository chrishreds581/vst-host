; Build with: ISCC /DAppVersion=1.0.0 /DSourceExe="...\VST3 Host.exe" /DOutputDir=... installer.iss
#ifndef AppVersion
  #define AppVersion "1.0.0"
#endif

[Setup]
AppId={{6E1B3C52-7B0B-4B7E-9B38-5D7A3F2C9E41}
AppName=VST3 Host
AppVersion={#AppVersion}
AppPublisher=chrishreds581
AppPublisherURL=https://github.com/chrishreds581/vst-host
DefaultDirName={autopf}\VST3 Host
DefaultGroupName=VST3 Host
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.14393
PrivilegesRequired=admin
PrivilegesRequiredOverridesAllowed=dialog
OutputDir={#OutputDir}
OutputBaseFilename=VST3-Host-{#AppVersion}-Windows-x64-Setup
LicenseFile=..\..\LICENSE
SetupIconFile=icon.ico
UninstallDisplayIcon={app}\VST3 Host.exe
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
ChangesAssociations=yes
CloseApplications=yes

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; Flags: unchecked

[Files]
Source: "{#SourceExe}"; DestDir: "{app}"; DestName: "VST3 Host.exe"; Flags: ignoreversion
Source: "..\..\docs\INSTALL.md"; DestDir: "{app}"; DestName: "Instructions.txt"; Flags: ignoreversion
Source: "..\..\LICENSE"; DestDir: "{app}"; DestName: "License.txt"; Flags: ignoreversion

[Icons]
Name: "{group}\VST3 Host"; Filename: "{app}\VST3 Host.exe"
Name: "{autodesktop}\VST3 Host"; Filename: "{app}\VST3 Host.exe"; Tasks: desktopicon

[Registry]
Root: HKA; Subkey: "Software\Classes\.vsthost"; ValueType: string; ValueData: "VST3Host.Configuration"; Flags: uninsdeletevalue
Root: HKA; Subkey: "Software\Classes\VST3Host.Configuration"; ValueType: string; ValueData: "VST3 Host configuration"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\VST3Host.Configuration\shell\open\command"; ValueType: string; ValueData: """{app}\VST3 Host.exe"" ""%1"""

[Run]
Filename: "{app}\VST3 Host.exe"; Description: "Start VST3 Host"; Flags: nowait postinstall skipifsilent
