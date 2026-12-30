[Setup]
AppName=KO FX
AppVersion=0.1.0
DefaultDirName={commoncf64}\VST3
DisableDirPage=no
DirExistsWarning=no
UninstallFilesDir={commonpf64}\KO FX
ArchitecturesAllowed=x64
ArchitecturesInstallIn64BitMode=x64
PrivilegesRequired=admin
OutputDir=..\dist
OutputBaseFilename=KO_FX_Setup
[Files]
Source: "..\build\KOFX_artefacts\Release\VST3\KO FX.vst3\*"; DestDir: "{app}\KO FX.vst3"; Flags: recursesubdirs ignoreversion
Source: "..\LEEME.md"; DestDir: "{commonpf64}\KO FX"
