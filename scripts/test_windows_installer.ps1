param(
  [Parameter(Mandatory=$true)][string]$Setup,
  [Parameter(Mandatory=$true)][string]$PayloadDirectory,
  [Parameter(Mandatory=$true)][string]$Report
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
$State=Join-Path $env:LOCALAPPDATA 'LATCHI\WiFiMirror'
New-Item -ItemType Directory -Force $State | Out-Null
$Sentinel=Join-Path $State 'installer-ci-preserve-test.txt'
[IO.File]::WriteAllText($Sentinel,'CI-only marker: uninstaller must not delete app state.')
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
@{ status='PASS'; host='GitHub windows-2022 runner only'; installer_x64=$true; installed_receiver_x64=$true; uninstaller_x64=$true; payload_files_hashed=$Count; exact_payload_preserved=$true; unicode_install_path=$true; UI_window_fullscreen_restore_close='PASS'; in_place_upgrade_with_private_adb='PASS'; uninstall='PASS'; user_state_preserved=$true; Android_or_phone_tested=$false; Win8_runtime_tested=$false; Win81_runtime_tested=$false } | ConvertTo-Json | Out-File -LiteralPath $Report -Encoding utf8
Write-Host 'PASS installer: native x64 Setup/receiver/uninstaller, exact payload, Unicode path, installed UI and uninstall preserving user state. No old-Windows/phone certification.'
