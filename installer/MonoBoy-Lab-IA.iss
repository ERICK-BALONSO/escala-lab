; Paquete OPCIONAL de IA para MonoBoy-Lab (separar la voz y las pistas)
; Demucs de Meta (MIT) + ONNX Runtime de Microsoft (MIT) + Dettato de KobiMusic (Apache-2.0)
#ifndef MyAppVersion
  #define MyAppVersion "1.1.0"
#endif

[Setup]
AppId={{8E2A4C61-7B3D-4F9E-A1C2-3D4E5F6A7B82}
AppName=MonoBoy-Lab IA (separar voz)
AppVersion={#MyAppVersion}
AppPublisher=MonoBoy
DefaultDirName={commonappdata}\MonoBoy-Lab\IA
DisableDirPage=yes
DisableProgramGroupPage=yes
OutputDir=..\build\installer
OutputBaseFilename=MonoBoy-Lab-IA-Opcional-{#MyAppVersion}
SetupIconFile=..\Assets\icon.ico
Compression=lzma2/max
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
WizardStyle=modern
UninstallDisplayName=MonoBoy-Lab IA (separar voz)

[Languages]
Name: "spanish"; MessagesFile: "compiler:Languages\Spanish.isl"

[Files]
Source: "..\build\IA\*"; DestDir: "{commonappdata}\MonoBoy-Lab\IA"; Flags: ignoreversion recursesubdirs
Source: "..\build\IA-MIDI\*"; DestDir: "{commonappdata}\MonoBoy-Lab\IA"; Flags: ignoreversion

[Messages]
spanish.WelcomeLabel2=Esto agrega la IA a MonoBoy-Lab para separar la voz, la bateria, el bajo y la melodia de tus canciones, y para sacar el MIDI de la cancion completa.%n%nEs opcional: MonoBoy-Lab funciona sin esto. Instala primero MonoBoy-Lab.
spanish.FinishedLabel=Listo. Abre MonoBoy-Lab: en el lector de canciones ya aparecen "Separar pistas con IA" y "Sacar MIDI de toda la cancion".
