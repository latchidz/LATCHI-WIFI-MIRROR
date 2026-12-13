# Verification matrix — do not replace device evidence with build success

## Automated gates

- Cross-language Java/C++ network-byte-order golden header.
- Payload/geometry/timestamp bounds and malformed AVC NAL rejection.
- Exact QR session matching among simultaneous/old mDNS pairing announcements.
- Windowed/original-aspect fit plus intentional fullscreen stretch, with identical edge-coordinate mapping and no crop.
- Windows PE x64/subsystem/import audit, pinned downloaded dependency hashes.
- Native CI process/window/fullscreen-restore/close smoke and loopback socket-policy tests: idle media stays open, coordinator timeout stays finite, shutdown interrupts a blocked read. These do **not** exercise a phone, a real decode stream, or Win8.
- Resize/fullscreen and software-decoder fallback request a fresh encoder keyframe. Actual static-screen/rotation/device-loss behavior remains a hardware-test item.
- Android manifest, lint, release signing and APK package checks on Codemagic only.

## Owner hardware tests and acceptance limits

1. The owner now uses Windows10 and reports excellent alpha2 function/speed. Check the new desktop presentation there. Older Windows8.1x64 and8.0x64 remain untested; before certifying either, verify complete package launch, official QR scanner AND six-digit code pairing; deliberately hide mDNS and supply both distinct endpoints; disconnect/reconnect; repeat separately on real Windows8.0x64 before certifying that minimum.
2. OnePlus owner-reported Android17/ColorOS17: full-display permission, ongoing notification, Stop, rotation, app switching and an actual game for20+minutes. Confirm lock/system stop/force-stop safely end capture.
3. Check internal playback audio in a permitted media/game app, then an app that forbids it. Do not call ordinary silence a permission error.
4. Mouse edges/drag, keyboard down/up, focus loss and disable-control. Verify no stuck keys/touches or background/other-phone input. Test XInput and any other requested controller separately; verify hotplug/duplicate enumeration, triggers, diagonals and in-game support.
5. Landscape/portrait fullscreen: full phone image stretched to the whole monitor by default; select original aspect and verify letterboxing instead. Verify edge/center clicks, no crop, Ctrl+Shift+F11, and exact prior-window restoration with Esc.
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

## Desktop alpha3 regressions

- Compare 43 protected complete files and seven worker/pairing/decoder/input ranges against the accepted alpha2 source; Android/build/signing, media/coordinator protocol, audio, ADB trust and all stream timing stay unchanged.
- 10000 deterministic display cases, portrait/landscape/ultrawide/4K, invalid geometry, full-range corner input, unchanged windowed fit.
- Actual synthetic NV12 grayscale quadrants -> GDI pixel checks at every corner, fit bars, resize and viewport reset. D3D11 calls are exercised only when the runner exposes a suitable device; absence is explicitly reported, not called a hardware pass.
- Nine standard native owner-drawn buttons, nonoverlapping layout at several window sizes, no accumulating GDI handles across40 redraws, idle screenshot without QR/code data, validated for actual nonblank theme pixels.
- Whole-monitor borderless geometry and video child coverage; all toolbar buttons hidden; three stretch/fit/restore cycles; held-F11 guard; persisted display preference across a real restart; windowed mode remains fit.
- Keep all existing packaged-ADB, loopback-only listener, secret-safe pairing dialogs, x64 PE and exact payload-hash gates.
- Install and launch the exact hash-pinned accepted alpha2, upgrade to alpha3, verify existing application state and installed new UI (hash any existing ADB key files; explicitly report if none exist), reinstall with the private daemon running, then uninstall without deleting user state.

Modern CI and synthetic pixels are not a new measurement of owner FPS/latency, phone touch accuracy, controller support, physical GPU color/cadence or Win8/8.1 runtime.
