; Inno Setup script of the Windows installer; release.yml gives the four values below.
#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef SourceRoot
  #define SourceRoot "..\.."
#endif
#ifndef BundleDir
  #define BundleDir "..\..\dist\scantailor-universal"
#endif
#ifndef OutputDir
  #define OutputDir "."
#endif

[Setup]
; The AppId must stay the same in all versions, so that a new version replaces the old one.
AppId={{AD098EC3-C057-48C6-A199-F9C4E3004A6C}
AppName=ScanTailor Universal
AppVersion={#AppVersion}
AppVerName=ScanTailor Universal {#AppVersion}
AppPublisher=ImageProcessing-ElectronicPublications
AppPublisherURL=https://github.com/ImageProcessing-ElectronicPublications/scantailor-universal
AppSupportURL=https://github.com/ImageProcessing-ElectronicPublications/scantailor-universal/issues
; The user installs the program without administrator rights, in the user profile.
PrivilegesRequired=lowest
DefaultDirName={autopf}\ScanTailor Universal
DefaultGroupName=ScanTailor Universal
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
LicenseFile={#SourceRoot}\LICENSE
SetupIconFile={#SourceRoot}\src\app\resources\win32\icon.ico
UninstallDisplayIcon={app}\scantailor-universal.exe
OutputDir={#OutputDir}
OutputBaseFilename=scantailor-universal-{#AppVersion}-windows-x64-setup
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "russian"; MessagesFile: "compiler:Languages\Russian.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#BundleDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\ScanTailor Universal"; Filename: "{app}\scantailor-universal.exe"
Name: "{group}\{cm:UninstallProgram,ScanTailor Universal}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\ScanTailor Universal"; Filename: "{app}\scantailor-universal.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\scantailor-universal.exe"; Description: "{cm:LaunchProgram,ScanTailor Universal}"; Flags: nowait postinstall skipifsilent
