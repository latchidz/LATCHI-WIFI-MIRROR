#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
python3 "$ROOT/scripts/source_guard.py"
TESTS="${CM_BUILD_DIR:-$ROOT}/.local/regression-tests"
mkdir -p "$TESTS"
javac -encoding UTF-8 --release 11 -d "$TESTS" "$ROOT/android/app/src/main/java/dz/latchi/wifimirror/CaptureFlow.java" "$ROOT/android/app/src/main/java/dz/latchi/wifimirror/Wire.java" "$ROOT/tests/CaptureFlowTest.java" "$ROOT/tests/WireTest.java"
java -cp "$TESTS" CaptureFlowTest
java -cp "$TESTS" WireTest
: "${LWM_KEYSTORE_B64:?Encrypted Codemagic signing variable is required}"
: "${LWM_STORE_PASSWORD:?Encrypted Codemagic signing variable is required}"
: "${LWM_KEY_PASSWORD:?Encrypted Codemagic signing variable is required}"
SIGNING="${CM_BUILD_DIR:-$ROOT}/.local/signing"
mkdir -p "$SIGNING"; chmod 700 "$SIGNING"
export LWM_KEYSTORE_PATH="$SIGNING/latchi-wifi.jks"
trap 'rm -f "$LWM_KEYSTORE_PATH"' EXIT
python3 - <<'PY'
import os,base64
p=os.environ['LWM_KEYSTORE_PATH']
with open(p,'wb') as f:f.write(base64.b64decode(os.environ['LWM_KEYSTORE_B64'],validate=True))
os.chmod(p,0o600)
PY
GRADLE_VERSION=8.11.1
GRADLE_SHA256=f397b287023acdba1e9f6fc5ea72d22dd63669d59ed4a289a29b1a76eee151c6
TOOLS="${CM_BUILD_DIR:-$ROOT}/.local/tools"
mkdir -p "$TOOLS"
curl --fail --location --retry 2 --output "$TOOLS/gradle.zip" "https://services.gradle.org/distributions/gradle-$GRADLE_VERSION-bin.zip"
python3 - "$TOOLS/gradle.zip" "$GRADLE_SHA256" <<'PY'
import hashlib,sys
assert hashlib.sha256(open(sys.argv[1],'rb').read()).hexdigest()==sys.argv[2], 'Gradle checksum mismatch'
PY
unzip -q -o "$TOOLS/gradle.zip" -d "$TOOLS"
cd "$ROOT/android"
"$TOOLS/gradle-$GRADLE_VERSION/bin/gradle" --no-daemon lintRelease assembleRelease
APK="$ROOT/android/app/build/outputs/apk/release/app-release.apk"
test -f "$APK"
mkdir -p "$ROOT/artifacts"
cp "$APK" "$ROOT/artifacts/LATCHI-WiFi-Mirror-Android-v0.1.0-alpha2.apk"
python3 - "$ROOT/artifacts" <<'PY'
import pathlib,hashlib,sys
p=next(pathlib.Path(sys.argv[1]).glob('*.apk'))
(p.parent/'SHA256SUMS.txt').write_text(hashlib.sha256(p.read_bytes()).hexdigest()+'  '+p.name+'\n')
print('Signed Android APK:',p.name,'bytes:',p.stat().st_size)
PY
