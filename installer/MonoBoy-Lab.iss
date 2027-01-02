; Instalador de MonoBoy-Lab (Inno Setup 6)
#ifndef MyAppVersion
  #define MyAppVersion "0.17.0"
#endif

[Setup]
AppId={{6B1C2E7A-4F3D-4B8E-9C1A-5D2E7F0B3A11}
AppName=MonoBoy-Lab
AppVersion={#MyAppVersion}
AppPublisher=MonoBoy
DefaultDirName={autopf}\MonoBoy-Lab
DefaultGroupName=MonoBoy-Lab
DisableProgramGroupPage=yes
OutputDir=..\build\installer
OutputBaseFilename=MonoBoy-Lab-Instalador-{#MyAppVersion}
SetupIconFile=..\Assets\icon.ico
UninstallDisplayIcon={app}\MonoBoy-Lab.exe
Compression=lzma2/max
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
WizardStyle=modern
; si FL Studio esta abierto (usando el plugin), el instalador lo detecta y pide cerrarlo
CloseApplications=force
RestartApplications=no

[Languages]
Name: "spanish"; MessagesFile: "compiler:Languages\Spanish.isl"

[Tasks]
Name: "desktopicon"; Description: "Crear acceso directo en el escritorio (version sin FL Studio)"; GroupDescription: "Accesos directos:"

[Files]
; Plugin VST3 para FL Studio
Source: "..\build\EscalaLab_artefacts\Release\VST3\MonoBoy-Lab.vst3\*"; DestDir: "{commoncf64}\VST3\MonoBoy-Lab.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs
; Version que se abre sola (sin FL)
Source: "..\build\EscalaLab_artefacts\Release\Standalone\MonoBoy-Lab.exe"; DestDir: "{app}"; Flags: ignoreversion

[InstallDelete]
; Quita la version vieja (Escala Lab) si existe
Type: filesandordirs; Name: "{commoncf64}\VST3\Escala Lab.vst3"

[Icons]
Name: "{group}\MonoBoy-Lab"; Filename: "{app}\MonoBoy-Lab.exe"
Name: "{autodesktop}\MonoBoy-Lab"; Filename: "{app}\MonoBoy-Lab.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\MonoBoy-Lab.exe"; Description: "Abrir MonoBoy-Lab ahora"; Flags: postinstall nowait skipifsilent

[Messages]
spanish.FinishedLabel=Listo. Abre FL Studio, ve a Options > Manage plugins > Find installed plugins, y agrega MonoBoy-Lab en el Channel Rack.
