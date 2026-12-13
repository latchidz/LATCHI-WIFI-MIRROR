#!/usr/bin/env python3
"""Prove alpha3 is presentation-only relative to the owner-accepted engine."""
from pathlib import Path
import argparse
import hashlib
import json

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument('--report', type=Path)
args = parser.parse_args()
manifest = json.loads((root / 'tests/desktop_engine_baseline.json').read_text(encoding='utf-8'))
errors = []
for item in manifest['files']:
    data = (root / item['path']).read_bytes()
    # Git may materialize text as CRLF on Windows; compare exact Git source lines.
    if Path(item['path']).suffix != '.ico':
        data = data.replace(b'\r\n', b'\n')
    if hashlib.sha256(data).hexdigest() != item['sha256']:
        errors.append('Accepted engine/Android file changed: ' + item['path'])
for item in manifest['ranges']:
    text = (root / item['path']).read_text(encoding='utf-8')
    try:
        start = text.index(item['start'])
        end = text.index(item['end'], start) if item['end'] else len(text)
        if item['include_end']:
            end += len(item['end'])
        digest = hashlib.sha256(text[start:end].encode('utf-8')).hexdigest()
        if digest != item['sha256']:
            errors.append('Accepted engine/input block changed: ' + item['label'])
    except ValueError:
        errors.append('Protected block marker missing: ' + item['label'])
video = (root / 'desktop/video.cpp').read_text(encoding='utf-8').split('void Decoder::outputType()')[0]
if video.count('presentation_rect(') != 3 or 'fit(' in video:
    errors.append('Input viewport, GDI and D3D11 must share the same selectable presentation geometry')
main = (root / 'desktop/main.cpp').read_text(encoding='utf-8')
if main.count('SetTimer(') != 1 or 'SetTimer(dialog,1,500,nullptr)' not in main:
    errors.append('No new UI repaint/animation timer; retain only the existing QR expiry timer')
config = json.loads((root / 'packaging/installer-source.json').read_text(encoding='utf-8'))
if config['release_version'] != '0.1.0-alpha3':
    errors.append('Wrong new desktop release version')
for path in ('desktop/app.rc', 'scripts/build_windows.ps1', 'scripts/build_installer.ps1',
             'packaging/wifi-mirror.iss', '.github/workflows/windows.yml', '.github/workflows/installer.yml'):
    if 'alpha3' not in (root / path).read_text(encoding='utf-8'):
        errors.append('Desktop version not updated consistently: ' + path)
report = {
    'status': 'FAIL' if errors else 'PASS',
    'accepted_engine_source': manifest['accepted_private_source'],
    'exact_unchanged_files': len(manifest['files']),
    'checkout_text_line_endings': 'Normalize only CRLF to LF; binary icon compared byte-for-byte',
    'exact_unchanged_engine_input_pairing_blocks': len(manifest['ranges']),
    'android': 'Unchanged accepted alpha2 source/build/signing configuration; no build triggered',
    'coordinator_and_media_wire': 'Unchanged version 2',
    'codec_audio_transport_timing': 'Unchanged',
    'presentation_geometry': 'Shared by input, D3D11 and GDI',
    'ui': 'Event-driven native Win32; no added animation timer',
    'hardware_or_performance_certification': False,
    'errors': errors,
}
if args.report:
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
print(json.dumps(report, indent=2))
raise SystemExit(bool(errors))
