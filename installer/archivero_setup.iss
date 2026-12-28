; Instalador de Archivero 2-Ádico v2.0.0 (Inno Setup)

#define MyAppName "Archivero 2-Ádico"
#define MyAppVersion "2.0.0"
#define MyAppPublisher "Levia Sefira Mendieta Noguez"
#define MyAppExeName "Archivero2Adico.exe"
#define MyAppAssocName "Archivo 2-Ádico"
#define MyAppAssocKeyLZ2 "Archivero2Adico.lz2"
#define MyAppAssocKeyLV2 "Archivero2Adico.lv2"

[Setup]
AppId={{E2110575-8899-49DC-8BF2-5765B962F80B}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppPublisher={#MyAppPublisher}
DefaultDirName={autopf}\{#MyAppName}
UninstallDisplayIcon={app}\{#MyAppExeName}
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
ChangesAssociations=yes
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
OutputDir=..\release
OutputBaseFilename=Archivero2Adico-v2.0.0-Setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern

[Languages]
Name: "spanish"; MessagesFile: "compiler:Languages\Spanish.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "..\dist\Archivero2Adico\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Registry]
; Asociación para .lz2 (formato v2 y v1)
Root: HKA; Subkey: "Software\Classes\.lz2\OpenWithProgids"; ValueType: string; ValueName: "{#MyAppAssocKeyLZ2}"; ValueData: ""; Flags: uninsdeletevalue
Root: HKA; Subkey: "Software\Classes\{#MyAppAssocKeyLZ2}"; ValueType: string; ValueName: ""; ValueData: "{#MyAppAssocName} (.lz2)"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\{#MyAppAssocKeyLZ2}\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\{#MyAppExeName},0"
Root: HKA; Subkey: "Software\Classes\{#MyAppAssocKeyLZ2}\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#MyAppExeName}"" ""%1"""

; Asociación para .lv2 (compatibilidad legacy)
Root: HKA; Subkey: "Software\Classes\.lv2\OpenWithProgids"; ValueType: string; ValueName: "{#MyAppAssocKeyLV2}"; ValueData: ""; Flags: uninsdeletevalue
Root: HKA; Subkey: "Software\Classes\{#MyAppAssocKeyLV2}"; ValueType: string; ValueName: ""; ValueData: "{#MyAppAssocName} Legacy (.lv2)"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\{#MyAppAssocKeyLV2}\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\{#MyAppExeName},0"
Root: HKA; Subkey: "Software\Classes\{#MyAppAssocKeyLV2}\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#MyAppExeName}"" ""%1"""

[Icons]
Name: "{autoprograms}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "{cm:LaunchProgram,{#StringChange(MyAppName, '&', '&&')}}"; Flags: nowait postinstall skipifsilent
