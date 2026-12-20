; Inno Setup script for the Penwright Windows installer.
; Built by .github/workflows/windows.yml:
;   ISCC /DAppVersion=0.7.0 /DStageDir=...\stage /DOutputDir=...\installer /DLibreOfficeVersion=26.8.x penwright.iss
; stage\ holds bin\ (penwright.exe, Qt), share\ (dictionaries, icons) and libreoffice\ (the engine).

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef StageDir
  #define StageDir "..\..\stage"
#endif
#ifndef OutputDir
  #define OutputDir "..\..\installer"
#endif
#ifndef LibreOfficeVersion
  #define LibreOfficeVersion "bundled"
#endif

[Setup]
AppId={{6F1B0C2E-4C1D-4B8E-9A43-2E5B7A0D9C11}
AppName=Penwright
AppVersion={#AppVersion}
AppVerName=Penwright {#AppVersion}
AppPublisher=Penwright
AppComments=Word processor with a classic Word Pro layout, built on the LibreOffice {#LibreOfficeVersion} engine
DefaultDirName={autopf}\Penwright
DefaultGroupName=Penwright
DisableProgramGroupPage=yes
; Installs for everyone by default; people without admin rights can install just for themselves.
PrivilegesRequired=admin
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
LicenseFile={#StageDir}\LICENSE.txt
OutputDir={#OutputDir}
OutputBaseFilename=Penwright-{#AppVersion}-Setup
SetupIconFile=penwright.ico
UninstallDisplayIcon={app}\bin\penwright.exe
; The 32-bit compiler runs out of memory on ~800 MB with ultra64; compress in a separate
; (64-bit) process with the "max" preset instead.
Compression=lzma2/max
SolidCompression=yes
LZMAUseSeparateProcess=yes
WizardStyle=modern
ChangesAssociations=yes
CloseApplications=yes

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"
Name: "lwpassoc"; Description: "Open Lotus Word Pro files (.lwp) with Penwright"; GroupDescription: "File types:"

[Files]
Source: "{#StageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\Penwright"; Filename: "{app}\bin\penwright.exe"
Name: "{autoprograms}\Convert Word Pro Files"; Filename: "{app}\bin\penwright.exe"; Parameters: "--convert-dialog"; IconFilename: "{app}\bin\penwright.exe"
Name: "{autodesktop}\Penwright"; Filename: "{app}\bin\penwright.exe"; Tasks: desktopicon

[Registry]
; "Open with" for the document types Penwright reads, without taking them over.
Root: HKA; Subkey: "Software\Classes\Applications\penwright.exe"; ValueType: string; ValueName: "FriendlyAppName"; ValueData: "Penwright"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\Applications\penwright.exe\shell\open\command"; ValueType: string; ValueData: """{app}\bin\penwright.exe"" ""%1"""
Root: HKA; Subkey: "Software\Classes\Applications\penwright.exe\SupportedTypes"; ValueType: string; ValueName: ".lwp"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\penwright.exe\SupportedTypes"; ValueType: string; ValueName: ".odt"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\penwright.exe\SupportedTypes"; ValueType: string; ValueName: ".docx"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\penwright.exe\SupportedTypes"; ValueType: string; ValueName: ".doc"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\penwright.exe\SupportedTypes"; ValueType: string; ValueName: ".rtf"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Penwright.WordPro"; ValueType: string; ValueData: "Lotus Word Pro Document"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\Penwright.WordPro\DefaultIcon"; ValueType: string; ValueData: "{app}\bin\penwright.exe,0"
Root: HKA; Subkey: "Software\Classes\Penwright.WordPro\shell\open\command"; ValueType: string; ValueData: """{app}\bin\penwright.exe"" ""%1"""
Root: HKA; Subkey: "Software\Classes\.lwp\OpenWithProgids"; ValueType: string; ValueName: "Penwright.WordPro"; ValueData: ""; Flags: uninsdeletevalue
Root: HKA; Subkey: "Software\Classes\.lwp"; ValueType: string; ValueData: "Penwright.WordPro"; Flags: uninsdeletevalue; Tasks: lwpassoc
Root: HKA; Subkey: "Software\Classes\.odt\OpenWithProgids"; ValueType: string; ValueName: "Penwright.Document"; ValueData: ""; Flags: uninsdeletevalue
Root: HKA; Subkey: "Software\Classes\.docx\OpenWithProgids"; ValueType: string; ValueName: "Penwright.Document"; ValueData: ""; Flags: uninsdeletevalue
Root: HKA; Subkey: "Software\Classes\Penwright.Document"; ValueType: string; ValueData: "Document"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\Penwright.Document\DefaultIcon"; ValueType: string; ValueData: "{app}\bin\penwright.exe,0"
Root: HKA; Subkey: "Software\Classes\Penwright.Document\shell\open\command"; ValueType: string; ValueData: """{app}\bin\penwright.exe"" ""%1"""

[Run]
Filename: "{app}\bin\penwright.exe"; Description: "{cm:LaunchProgram,Penwright}"; Flags: nowait postinstall skipifsilent
