[Setup]
AppName=STAGE Desktop Preview
AppVersion=0.2.0
DefaultDirName={localappdata}\Programs\STAGE Desktop Preview
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=dist
OutputBaseFilename=STAGE-Setup
UninstallDisplayIcon={app}\STAGE.exe
WizardStyle=modern
[Languages]
Name: "de"; MessagesFile: "compiler:Languages\German.isl"
[Files]
Source: "build\Release\STAGE.exe"; DestDir: "{app}"; Flags: ignoreversion
[Icons]
Name: "{autoprograms}\STAGE Desktop Preview"; Filename: "{app}\STAGE.exe"
Name: "{autodesktop}\STAGE Desktop Preview"; Filename: "{app}\STAGE.exe"
