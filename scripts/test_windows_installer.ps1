param(
  [Parameter(Mandatory=$true)][string]$Setup,
  [Parameter(Mandatory=$true)][string]$PayloadDirectory,
  [Parameter(Mandatory=$true)][string]$Report,
  [Parameter(Mandatory=$true)][string]$PreviousSetup,
  [Parameter(Mandatory=$true)][ValidatePattern('^[0-9a-f]{64}$')][string]$PreviousReceiverSha256
)
$ErrorActionPreference='Stop'
function Assert-X64([string]$Path) {
  $Bytes=[IO.File]::ReadAllBytes($Path)
  if ($Bytes[0] -ne 77 -or $Bytes[1] -ne 90) { throw 'Expected native MZ executable, not a renamed archive' }
  $Offset=[BitConverter]::ToInt32($Bytes,0x3c)
  if ([BitConverter]::ToUInt32($Bytes,$Offset) -ne 0x4550 -or [BitConverter]::ToUInt16($Bytes,$Offset+4) -ne 0x8664) { throw 'Installer or receiver is not native x64' }
}
Assert-X64 $Setup
$Installed=Join-Path $env:RUNNER_TEMP 'WiFi Mirror installer smoke تثبيت'
$InstallLog=Join-Path $env:RUNNER_TEMP 'wifi-mirror-installer-smoke.log'
$InstallArguments='/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /SP- /TASKS="" /DIR="{0}" /LOG="{1}"' -f $Installed,$InstallLog
# Install the hash-pinned accepted alpha2 first, launch it and keep its daemon/
# state alive before installing the new presentation-only version over it.
Assert-X64 $PreviousSetup
$PreviousInstall=Start-Process -FilePath $PreviousSetup -ArgumentList $InstallArguments -PassThru -Wait
if ($PreviousInstall.ExitCode -ne 0) { throw 'Accepted alpha2 baseline install failed' }
$Receiver=Join-Path $Installed 'LATCHI-WiFi-Mirror.exe'
if ((Get-FileHash -LiteralPath $Receiver -Algorithm SHA256).Hash.ToLowerInvariant() -ne $PreviousReceiverSha256) { throw 'Previous installed receiver is not the exact owner-accepted alpha2' }
$PreviousApp=Start-Process -FilePath $Receiver -PassThru
try {
  $Deadline=(Get-Date).AddSeconds(20)
  do { Start-Sleep -Milliseconds 100; $PreviousApp.Refresh(); if ($PreviousApp.HasExited) { throw 'Accepted baseline exited before upgrade smoke' } } while ($PreviousApp.MainWindowHandle -eq 0 -and (Get-Date) -lt $Deadline)
  if ($PreviousApp.MainWindowHandle -eq 0) { throw 'Accepted baseline window did not appear' }
  $PreviousApp.CloseMainWindow() | Out-Null
  if (-not $PreviousApp.WaitForExit(20000) -or $PreviousApp.ExitCode -ne 0) { throw 'Accepted baseline did not close cleanly before upgrade' }
} finally { if (-not $PreviousApp.HasExited) { Stop-Process -Id $PreviousApp.Id -Force } }
$State=Join-Path $env:LOCALAPPDATA 'LATCHI\WiFiMirror'
New-Item -ItemType Directory -Force $State | Out-Null
$Sentinel=Join-Path $State 'installer-ci-preserve-test.txt'
[IO.File]::WriteAllText($Sentinel,'CI-only marker: upgrades and uninstaller must not delete app state.')
$KeyHashes=@{}
Get-ChildItem -LiteralPath (Join-Path $State 'android') -Recurse -File -ErrorAction SilentlyContinue | Where-Object { $_.Name -in @('adbkey','adbkey.pub') } | ForEach-Object { $Relative=[IO.Path]::GetRelativePath($State,$_.FullName);$KeyHashes[$Relative]=(Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash }
$Process=Start-Process -FilePath $Setup -ArgumentList $InstallArguments -PassThru -Wait
if ($Process.ExitCode -ne 0) { throw "Per-user install failed: $($Process.ExitCode)" }
$Count=0
Get-ChildItem -LiteralPath $PayloadDirectory -Recurse -File | ForEach-Object {
  $Relative=[IO.Path]::GetRelativePath($PayloadDirectory,$_.FullName)
  $Target=Join-Path $Installed $Relative
  if (-not (Test-Path -LiteralPath $Target)) { throw "Installed payload file missing: $Relative" }
  if ((Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash -ne (Get-FileHash -LiteralPath $Target -Algorithm SHA256).Hash) { throw "Installed bytes differ: $Relative" }
  $Count++
}
$Receiver=Join-Path $Installed 'LATCHI-WiFi-Mirror.exe'
Assert-X64 $Receiver
& (Join-Path $PSScriptRoot 'test_windows_ui.ps1') -Executable $Receiver
if ($LASTEXITCODE -ne 0) { throw 'Installed receiver UI smoke failed' }
if (-not (Test-Path -LiteralPath $Sentinel)) { throw 'Alpha2 -> alpha3 upgrade removed existing user state' }
foreach ($Name in $KeyHashes.Keys) { if ((Get-FileHash -LiteralPath (Join-Path $State $Name) -Algorithm SHA256).Hash -ne $KeyHashes[$Name]) { throw 'Upgrade changed existing ADB trust keys' } }
# The UI test deliberately leaves the private ADB daemon running. Reinstall the
# same verified payload to exercise safe app-specific update/shutdown behavior.
$Upgrade=Start-Process -FilePath $Setup -ArgumentList $InstallArguments -PassThru -Wait
if ($Upgrade.ExitCode -ne 0) { throw "In-place upgrade with private ADB running failed: $($Upgrade.ExitCode)" }
if ((Get-FileHash -LiteralPath $Receiver -Algorithm SHA256).Hash -ne (Get-FileHash -LiteralPath (Join-Path $PayloadDirectory 'LATCHI-WiFi-Mirror.exe') -Algorithm SHA256).Hash) { throw 'Upgrade altered the exact receiver' }
if (-not (Test-Path -LiteralPath $Sentinel)) { throw 'Upgrade removed app pairing-state sentinel' }
$Uninstaller=Join-Path $Installed 'unins000.exe'
Assert-X64 $Uninstaller
$Process=Start-Process -FilePath $Uninstaller -ArgumentList '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART' -PassThru -Wait
if ($Process.ExitCode -ne 0) { throw "Uninstall failed: $($Process.ExitCode)" }
if (Test-Path -LiteralPath $Receiver) { throw 'Uninstall left the receiver executable' }
if (Test-Path -LiteralPath (Join-Path $Installed 'tools\adb.exe')) { throw 'Uninstall left the running private ADB executable' }
if (-not (Test-Path -LiteralPath $Sentinel)) { throw 'Uninstall removed protected user state' }
foreach ($Name in $KeyHashes.Keys) { if ((Get-FileHash -LiteralPath (Join-Path $State $Name) -Algorithm SHA256).Hash -ne $KeyHashes[$Name]) { throw 'Uninstall changed existing ADB trust keys' } }
@{ status='PASS'; host='GitHub windows-2022 runner only'; installer_x64=$true; installed_receiver_x64=$true; uninstaller_x64=$true; payload_files_hashed=$Count; exact_payload_preserved=$true; unicode_install_path=$true; UI_window_fullscreen_restore_close='PASS'; previous_accepted_version='0.1.0-alpha2'; exact_previous_receiver_verified=$true; alpha2_to_alpha3_upgrade='PASS'; existing_trust_key_files_checked=$KeyHashes.Count; existing_trust_keys_preserved=if($KeyHashes.Count -gt 0){'PASS'}else{'No key files present on runner; not certified'}; in_place_upgrade_with_private_adb='PASS'; uninstall='PASS'; user_state_preserved=$true; Android_or_phone_tested=$false; Win8_runtime_tested=$false; Win81_runtime_tested=$false } | ConvertTo-Json | Out-File -LiteralPath $Report -Encoding utf8
Write-Host 'PASS installer: native x64 Setup/receiver/uninstaller, exact payload, Unicode path, installed UI, exact alpha2-to-alpha3 upgrade and uninstall preserving existing trust/state. No old-Windows/phone certification.'
