# Initial implementation architecture

## Consent and discovery

Windows creates a cryptographically random, 120-second QR with AOSP's `WIFI:T:ADB;S:studio-…;P:…;;` format. The owner scans it **in Android's Wireless debugging system UI**, not in an in-app scanner claiming to grant shell privileges. ADB mDNS resolves the exact requested pairing service; after official TLS pairing, known authorized phones may be rediscovered automatically. Alpha2 also accepts the official six-digit pairing code and a separate main debugging endpoint. Both supplied endpoints allow pairing/connection without mDNS; LAN isolation and disabled debugging can still prevent reachability. Manual endpoints are preflighted for STLS and plain/legacy ADB is rejected; only official ADB performs the TLS handshake/certificate trust.

The Android app needs no raw Wi-Fi sockets: it uses AF_UNIX and official ADB forwards. Consequently this initial APK targets SDK35, runs on newer Android, and does not claim to request SDK37's LAN permission. Reassess permission/target rules before a target37 upgrade or adding direct TCP/UDP/NSD APIs.

## Video

One user-granted MediaProjection -> one VirtualDisplay -> MediaCodec AVC input Surface. Hardware codec preferred; bounded encoded-output queue. On congestion, discard the unfinished GOP and request a new sync frame rather than sending arbitrary dependent P frames after gaps. Codec configuration and generation accompany geometry changes. Rotation resizes and replaces the Surface of the existing VirtualDisplay, never reuses the consent to create a second VirtualDisplay.

Windows uses the inbox Microsoft H.264 MFT, a D3D11 device manager where supported, the decoder's documented Win8 low-latency property, NV12 surfaces, video-processor presentation and shared selectable display geometry. CPU decode/GDI is an explicit compatibility fallback, not a high-performance promise. No browser runtime, unnecessary image-processing effects or invented FPS/latency numbers.

Current profiles are **requests**, not measured outputs: balanced max1600/60/10Mbps; higher-quality max1920/60/16Mbps; slower-network max1280/60/6Mbps. Codec capability/alignment limits can reduce these.

## Audio

AudioPlaybackCapture, Android10+, only allowed MEDIA/GAME/UNKNOWN playback in the same profile; never a microphone source. PCM16 48kHz stereo, separate AF_UNIX stream through TLS ADB, and bounded Windows WASAPI shared-mode output on the default multimedia device. PCM uses about1.536Mbps excluding overhead. It avoids a separate Opus decoder dependency in the first prototype, at the cost of bandwidth. Source apps can deliberately produce no capturable audio. This is not voice-call capture.

## Control

The APK cannot inject privileged input. A small shell-only helper inside the signed APK is launched through the explicitly paired ADB session. It must acquire a random active-capture guard from the unprivileged app before opening the input endpoint. Closing the session, disabling control or stopping capture closes the guard and ends the helper. No root/ROM/security-toggle bypass.

PC mouse maps only into the displayed image. Windowed/original-aspect letterbox bars are not screen coordinates; stretched fullscreen uses the whole monitor and scales both coordinate axes independently. Keyboard events, touch drag/wheel, and generic XInput-to-UHID gamepad support are initial implementations. Firmware can reject hidden input APIs or UHID, non-XInput controllers need further work, and **this does not yet inherit or certify the earlier Mirror controller's excellent owner-tested behavior**. Local phone touch remains usable.

## Implementation vs verification

This is a prototype architecture and source implementation, not evidence of correct Android17/ColorOS behavior or Win8/8.1 runtime success. Required device tests are in TESTING.md. TCP/TLS head-of-line blocking, Wi-Fi airtime, codec buffering and PC decode hardware still affect latency. No zero-delay claim is made.

## Alpha2 lifecycle and observation

The pure-Java CaptureFlow model owns consent/start/stop gates. Capture-ready, receiver handshake, first video bytes sent and a receiver first-presented-frame acknowledgment are distinct events. The coordinator is v2; both sides must be updated. The well-known coordinator socket name stays stable so a mismatched version can produce an update diagnostic. A first-frame acknowledgment is not a continuous display clock, measured latency or measured FPS. Cleanup joins codec/audio workers off the activity thread before allowing a fresh consent request.

The native process runner restricts inherited handles, reads child output after process exit and bounds both output and time. Pairing codes are supplied on stdin, not command-line arguments or diagnostic output. The diagnostic snapshot is local and excludes raw ADB output, addresses, phone serials, QR/password data and session tokens.

## Desktop alpha3: presentation only

The owner accepted alpha2's function and perceived speed. Android, ADB/session/audio/transport and the complete Decoder remain byte-identical; `desktop_presentation_guard.py` checks the accepted baseline. Coordinator v2 and Android alpha2 remain compatible.

`common/display.hpp` selects either the exact old `fit()` result or the entire destination rectangle. Input viewport, D3D11 destination and GDI destination all use it; the source rectangle remains the entire phone frame. Fullscreen defaults to nonuniform full-image stretch, with a locally saved original-aspect preference. Windowed mode always fits. F11/Esc preserve window placement; Ctrl+Shift+F11 switches the preference without reconnecting. Input is released during display-mode transitions.

The redesign is native Win32/GDI, using system fonts and small drawn icons. A size-keyed UI backbuffer is reused rather than allocated for every paint. Painting is event-driven, is separate from the streaming frame loop, and adds no animation timer. No speculative bitrate/queue/timing changes were made from the owner's WAN bandwidth report.
