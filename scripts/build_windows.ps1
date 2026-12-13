$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
Set-Location $Root
python scripts/source_guard.py
if ($LASTEXITCODE -ne 0) { throw 'Source guard failed' }
python scripts/desktop_presentation_guard.py --report artifacts/desktop-scope-verification.json
if ($LASTEXITCODE -ne 0) { throw 'Accepted engine/Android must remain unchanged in this presentation-only release' }
$Vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$Vs = & $Vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $Vs) { throw 'Visual Studio C++ toolchain missing' }
$Tools = Get-ChildItem "$Vs\VC\Tools\MSVC" -Directory
# Do not use the VS2026/v14.50+ runtime which has a newer OS minimum.
$Pinned = $Tools | Where-Object { $_.Name -like '14.29.*' } | Sort-Object Name -Descending | Select-Object -First 1
if ($Pinned) { $Toolset = "v142,version=$($Pinned.Name)" }
else {
  $Pinned = $Tools | Where-Object { $_.Name -match '^14\.(3\d|4[0-4])\.' } | Sort-Object Name -Descending | Select-Object -First 1
  if (-not $Pinned) { throw 'No legacy-target-capable v142/v143 <=14.44 toolchain; do not silently raise Win8 minimum' }
  $Toolset = "v143,version=$($Pinned.Name)"
}
Write-Host "Selected toolset: $Toolset (compile setting, not Win8 certification)"
cmake -S . -B native-build -G 'Visual Studio 17 2022' -A x64 -T $Toolset
if ($LASTEXITCODE -ne 0) { throw 'CMake configuration failed' }
cmake --build native-build --config Release --parallel 2
if ($LASTEXITCODE -ne 0) { throw 'Native Windows compilation failed' }
ctest --test-dir native-build -C Release --output-on-failure
$NativeTestExit=$LASTEXITCODE
if (Test-Path 'native-build\Testing\Temporary\LastTest.log') { Copy-Item 'native-build\Testing\Temporary\LastTest.log' 'artifacts\native-tests.log' }
if ($NativeTestExit -ne 0) { throw 'Native protocol/display/rendering tests failed' }
$Stage = Join-Path $Root 'artifacts\LATCHI-WiFi-Mirror-Windows-x64-v0.1.0-alpha3'
New-Item -ItemType Directory -Force "$Stage\tools" | Out-Null
Copy-Item native-build\Release\LATCHI-WiFi-Mirror.exe "$Stage\LATCHI-WiFi-Mirror.exe"
Copy-Item README-AR.md,README.md,THIRD-PARTY-NOTICES.txt $Stage
Copy-Item -Recurse docs "$Stage\docs"
$Archive = Join-Path $env:RUNNER_TEMP 'latchi-platform-tools-37.0.1.zip'
Invoke-WebRequest 'https://dl.google.com/android/repository/platform-tools_r37.0.1-win.zip' -OutFile $Archive
$Expected = '45f4d63113e895ebde0c90f194099a4676b6ac653bd28d54314a9e022bbc1a99'
if ((Get-FileHash $Archive -Algorithm SHA256).Hash.ToLowerInvariant() -ne $Expected) { throw 'Official ADB archive checksum mismatch' }
$Extract = Join-Path $env:RUNNER_TEMP 'latchi-pinned-platform-tools'
Expand-Archive -Path $Archive -DestinationPath $Extract -Force
Copy-Item "$Extract\platform-tools\adb.exe","$Extract\platform-tools\AdbWinApi.dll","$Extract\platform-tools\AdbWinUsbApi.dll","$Extract\platform-tools\NOTICE.txt","$Extract\platform-tools\source.properties" "$Stage\tools"
# Receiver uses /MT. The official external ADB helper uses Windows UCRT.
# No installation/modification of the user's OS or security settings is performed.
python -m pip install --disable-pip-version-check pefile==2024.8.26
python scripts/audit_pe.py $Stage
if ($LASTEXITCODE -ne 0) { throw 'PE audit failed' }
$Source = git rev-parse HEAD
@{ source=$Source; version='0.1.0-alpha3'; receiver_arch='x64'; toolset=$Toolset; sdk='runner-selected'; Win8_runtime_tested=$false; Win81_runtime_tested=$false; phase='desktop-presentation-only-not-new-device-certified'; accepted_engine_source='9bc220cd358e3d9a76690a6312a833b61674487e'; compatible_android_version='0.1.0-alpha2'; coordinator_version=2; fullscreen_default='STRETCH'; windowed_display='FIT'; engine_scope_guard='PASS' } | ConvertTo-Json | Out-File "$Stage\BUILD-PROVENANCE.json" -Encoding utf8
$ProbeState=Join-Path $env:RUNNER_TEMP 'latchi-adb-startup-regression'
New-Item -ItemType Directory -Force $ProbeState | Out-Null
& (Join-Path $Root 'native-build\Release\adb-startup-tests.exe') (Join-Path $Stage 'tools\adb.exe') $ProbeState
if ($LASTEXITCODE -ne 0) { throw 'Packaged ADB startup regression failed; inspect sanitized output above, never bypass this gate' }
& "$PSScriptRoot\test_windows_ui.ps1" -Executable "$Stage\LATCHI-WiFi-Mirror.exe" -ReportDirectory (Join-Path $Root 'artifacts\ui-evidence')
if ($LASTEXITCODE -ne 0) { throw 'Native Windows UI smoke failed' }
$Zip = "$Stage.zip"
Compress-Archive -Path "$Stage\*" -DestinationPath $Zip -Force
$Hash=(Get-FileHash $Zip -Algorithm SHA256).Hash.ToLowerInvariant()
"$Hash  $([IO.Path]::GetFileName($Zip))" | Out-File 'artifacts\SHA256SUMS-Windows.txt' -Encoding ascii
Write-Host "Windows package bytes: $((Get-Item $Zip).Length)"

# One native job builds and verifies the repaired receiver, then wraps those exact
# bytes in Setup.exe; no second receiver compilation or duplicate CI run.
& "$PSScriptRoot\build_installer.ps1" -SourceDirectory (Join-Path $Root 'artifacts') -PayloadSha256 $Hash -ReceiverSourceCommit $Source -ReceiverRunId $env:GITHUB_RUN_ID
if ($LASTEXITCODE -ne 0) { throw 'Verified alpha3 installer build failed' }
