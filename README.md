# LATCHI Wi-Fi Mirror — Desktop 0.1.0-alpha3

Native Windows x64 presentation update. **Keep the accepted Android 0.1.0-alpha2 APK. No Android reinstall/update is required for this desktop version.**

## What changes on the computer

- Original native Win32 dark interface, teal accents, grouped pairing/session controls, status and keyboard-focus/hover feedback. No browser runtime, bundled web fonts, large image assets or new animation timer.
- **F11:** borderless video across the entire monitor. Fullscreen **stretches the entire phone image by default**, without cropping; proportions may intentionally change to fill a differently shaped display.
- Use the display-mode button under the video to choose full stretch or original aspect. **Ctrl + Shift + F11** switches that preference while fullscreen. **Esc** restores the prior normal/maximized window. The preference is remembered locally.
- Windowed video always uses original-aspect fit. Mouse/touch coordinates use the same destination geometry as both D3D11 and GDI rendering.
- No streaming-engine, Android, codec, bitrate, queue, timing, audio, authorization or wire-protocol change. This is not a claim of a newly measured latency/FPS improvement.

## Install / update

Use the native x64 `Setup.exe`, close the running receiver first, and install over alpha2. The installer keeps pairing keys/preferences outside the application directory. It does not autostart the app, install drivers/OS updates, alter firewall rules or revoke trust. Windows publisher signing is not available. Do not disable security protection or download random DLLs.

The owner's current test computer is Windows10 and the owner reports excellent alpha2 functionality/speed. The original build target remains Windows8.0+ Intel/AMD x64; modern CI and owner Windows10 testimony do not certify Windows8/8.1 or every phone/network/game. N/KN editions may need the official Media Feature Pack; Google's ADB helper may need the official Universal CRT on older Windows.

## Connection and privacy

- Same private Wi-Fi LAN only; no account, internet relay, subscription or cloud recording. WAN Internet throughput does not determine local Wi-Fi latency.
- Keep the existing trusted phone. If first-time pairing is needed, use official Android11+ **Wireless debugging** QR or the official six-digit code. Scan QR inside Android's debugging settings, not an ordinary camera.
- Pairing and main connection ports are different. The optional explicit private IPv4 endpoints avoid relying on mDNS, not router/firewall isolation. No legacy unauthenticated `adb tcpip 5555` mode.
- Official ADB owns TLS and trust; the private desktop daemon binds only to loopback on port15379. The Android APK uses shell-authorized abstract Unix-domain sockets, not an open LAN streaming port.
- Capture needs explicit full-display MediaProjection consent for each new session. Pairing alone never starts capture. A visible Android notification offers Stop. No root, ROM changes, microphone source, protected-content/call capture guarantee or permission bypass.
- Diagnostics are a local copyable summary, excluding pairing codes, QR secrets, session tokens, serials and ADB keys. Nothing is uploaded automatically. Revoke authorization with **Forget** in the phone's Wireless debugging settings.

## Verification and limits

The Windows job checks 43 exact accepted engine/Android files plus seven protected worker/decoder/input/pairing blocks, protocol and 10000 display cases, synthetic NV12-to-GDI pixels, optional available D3D11, real packaged ADB startup, native UI layout/fullscreen/preferences/dialog secrecy, x64 imports, exact install hashes, a real alpha2-to-alpha3 upgrade, same-version reinstall and state-preserving uninstall. These automated gates are not a physical phone/GPU/network or old-OS certification.

Coordinator protocol remains **v2**, compatible with accepted Android alpha2. The first-presented-frame acknowledgment is not continuous FPS/latency telemetry. No shared audio/video presentation clock has been added; source capture policies, Wi-Fi conditions, decoder capabilities and controller/game support still apply.

## Layout

`android/`: unchanged framework-only Java sender and authorized input helper. `desktop/`: native Win32 / MF / D3D11 / WASAPI receiver. `common/`, `tests/`: bounded wire protocol, selectable display geometry and regressions. Android builds only on Codemagic; desktop builds manually on a standard GitHub Windows runner.

Implementation remains private. No credentials/signing keys, operational notes or recordings belong in this repository. Other Mirror/Original, Hub, ROOFA and game projects are unchanged.
