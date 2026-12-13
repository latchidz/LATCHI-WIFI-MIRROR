# Verification matrix — do not replace device evidence with build success

## Automated gates

- Cross-language Java/C++ network-byte-order golden header.
- Payload/geometry/timestamp bounds and malformed AVC NAL rejection.
- Exact QR session matching among simultaneous/old mDNS pairing announcements.
- Fit/letterbox geometry and edge-coordinate mapping, no unwanted crop/stretch.
- Windows PE x64/subsystem/import audit, pinned downloaded dependency hashes.
- Native CI process/window/fullscreen-restore/close smoke and loopback socket-policy tests: idle media stays open, coordinator timeout stays finite, shutdown interrupts a blocked read. These do **not** exercise a phone, a real decode stream, or Win8.
- Resize/fullscreen and software-decoder fallback request a fresh encoder keyframe. Actual static-screen/rotation/device-loss behavior remains a hardware-test item.
- Android manifest, lint, release signing and APK package checks on Codemagic only.

## Owner hardware tests (alpha1 failed; repaired build still requires a fresh trial)

1. Windows8.1x64: complete package launch, official QR scanner AND six-digit code pairing; deliberately hide mDNS and supply both distinct endpoints; disconnect/reconnect; repeat separately on real Windows8.0x64 before certifying that minimum.
2. OnePlus owner-reported Android17/ColorOS17: full-display permission, ongoing notification, Stop, rotation, app switching and an actual game for20+minutes. Confirm lock/system stop/force-stop safely end capture.
3. Check internal playback audio in a permitted media/game app, then an app that forbids it. Do not call ordinary silence a permission error.
4. Mouse edges/drag, keyboard down/up, focus loss and disable-control. Verify no stuck keys/touches or background/other-phone input. Test XInput and any other requested controller separately; verify hotplug/duplicate enumeration, triggers, diagonals and in-game support.
5. Landscape/portrait fullscreen: full image, correct aspect, no unwanted crop; returning to a normal window restores layout.
6. Compare with official scrcpy sequentially on the **same phone, Wi-Fi, PC and scene**, same resolution/fps/bitrate. Record actual received/presented frames, dropped GOPs, audio underruns, decoder type, queue depth, CPU/GPU load and glass-to-glass timing with an external high-frame-rate camera. No synthetic test is a measured user latency.
7. Congestion/client isolation/VPN, phone Wi-Fi toggle, adb revocation, receiver close/crash, screen stop; old sessions must release input and never reconnect to a different unauthorized device.

## Known prototype limitations

IPv4 home-LAN discovery is the initial discovery path. Router mDNS/client-isolation rules can prevent it; do not disable a firewall globally. Windows N/KN editions require Microsoft's appropriate Media Feature Pack. Google's bundled ADB may require the official Universal CRT update on Win8/8.1. The receiver is unsigned (SmartScreen reputation is not yet established). Source capture restrictions and ColorOS policy remain in force.

## Alpha2 regression additions

- Pure-Java 10000 capture lifecycles: repeated taps, denied consent, capture without a PC, handshake without displayed video, explicit first-frame acknowledgment, stop/cleanup and retained errors.
- DNS case/domain canonicalization keeps exact QR session matching; private endpoint/code validation and TLS reply-header bounds.
- Native fake-child tests: 50 immediate exits retain final output; pairing stdin, bounded stdout and process deadlines.
- Loopback fake ADB: fragmented STLS accepted; legacy CNXN/AUTH and malformed responses rejected; total preflight timeout. No key or shell command is sent by the probe.
- Windows dialog smoke: all eight buttons, independent pairing/main endpoint fields, masked six-digit entry, QR-to-code fallback and no synthetic code/QR payload in diagnostics.
- A single Windows native job packages its already-tested hash-pinned alpha2 receiver into Setup and tests install/launch/uninstall; older alpha1 bytes cannot be relabeled as alpha2.
- Real consent UI recreation, notification Stop, repeated stop/restart, source playback permissions, first frame and input on the reported phone remain hardware acceptance tests, not consequences of the pure state tests.

- Packaged official ADB cold-start gate: reproduce numeric-loopback auto-spawn rejection, then verify localhost startup, host-features and private shutdown through the same child runner. The native UI must report ADB READY, and every listener on private port15379 must be loopback-only. This is not proof that the owner's earlier screenshot had exactly the same cause.
