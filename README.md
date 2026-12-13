# LATCHI Wi-Fi Mirror — alpha2

Personal Android sender + native Windows x64 receiver. **Early development, not a certified or finished mirroring application.**

## Scope

- Same Wi-Fi LAN only; no account, internet relay, subscription or cloud recording.
- Android 10+ screen + capturable playback audio, with explicit full-display MediaProjection consent and a visible foreground-service stop action.
- User-approved **official Android 11+ Wireless debugging / TLS pairing** for PC control and encrypted transport. First authorization supports BOTH official QR and the official six-digit pairing code. mDNS is optional when the separate pairing/connect endpoints are entered. Reconnect only to a previously authorized phone. Android settings and router/firewall policy still apply.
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

## Alpha2 repair status

Alpha1 failed the owner's actual QR/sender trial; the screenshot alone did not establish the cause. Alpha2 retains official QR and adds six-digit official pairing plus separate pairing/connect IPv4 endpoints. Manual connect is admitted after an STLS preflight; actual cryptographic trust remains entirely with official ADB. No legacy `tcpip` mode is enabled. mDNS is not required when both endpoints are entered. Pair attempts and QR lifetime are bounded; a local, user-copyable summary excludes pairing/session secrets.

The Android lifecycle now separates consent, startup, capture-without-PC, linked-without-displayed-video, first-presented-frame acknowledgment, stopping and retained failure. Both apps must be updated: coordinator protocol is now version 2, while the bounded media header remains unchanged. Duplicate Start is disabled rather than reporting capture as a successful PC connection.

Native CI additionally tests process output draining/stdin/timeouts, TLS preflight rejection of legacy/plain services, all pairing dialogs and diagnostic secrecy. A single Windows job compiles the receiver once, tests it, then packages those exact bytes into native-x64 Setup.exe. Android remains built and signed on Codemagic. These gates do not certify the owner's phone, Win8/8.1, Wi-Fi, performance, controls or A/V synchronization.
