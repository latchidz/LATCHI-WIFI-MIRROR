#ifndef StageDir
  #error StageDir must point to the verified receiver payload
#endif
#ifndef ExistingAdbSha256
  #error ExistingAdbSha256 must pin the already-verified official helper
#endif
#ifndef InstallerOutputDir
  #error InstallerOutputDir must be set
#endif

[Setup]
AppId=LATCHI.WiFiMirror.Personal.x64
AppName=LATCHI Wi-Fi Mirror (Personal Alpha)
AppVersion=0.1.0-alpha3
AppVerName=LATCHI Wi-Fi Mirror 0.1.0-alpha3 (x64)
AppPublisher=LATCHI
VersionInfoVersion=0.1.0.3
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
OutputBaseFilename=LATCHI-WiFi-Mirror-Windows-x64-v0.1.0-alpha3-Setup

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

[Code]
function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  ExistingAdb: String;
  ExitCode: Integer;
begin
  Result := '';
  ExistingAdb := ExpandConstant('{app}\tools\adb.exe');
  if FileExists(ExistingAdb) then
  begin
    { Never execute an arbitrary binary from a chosen existing directory. }
    if CompareText(GetSHA256OfFile(ExistingAdb), '{#ExistingAdbSha256}') <> 0 then
    begin
      Result := 'Existing tools/adb.exe differs from the pinned official helper. Close this app and choose a clean application install directory; user pairing data stays outside it.';
      Exit;
    end;
    { Receiver mutex is checked separately. Stop only our private server so an
      alpha1/alpha2 -> alpha3 update can replace locked, identical official helpers. }
    Exec(ExistingAdb, '-H 127.0.0.1 -P 15379 kill-server', ExtractFileDir(ExistingAdb), SW_HIDE, ewWaitUntilTerminated, ExitCode);
    Sleep(250);
  end;
end;
