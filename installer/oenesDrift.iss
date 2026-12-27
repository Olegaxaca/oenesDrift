; Установщик oenes Drift (Inno Setup)
[Setup]
AppId={{B7E4C1A9-2F63-4D58-9A0E-6C1D8F35B274}
AppName=oenes Drift
AppVersion=0.4.1 beta
AppPublisher=oenes
DefaultDirName={autopf}\oenes Drift
DisableDirPage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\dist
OutputBaseFilename=oenesDrift-0.4.1-beta-Setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern

[Languages]
Name: "ru"; MessagesFile: "compiler:Languages\Russian.isl"; InfoBeforeFile: "info-ru.txt"
Name: "en"; MessagesFile: "compiler:Default.isl"; InfoBeforeFile: "info-en.txt"

[Files]
Source: "..\build\VST3\Release\oenesDrift.vst3\*"; DestDir: "{commoncf64}\VST3\oenesDrift.vst3"; Flags: recursesubdirs ignoreversion
Source: "..\..\vst3sdk\LICENSE.txt"; DestDir: "{app}"; DestName: "VST3-SDK-LICENSE.txt"
Source: "..\..\vst3sdk\vstgui4\LICENSE"; DestDir: "{app}"; DestName: "VSTGUI-LICENSE.txt"
