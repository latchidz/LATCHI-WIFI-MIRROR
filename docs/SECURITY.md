# Security model / review checklist

## Consent boundaries

1. The owner enables Android's Developer options / Wireless debugging and grants the current trusted network themselves. The app never toggles it via undocumented settings.
2. Windows creates an expiring random QR session. Android's **system Wireless debugging QR scanner** scans it. Match the exact requested `_adb-tls-pairing._tcp` instance, never the first arbitrary pairing service. Pass the secret to `adb pair` via standard input, never in logs or a URL.
3. Pairing is remembered by Android until revoked. This is broad debugging trust, not a screen-only permission. The Windows app must explain revocation in Android settings. No unsecured legacy TCP mode.
4. Every screen-capture session requires Android's MediaProjection consent. The phone must show an ongoing notification with Stop. Do not cache/replay a grant token.
5. Input is a separately switchable session capability. No PC control is injected by the unprivileged APK. A minimal helper runs under **the user's authorized ADB shell**, is bound to the active capture session, validates a random token and exits on guard/socket loss. No root/system permission exploitation.

## Local endpoints

- ADB host listener: loopback only, an app-specific server port and app-specific Android key directory; do not kill or modify other applications' ADB servers.
- Android sender: abstract AF_UNIX only. Validate `LocalSocket.getPeerCredentials().getUid() == 2000` (shell) and the per-session token before providing media or accepting a guard. A normal untrusted Android app cannot authorize itself.
- PC media/input sockets: loopback ADB forwards. TLS encryption/authentication is supplied by official wireless ADB. A discovery record is an endpoint hint, not identity/authentication.
- Bounds before allocation: media frame <= 4 MiB, audio <= 19,200 bytes, strings <= 512 bytes, capped mDNS response/record count. Protocol version/magic/geometry checked.

## Not permitted

No upload/telemetry, internet relay, open LAN screen server, silent new-host pairing, PIN bypass, secure-surface/DRM/audio-policy bypass, enabling USB/TCP legacy debugging, root, accessibility impersonation, arbitrary remote shell UI, broad firewall disabling or changes to other projects.

## Honest residual risks

ADB is intentionally powerful and the paired PC account must be trusted. Any other process running as the same PC user can generally access that user's ADB keys and local ADB server. App-data ACLs reduce cross-user exposure but do not defeat same-user malware. The app makes no unsupported encryption-at-rest claim for the ADB private key. ColorOS and future Android hidden input APIs can reject injection; report that without recommending a security-ROM workaround. Win8 itself is end-of-life and this app does not make the OS secure or supported again.

## Alpha2 official pairing fallback

Official QR and six-digit pairing both remain available. The code enters ADB through bounded stdin, never command-line arguments. A manual main debugging endpoint is separate from the pairing endpoint. Only private IPv4 endpoints are accepted; the legacy 5555 endpoint and plain CNXN/AUTH responses are rejected. The STLS preflight is not authentication or a replacement TLS implementation: it exchanges no key/code/shell request, and official ADB still verifies trust. Neither `adb tcpip` nor trust/consent bypass is implemented.

The remembered endpoint is saved only with the successfully displayed phone identity and is re-probed before reconnect. The ADB server auto-connect allowlist is TLS-only. Local summaries contain static stage/error categories, not raw ADB stdout, phone serials, IP endpoints or pairing/session secrets. They require a user action to copy and have no upload path.

An in-place Setup update can stop only private ADB loopback port 15379. It executes an existing helper only when its SHA256 exactly equals the official helper just verified by native CI; it does not execute an arbitrary `tools/adb.exe` from a chosen directory, touch port5037, revoke pairing or alter the firewall. CI tests reinstall with that private daemon running and preserves app state.

The private server socket is `tcp:localhost:15379`, not `tcp:127.0.0.1:15379`: ADB recognizes only empty/localhost TCP hosts as local for cold-start daemon auto-spawn. This does not open a LAN listener. CI checks loopback-only listener addresses, and uninstall still targets only port15379.
