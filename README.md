# LATCHI Wi-Fi Mirror

Personal Android sender + native Windows x64 receiver. **Early development, not a certified or finished mirroring application.**

## Scope

- Same Wi-Fi LAN only; no account, internet relay, subscription or cloud recording.
- Android 10+ screen + capturable playback audio, with explicit full-display MediaProjection consent and a visible foreground-service stop action.
- User-approved **official Android 11+ Wireless debugging / TLS pairing** for PC control and encrypted transport. First authorization uses a QR, not a typed pairing code; mDNS discovers endpoints. Reconnect only to a previously authorized phone. Android settings and router/firewall policy still apply.
- Native Windows receiver targeting **Windows 8.0+ x64**, including the owner's Windows 8.1 x64 test computer. Compiler settings and static import checks are not runtime certification.
- Fit-to-window/fullscreen preserves the whole image. No automatic crop/stretch, fake HDR, frame generation or modifications to older Mirror projects.

## Privacy and permission model

The APK listens on **abstract Unix-domain sockets**, not on an open LAN streaming port. ADB forwards these through the phone's user-authorized TLS connection. Android socket peers must be the shell UID. Capture authorization remains separate from debugging authorization; pairing alone never starts capture. No microphone source, root, ROM modifications, legacy unauthenticated `adb tcpip 5555`, capture-policy bypass or accessibility-service impersonation.

`RECORD_AUDIO` is required by Android's playback-capture API. Source apps may forbid capturing audio or protected screen content. Screen lock, force-stop, process death and Android's stop controls end the capture; the app does not bypass these restrictions.

## Layout

- `android/`: small framework-only Java Android sender and an isolated shell-authorized input helper.
- `desktop/`: native Win32 / Media Foundation / Direct3D 11 / WASAPI x64 receiver and QR pairing UI.
- `common/`, `tests/`: bounded, versioned wire protocol and deterministic tests.
- `docs/`: security, architecture, compatibility and honest test matrix.
- `codemagic.yaml`: Android builds **only on Codemagic**, free personal macOS M2 allocation, no automatic build triggers.
- `.github/workflows/windows.yml`: desktop builds **only on standard GitHub Actions**, manually dispatched, bounded duration.

No credentials, signing keys, local operational notes or user recordings belong in this repository. Nothing changes the source/history/releases of existing LATCHI Mirror, Hub, ROOFA or game projects.
