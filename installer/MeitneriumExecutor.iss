#define AppName "Meitnerium Executor"
#define AppVersion "1.1"
#define AppExe "MeitneriumExecutor.exe"

[Setup]
AppId={{9E70D243-3CC6-4CE2-A8B6-9A44BA5611C9}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher=Meitnerium
DefaultDirName={autopf}\Meitnerium Executor
DefaultGroupName=Meitnerium Executor
DisableProgramGroupPage=yes
OutputDir=..\build\installer
OutputBaseFilename=MeitneriumExecutor-Setup
SetupIconFile=..\assets\app.ico
UninstallDisplayIcon={app}\{#AppExe}
ArchitecturesAllowed=x64
ArchitecturesInstallIn64BitMode=x64
PrivilegesRequired=admin
WizardStyle=modern
Compression=lzma2/ultra64
SolidCompression=yes
CloseApplications=yes
RestartApplications=no
Uninstallable=yes
VersionInfoVersion=1.1.0.0
VersionInfoCompany=Meitnerium
VersionInfoDescription=Meitnerium Executor Setup
VersionInfoProductName=Meitnerium Executor

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; GroupDescription: "Additional shortcuts:"; Flags: unchecked

[Files]
Source: "..\build\app\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\Meitnerium Executor"; Filename: "{app}\{#AppExe}"
Name: "{autodesktop}\Meitnerium Executor"; Filename: "{app}\{#AppExe}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#AppExe}"; Description: "Launch Meitnerium Executor"; Flags: postinstall nowait skipifsilent
