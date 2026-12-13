#ifndef StageDir
  #error StageDir must point to the verified receiver payload
#endif
#ifndef InstallerOutputDir
  #error InstallerOutputDir must be set
#endif

[Setup]
AppId=LATCHI.WiFiMirror.Personal.x64
AppName=LATCHI Wi-Fi Mirror (Personal Alpha)
AppVersion=0.1.0-alpha1
AppVerName=LATCHI Wi-Fi Mirror 0.1.0-alpha1 (x64)
AppPublisher=LATCHI
VersionInfoVersion=0.1.0.1
VersionInfoDescription=LATCHI Wi-Fi Mirror personal x64 installer
SetupArchitecture=x64
ArchitecturesAllowed=x64os
ArchitecturesInstallIn64BitMode=x64os
MinVersion=6.2
PrivilegesRequired=lowest
DefaultDirName={localappdata}\Programs\LATCHI\WiFiMirror
DefaultGroupName=LATCHI Wi-Fi Mirror
DisableProgramGroupPage=yes
DisableWelcomePage=no
DisableReadyPage=no
AllowNoIcons=yes
UsePreviousAppDir=yes
UninstallDisplayName=LATCHI Wi-Fi Mirror (Personal Alpha, x64)
UninstallDisplayIcon={app}\LATCHI-WiFi-Mirror.exe
AppMutex=Local\LATCHIWiFiMirror.v1
CloseApplications=no
RestartApplications=no
SetupIconFile=..\desktop\mirror.ico
WizardStyle=modern
InfoBeforeFile=INSTALLER-README-AR.txt
Compression=lzma2/fast
LZMAUseSeparateProcess=no
LZMADictionarySize=8192
SolidCompression=yes
DiskSpanning=no
OutputDir={#InstallerOutputDir}
OutputBaseFilename=LATCHI-WiFi-Mirror-Windows-x64-v0.1.0-alpha1-Setup

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; Flags: unchecked

[Files]
Source: "{#StageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\LATCHI Wi-Fi Mirror"; Filename: "{app}\LATCHI-WiFi-Mirror.exe"; WorkingDir: "{app}"
Name: "{group}\Readme (Arabic)"; Filename: "{app}\INSTALLER-README-AR.txt"
Name: "{autodesktop}\LATCHI Wi-Fi Mirror"; Filename: "{app}\LATCHI-WiFi-Mirror.exe"; WorkingDir: "{app}"; Tasks: desktopicon

[UninstallRun]
; Stop ONLY this application's private loopback server. Never touch the default 5037 server.
Filename: "{app}\tools\adb.exe"; Parameters: "-H 127.0.0.1 -P 15379 kill-server"; Flags: runhidden waituntilterminated skipifdoesntexist; RunOnceId: "StopPrivateWiFiMirrorAdb"

; No auto-launch, firewall rules, drivers, OS updates, pairing revocation or user-data deletion.
; App-specific pairing keys and preferences remain outside {app} after uninstall.
