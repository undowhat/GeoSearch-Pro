; Geo Search Native Minimal Installer (Inno Setup 6)
; Consumes only Release GeoSearchNative.exe + sealed geosearch.dll (< 1.0 MB unpacked)

#define MyAppName "Geo Search"
#define MyAppVersion "0.8.0"
#define MyAppPublisher "Geo Search Team"
#define MyAppExeName "GeoSearchNative.exe"
#define MyAppIcon "..\src\App.ico"
#define MyBuildDir "..\build"

[Setup]
AppId={{9F8A4C2E-3B7D-4E12-A8B9-5C6D7E8F9012}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppPublisher={#MyAppPublisher}
DefaultDirName={autopf}\GeoSearch
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
OutputDir=..\dist
OutputBaseFilename=GeoSearchNative_Setup_v{#MyAppVersion}_x64
SetupIconFile={#MyAppIcon}
UninstallDisplayIcon={app}\{#MyAppExeName}
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
DisableWelcomePage=no

[Languages]
Name: "chinesesimp"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: checkedonce

[Files]
Source: "{#MyBuildDir}\GeoSearchNative.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#MyBuildDir}\geosearch.dll"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{group}\{cm:UninstallProgram,{#MyAppName}}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "{cm:LaunchProgram,{#StringChange(MyAppName, '&', '&&')}}"; Flags: nowait postinstall skipifsilent
