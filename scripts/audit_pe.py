#!/usr/bin/env python3
"""Conservative import gates, NOT Win8 runtime certification."""
import sys, json, hashlib
from pathlib import Path
import pefile
root=Path(sys.argv[1]); rows=[]
for p in sorted(root.rglob('*')):
    if p.suffix.lower() not in ('.exe','.dll'): continue
    pe=pefile.PE(str(p)); libs={}
    for kind in ('DIRECTORY_ENTRY_IMPORT','DIRECTORY_ENTRY_DELAY_IMPORT'):
        for entry in getattr(pe,kind,[]):
            libs.setdefault(entry.dll.decode().lower(),[]).extend(x.name.decode() if x.name else '#'+str(x.ordinal) for x in entry.imports)
    main=p.name=='LATCHI-WiFi-Mirror.exe'
    if main and pe.FILE_HEADER.Machine!=0x8664:raise SystemExit('Receiver is not x64')
    version=(pe.OPTIONAL_HEADER.MajorSubsystemVersion,pe.OPTIONAL_HEADER.MinorSubsystemVersion)
    if main and version>(6,2):raise SystemExit('Receiver declares a newer subsystem than Win8')
    # New API imports that would make a pre-Win10 static load fail. Broader runtime testing remains mandatory.
    bad={'GetDpiForWindow','GetSystemMetricsForDpi','AdjustWindowRectExForDpi','SetThreadDescription','SetThreadDpiAwarenessContext','GetDpiForSystem','CreateDXGIFactory2','GetSystemTimePreciseAsFileTime2','WaitOnAddress2'}
    found=bad.intersection(x for v in libs.values() for x in v)
    if found:raise SystemExit(f'{p.name}: unsupported static imports {sorted(found)}')
    rows.append({'file':str(p.relative_to(root)),'bytes':p.stat().st_size,'sha256':hashlib.sha256(p.read_bytes()).hexdigest(),'machine':hex(pe.FILE_HEADER.Machine),'subsystem':list(version),'imports':libs})
if not any(x['file']=='LATCHI-WiFi-Mirror.exe' for x in rows):raise SystemExit('Main executable missing')
report={'status':'PASS_STATIC_GATES_ONLY','runtime_Windows8_tested':False,'runtime_Windows81_tested':False,'note':'Official Google ADB is an external x86 helper on the x64 OS; there is no x86 receiver build. UCRT/firmware/network/real-GPU behavior not certified.','binaries':rows}
(root/'pe-compatibility-audit.json').write_text(json.dumps(report,indent=2)+'\n')
print(f'PASS static PE gates: {len(rows)} files. Old-Windows runtime NOT certified.')
