#!/usr/bin/env python3
"""Repository-local static gates. Operational credentials/notes are outside this tree."""
from pathlib import Path
import re, json, sys
root=Path(__file__).resolve().parents[1]
errors=[]
# No source credentials, private keys, generated APKs or unrelated operational notes.
patterns=[r'gh[pousr]_[A-Za-z0-9]{20,}',r'github_pat_[A-Za-z0-9_]{20,}',r'-----BEGIN (?:RSA |OPENSSH |EC )?PRIVATE KEY-----']
for p in root.rglob('*'):
    if not p.is_file() or any(x in p.parts for x in ('.git','build','.gradle','node_modules')):continue
    if p.suffix.lower() in {'.jks','.keystore','.apk','.aab','.exe','.dll','.zip'}: errors.append(f'Forbidden generated/secret file: {p.relative_to(root)}');continue
    try:text=p.read_text(encoding='utf-8')
    except UnicodeError:continue
    for pattern in patterns:
        if re.search(pattern,text):errors.append(f'Credential/private key pattern: {p.relative_to(root)}')
manifest=(root/'android/app/src/main/AndroidManifest.xml').read_text(encoding='utf-8')
for forbidden in ('android.permission.INTERNET','SYSTEM_ALERT_WINDOW','BIND_ACCESSIBILITY_SERVICE','WRITE_SECURE_SETTINGS','android.permission.CAMERA'):
    if forbidden in manifest:errors.append('Unexpected permission: '+forbidden)
for required in ('FOREGROUND_SERVICE_MEDIA_PROJECTION','foregroundServiceType="mediaProjection"','android:exported="false"'):
    if required not in manifest:errors.append('Missing capture boundary: '+required)
android='\n'.join(p.read_text(encoding='utf-8') for p in (root/'android/app/src/main/java').rglob('*.java'))
if 'new ServerSocket(' in android:errors.append('Unexpected Android LAN listener')
if android.count('projection.createVirtualDisplay(')!=1:errors.append('Projection must have one createVirtualDisplay site')
if 'getUid()==2000' not in android:errors.append('Missing AF_UNIX shell credential gate')
for required in ('createConfigForDefaultDisplay','START_NOT_STICKY','AudioPlaybackCaptureConfiguration'):
    if required not in android:errors.append('Missing lifecycle requirement: '+required)
for workflow in (root/'.github/workflows').glob('*.yml'):
    text=workflow.read_text(encoding='utf-8')
    if 'windows-2022' not in text or 'workflow_dispatch:' not in text:errors.append('Windows CI must be manual standard runner')
    if re.search(r'^\s+(push|pull_request):',text,re.M):errors.append('Unapproved automatic CI trigger')
installer=root/'packaging/wifi-mirror.iss'
if installer.exists():
    text=installer.read_text(encoding='utf-8-sig')
    for requirement in ('SetupArchitecture=x64','ArchitecturesAllowed=x64os','MinVersion=6.2','PrivilegesRequired=lowest'):
        if requirement not in text:errors.append('Installer boundary missing: '+requirement)
    for forbidden in ('[UninstallDelete]','[Registry]','[Run]'):
        if forbidden in text:errors.append('Unexpected installer side effects: '+forbidden)
    if 'Parameters: "-H 127.0.0.1 -P 15379 kill-server"' not in text:errors.append('Uninstall must target only the private ADB server')
# Alpha2 must ship both pairing methods and matching coordinator versions.
main=(root/'desktop/main.cpp').read_text(encoding='utf-8')
resources=(root/'desktop/pairing.rc').read_text(encoding='utf-8')
for required in ('IDD_PAIR_CODE','IDD_QR_PAIR','IDD_DIRECT_CONNECT','IDD_DIAGNOSTICS'):
    if required not in resources or required not in main:errors.append('Missing pairing/diagnostic UI: '+required)
if 'probeAdbTls(' not in (root/'desktop/adb.cpp').read_text(encoding='utf-8'):errors.append('Manual endpoints must pass TLS preflight')
if 'coordinator_.integer(4)' not in (root/'desktop/session.cpp').read_text(encoding='utf-8'):errors.append('Missing first-presented-frame acknowledgment')
if 'kVersion = 2' not in (root/'common/protocol.hpp').read_text(encoding='utf-8') or 'VERSION=2' not in (root/'android/app/src/main/java/dz/latchi/wifimirror/Wire.java').read_text(encoding='utf-8'):errors.append('Coordinator version mismatch')
if 'mac_mini_m2' not in (root/'codemagic.yaml').read_text(encoding='utf-8'):errors.append('Android must use the personal included M2 runner')
if 'L"tcp:localhost:15379"' not in (root/'desktop/adb.cpp').read_text(encoding='utf-8'):errors.append('Private ADB cold-start requires localhost socket syntax, not numeric remote-host syntax')
if errors:
    print('\n'.join(errors));sys.exit(1)
print(json.dumps({'status':'PASS','checks':'source secret scan, Android permissions/one projection, local credential gates, manual native CI'},indent=2))
