param(
  [Parameter(Mandatory=$true)][string]$SourceDirectory,
  [Parameter(Mandatory=$true)][ValidatePattern('^[0-9a-f]{64}$')][string]$PayloadSha256,
  [Parameter(Mandatory=$true)][ValidatePattern('^[0-9a-f]{40}$')][string]$ReceiverSourceCommit,
  [Parameter(Mandatory=$true)][ValidatePattern('^[0-9]+$')][string]$ReceiverRunId
)
$ErrorActionPreference='Stop'
$Root=Split-Path -Parent $PSScriptRoot
Set-Location $Root
$Config=Get-Content (Join-Path $Root 'packaging\installer-source.json') -Raw -Encoding utf8 | ConvertFrom-Json
$Payload=Join-Path $SourceDirectory $Config.payload_file
if (-not (Test-Path -LiteralPath $Payload)) { throw 'Explicitly verified alpha3 receiver ZIP is missing' }
if ((Get-FileHash -LiteralPath $Payload -Algorithm SHA256).Hash.ToLowerInvariant() -ne $PayloadSha256) { throw 'Receiver ZIP is not the exact verified candidate' }
$Stage=Join-Path $env:RUNNER_TEMP 'wifi-mirror-setup-payload'
New-Item -ItemType Directory -Force $Stage | Out-Null
Expand-Archive -LiteralPath $Payload -DestinationPath $Stage -Force
$Original=Get-Content (Join-Path $Stage 'BUILD-PROVENANCE.json') -Raw -Encoding utf8 | ConvertFrom-Json
if ($Original.source -ne $ReceiverSourceCommit -or $Original.version -ne $Config.release_version) { throw 'Receiver source/version provenance mismatch; never relabel an older receiver' }
foreach ($Name in @('LATCHI-WiFi-Mirror.exe','tools\adb.exe','tools\AdbWinApi.dll','tools\AdbWinUsbApi.dll','tools\NOTICE.txt')) {
  if (-not (Test-Path -LiteralPath (Join-Path $Stage $Name))) { throw "Required payload file missing: $Name" }
}
$InstallerCompiler=Join-Path $env:RUNNER_TEMP 'wifi-mirror-inno-compiler.exe'
Invoke-WebRequest -Uri $Config.compiler_url -OutFile $InstallerCompiler
if ((Get-FileHash -LiteralPath $InstallerCompiler -Algorithm SHA256).Hash.ToLowerInvariant() -ne $Config.compiler_sha256) { throw 'Pinned official installer compiler checksum mismatch' }
$CompilerHome=Join-Path $env:RUNNER_TEMP 'wifi-mirror-inno-compiler'
$CompilerInstall=Start-Process -FilePath $InstallerCompiler -ArgumentList ('/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /SP- /TASKS="" /DIR="{0}"' -f $CompilerHome) -Wait -PassThru
if ($CompilerInstall.ExitCode -ne 0) { throw 'Installer compiler setup failed on CI runner' }
$Iscc=Join-Path $CompilerHome 'ISCC.exe'
if (-not (Test-Path -LiteralPath $Iscc)) { throw 'Pinned compiler executable not found' }
$Out=Join-Path $Root 'artifacts'
New-Item -ItemType Directory -Force $Out | Out-Null
Copy-Item -LiteralPath (Join-Path $Root 'packaging\INSTALLER-README-AR.txt') -Destination $Stage
$Licenses=Join-Path $Stage 'licenses'
New-Item -ItemType Directory -Force $Licenses | Out-Null
Copy-Item -LiteralPath (Join-Path $CompilerHome 'License.txt') -Destination (Join-Path $Licenses 'INNO-SETUP-LICENSE.txt')
$ExistingAdbHash=(Get-FileHash -LiteralPath (Join-Path $Stage 'tools\adb.exe') -Algorithm SHA256).Hash.ToLowerInvariant()
$Source=git rev-parse HEAD
$Provenance=@{ kind='installer-wrapper-only'; version=$Config.release_version; installer_source=$Source; receiver_source=$ReceiverSourceCommit; receiver_ci_run=$ReceiverRunId; exact_receiver_zip_sha256=$PayloadSha256; official_adb_sha256=$ExistingAdbHash; inno_version=$Config.compiler_version; inno_download_sha256=$Config.compiler_sha256; installer_arch='native x64'; receiver_arch='x64'; scope='per-user, no elevation required by default, no Android rebuild'; Win8_runtime_tested=$false; Win81_runtime_tested=$false; av_synchronization_complete=$false; accepted_android_version='0.1.0-alpha2'; coordinator_version=2; desktop_presentation_only=$true }
$Provenance | ConvertTo-Json | Out-File (Join-Path $Stage 'INSTALLER-PROVENANCE.json') -Encoding utf8
$Provenance | ConvertTo-Json | Out-File (Join-Path $Out 'INSTALLER-PROVENANCE.json') -Encoding utf8
& $Iscc "/DExistingAdbSha256=$ExistingAdbHash" "/DStageDir=$Stage" "/DInstallerOutputDir=$Out" (Join-Path $Root 'packaging\wifi-mirror.iss')
if ($LASTEXITCODE -ne 0) { throw 'Native x64 installer compilation failed' }
$Setup=Join-Path $Out 'LATCHI-WiFi-Mirror-Windows-x64-v0.1.0-alpha3-Setup.exe'
if (-not (Test-Path -LiteralPath $Setup)) { throw 'Compiled Setup.exe missing' }
# Test a real alpha2 -> alpha3 update using only the exact owner-accepted old installer.
$PreviousSetup=Join-Path $env:RUNNER_TEMP 'wifi-mirror-previous-accepted-setup.exe'
Invoke-WebRequest -Uri $Config.previous_accepted_desktop.setup_url -OutFile $PreviousSetup
if ((Get-FileHash -LiteralPath $PreviousSetup -Algorithm SHA256).Hash.ToLowerInvariant() -ne $Config.previous_accepted_desktop.setup_sha256) { throw 'Accepted prior installer checksum mismatch' }
& (Join-Path $PSScriptRoot 'test_windows_installer.ps1') -Setup $Setup -PayloadDirectory $Stage -PreviousSetup $PreviousSetup -PreviousReceiverSha256 $Config.previous_accepted_desktop.receiver_sha256 -Report (Join-Path $Out 'installer-smoke.json')
if ($LASTEXITCODE -ne 0) { throw 'Install/launch/uninstall smoke failed' }
$Hash=(Get-FileHash -LiteralPath $Setup -Algorithm SHA256).Hash.ToLowerInvariant()
"$Hash  $([IO.Path]::GetFileName($Setup))" | Out-File (Join-Path $Out 'SHA256SUMS-Setup.txt') -Encoding ascii
Write-Host "PASS complete native-x64 Setup.exe, bytes $((Get-Item -LiteralPath $Setup).Length). Win8/8.1 real runtime remains untested."
