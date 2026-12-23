#!/usr/bin/env bash
# Build the LATCHI Wi-Fi Mirror Linux receiver .deb (x86_64/amd64).
set -euo pipefail
cd "$(dirname "$0")"
VERSION="${1:-0.2.3}"
ROOT="$(mktemp -d)"
trap 'rm -rf "$ROOT"' EXIT
mkdir -p "$ROOT/DEBIAN" "$ROOT/usr/bin" "$ROOT/usr/share/latchi-wifi-mirror" "$ROOT/usr/share/applications" \
         "$ROOT/usr/share/icons/hicolor/scalable/apps" "$ROOT/usr/share/doc/latchi-wifi-mirror"
install -m 0755 latchi-wifi-mirror.py "$ROOT/usr/bin/latchi-wifi-mirror"
for i in 1 2 3; do install -m 0644 assets/splash$i.jpg "$ROOT/usr/share/latchi-wifi-mirror/splash$i.jpg"; done
cat > "$ROOT/DEBIAN/control" <<EOF
Package: latchi-wifi-mirror
Version: $VERSION
Section: video
Priority: optional
Architecture: amd64
Depends: python3 (>= 3.8), adb, ffmpeg, pulseaudio-utils, python3-gi, gir1.2-gtk-3.0
Maintainer: LATCHI STUDIO
Description: LATCHI Wi-Fi Mirror receiver for Linux
 Mirrors the phone screen to this computer over USB cable (preferred
 automatically) or wireless ADB, at the phone's native resolution with
 vivid Super-AMOLED-style color. Audio plays through the system default
 output, so an HDMI TV selected as default receives the sound.
EOF
cat > "$ROOT/usr/share/applications/latchi-wifi-mirror.desktop" <<'EOF'
[Desktop Entry]
Type=Application
Name=LATCHI Wi-Fi Mirror
Comment=Mirror phone screen over USB cable or Wi-Fi
Exec=latchi-wifi-mirror
Icon=latchi-wifi-mirror
Terminal=false
Categories=AudioVideo;Video;
EOF
cat > "$ROOT/usr/share/icons/hicolor/scalable/apps/latchi-wifi-mirror.svg" <<'EOF'
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 48 48">
  <rect width="48" height="48" rx="9" fill="#111B2E"/>
  <path fill="#45DFC1" d="M8,11h24v4h-20v18h20v4h-24z"/>
  <path fill="#FFFFFF" d="M27,19h13v22h-13z"/>
  <path fill="#111B2E" d="M30,22h7v15h-7z"/>
</svg>
EOF
cat > "$ROOT/usr/share/doc/latchi-wifi-mirror/README.txt" <<'EOF'
LATCHI Wi-Fi Mirror — Linux receiver
1. Install the phone app update, open it and start capture.
2. Connect the phone by USB cable (USB debugging on) — preferred
   automatically — or pair wireless debugging.
3. Launch "LATCHI Wi-Fi Mirror" from the app menu (or: latchi-wifi-mirror).
Audio goes to the system default output: select the HDMI TV as default
output and the sound moves to the TV, even mid-session.
Options: --no-vivid disables vivid color; --serial <id> picks a device.
EOF
chmod 0755 "$ROOT" "$ROOT/DEBIAN"
find "$ROOT" -type d -exec chmod 0755 {} +
OUT="${2:-latchi-wifi-mirror_${VERSION}_amd64.deb}"
dpkg-deb --build --root-owner-group "$ROOT" "$OUT"
echo "built $OUT"
