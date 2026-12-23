#!/usr/bin/env python3
"""LATCHI Wi-Fi Mirror — Linux receiver.

Mirrors the phone over ADB: USB cable is preferred automatically, wireless
ADB (TLS) is used when no cable device is present. Video is H.264 (Annex B)
played with ffplay at native resolution; audio is 48 kHz stereo PCM played
through the system default output (PulseAudio/PipeWire), so connecting a TV
over HDMI and making it the default output moves the sound to the TV without
restarting the session.

Protocol: same LWM1 wire format as the Windows receiver (common/protocol.hpp).
"""
import argparse
import os
import re
import socket
import struct
import subprocess
import sys
import threading
import time

MAGIC = 0x4C574D31  # LWM1
VERSION = 2
HEADER = struct.Struct(">IBBHIQHHHHI")  # 32 bytes
assert HEADER.size == 32
VIDEO_CONFIG, VIDEO, AUDIO_CONFIG, AUDIO = 1, 2, 3, 4
COORDINATOR = "latchi_wifi_coordinator_v1"


def log(msg):
    print(f"[LATCHI Mirror] {msg}", flush=True)


def adb(args, serial=None, check=True):
    cmd = ["adb"]
    if serial:
        cmd += ["-s", serial]
    cmd += args
    r = subprocess.run(cmd, capture_output=True, text=True, timeout=30)
    if check and r.returncode != 0:
        raise RuntimeError(f"adb {' '.join(args)} failed: {r.stderr.strip()}")
    return r


def pick_device(preferred=None):
    """Return (serial, transport). USB devices win over wireless ones."""
    out = adb(["devices"]).stdout
    usb, wireless = [], []
    for line in out.splitlines()[1:]:
        parts = line.split()
        if len(parts) < 2 or parts[1] != "device":
            continue
        serial = parts[0]
        if re.fullmatch(r"[\d.]+:5555", serial):
            continue  # unencrypted tcpip: refused, same policy as Windows app
        if ":" in serial or serial.endswith("._adb-tls-connect._tcp"):
            wireless.append(serial)
        else:
            usb.append(serial)
    if preferred:
        if preferred in usb:
            return preferred, "USB cable"
        if preferred in wireless:
            return preferred, "Wi-Fi"
        raise RuntimeError(f"Device {preferred} not found / not authorized")
    if usb:
        return usb[0], "USB cable"
    if wireless:
        return wireless[0], "Wi-Fi"
    raise RuntimeError(
        "No phone found. Connect the USB cable (USB debugging on) or pair "
        "wireless debugging, then open the LATCHI Wi-Fi Mirror app on the phone."
    )


def forward(serial, name):
    out = adb(["forward", "tcp:0", f"localabstract:{name}"], serial).stdout.strip()
    return int(out)


def unforward(serial, port):
    try:
        adb(["forward", "--remove", f"tcp:{port}"], serial, check=False)
    except Exception:
        pass


def connect(port, timeout=10):
    s = socket.create_connection(("127.0.0.1", port), timeout=timeout)
    s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    return s


def recvn(sock, n):
    buf = bytearray()
    while len(buf) < n:
        chunk = sock.recv(n - len(buf))
        if not chunk:
            raise ConnectionError("connection closed")
        buf += chunk
    return bytes(buf)


def read_int(sock):
    return struct.unpack(">i", recvn(sock, 4))[0]


def write_int(sock, value):
    sock.sendall(struct.pack(">i", value))


def read_string(sock):
    n = struct.unpack(">H", recvn(sock, 2))[0]
    if n > 512:
        raise ConnectionError("string too large")
    return recvn(sock, n).decode("utf-8")


def write_string(sock, text):
    data = text.encode("utf-8")
    sock.sendall(struct.pack(">H", len(data)) + data)


def authenticate(sock, token):
    write_int(sock, MAGIC)
    write_string(sock, token)


class Player:
    """ffplay sink; restarts are avoided, PipeWire moves the stream itself."""

    def __init__(self, args, name):
        self.name = name
        self.proc = subprocess.Popen(
            args, stdin=subprocess.PIPE,
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.lock = threading.Lock()
        self.dead = False

    def write(self, data):
        if self.dead:
            return
        with self.lock:
            try:
                self.proc.stdin.write(data)
                self.proc.stdin.flush()
            except (BrokenPipeError, OSError):
                self.dead = True
                log(f"{self.name} player closed")

    def stop(self):
        try:
            if self.proc.stdin:
                self.proc.stdin.close()
        except OSError:
            pass
        try:
            self.proc.wait(timeout=2)
        except subprocess.TimeoutExpired:
            self.proc.kill()


def video_player(vivid):
    vf = "eq=saturation=1.18:contrast=1.06:brightness=0.01,unsharp=5:5:0.35:5:5:0.0" if vivid else "null"
    return Player([
        "ffplay", "-hide_banner", "-loglevel", "error",
        "-fflags", "nobuffer", "-flags", "low_delay",
        "-framedrop", "-sync", "ext",
        "-f", "h264", "-vf", vf,
        "-window_title", "LATCHI Wi-Fi Mirror",
        "-i", "pipe:0",
    ], "video")


def audio_player():
    # Default PulseAudio/PipeWire sink: follows HDMI/TV when it becomes default.
    return Player([
        "ffplay", "-hide_banner", "-loglevel", "error", "-nodisp",
        "-fflags", "nobuffer", "-flags", "low_delay",
        "-f", "s16le", "-ar", "48000", "-ac", "2",
        "-i", "pipe:0",
    ], "audio")


def video_loop(sock, vivid, state):
    player = None
    frames = 0
    started = time.time()
    try:
        while state["running"]:
            magic, kind, flags, hsize, size, pts, w, h, sw, sh, gen = \
                HEADER.unpack(recvn(sock, 32))
            if magic != MAGIC or hsize != 32 or kind not in (VIDEO_CONFIG, VIDEO):
                raise ConnectionError("bad video packet")
            data = recvn(sock, size)
            if player is None:
                player = video_player(vivid)
                log(f"video {w}x{h} (phone screen {sw}x{sh})")
            player.write(data)
            if kind == VIDEO:
                frames += 1
                state["frames"] = frames
                if frames % 300 == 0:
                    fps = frames / max(1.0, time.time() - started)
                    log(f"{frames} frames, ~{fps:.0f} fps average")
    except (ConnectionError, OSError) as e:
        if state["running"]:
            log(f"video stopped: {e}")
    finally:
        if player:
            player.stop()
        state["running"] = False


def audio_loop(sock, state):
    player = None
    try:
        magic, kind, flags, hsize, size, pts, w, h, sw, sh, gen = \
            HEADER.unpack(recvn(sock, 32))
        config = recvn(sock, size)
        rate, channels, bits = struct.unpack(">IHH", config[:8])
        if kind != AUDIO_CONFIG or (rate, channels, bits) != (48000, 2, 16):
            raise ConnectionError("unsupported audio format")
        player = audio_player()
        log("audio 48 kHz stereo -> system default output (TV/HDMI follows automatically)")
        while state["running"]:
            magic, kind, flags, hsize, size, pts, w, h, sw, sh, gen = \
                HEADER.unpack(recvn(sock, 32))
            if magic != MAGIC or kind != AUDIO:
                raise ConnectionError("bad audio packet")
            player.write(recvn(sock, size))
    except (ConnectionError, OSError) as e:
        if state["running"]:
            log(f"audio stopped (screen continues): {e}")
    finally:
        if player:
            player.stop()


def main():
    ap = argparse.ArgumentParser(description="LATCHI Wi-Fi Mirror Linux receiver")
    ap.add_argument("--serial", help="ADB serial to use (default: USB first, then Wi-Fi)")
    ap.add_argument("--no-vivid", action="store_true",
                    help="disable vivid Super-AMOLED-style color enhancement")
    args = ap.parse_args()

    serial, transport = pick_device(args.serial)
    log(f"phone {serial} via {transport}")
    ports = []
    socks = []
    state = {"running": True, "frames": 0}
    try:
        coord_port = forward(serial, COORDINATOR)
        ports.append(coord_port)
        coord = connect(coord_port)
        socks.append(coord)
        write_int(coord, MAGIC)
        write_int(coord, VERSION)
        write_string(coord, os.uname().nodename or "LATCHI Linux")
        if read_int(coord) != MAGIC or read_int(coord) != VERSION:
            raise RuntimeError("Sender/receiver versions differ. Update BOTH apps.")
        token = read_string(coord)
        video_name = read_string(coord)
        audio_name = read_string(coord)
        _input_name = read_string(coord)
        _guard_name = read_string(coord)
        _control = recvn(coord, 1)[0]
        if not re.fullmatch(r"[0-9a-f]{64}", token):
            raise RuntimeError("invalid session token")
        if not re.fullmatch(r"lwm_[0-9a-f]{24}_v", video_name):
            raise RuntimeError("invalid video endpoint")
        if audio_name != video_name[:-2] + "_a":
            raise RuntimeError("invalid audio endpoint")

        vport = forward(serial, video_name)
        aport = forward(serial, audio_name)
        ports += [vport, aport]
        vsock = connect(vport)
        asock = connect(aport)
        socks += [vsock, asock]
        authenticate(vsock, token)
        authenticate(asock, token)
        log("connected — open/approve capture in the phone app if asked")

        vt = threading.Thread(target=video_loop, args=(vsock, not args.no_vivid, state), daemon=True)
        at = threading.Thread(target=audio_loop, args=(asock, state), daemon=True)
        vt.start()
        at.start()

        coord.settimeout(5)
        acknowledged = False
        while state["running"]:
            try:
                write_int(coord, 1)          # heartbeat
                if read_int(coord) != 1:
                    break
                recvn(coord, 1)              # control-allowed flag
                if not acknowledged and state["frames"] > 0:
                    write_int(coord, 4)      # first frame displayed
                    acknowledged = True
                    log("first frame displayed")
            except (socket.timeout, TimeoutError):
                continue
            time.sleep(1.5)
    except KeyboardInterrupt:
        log("stopped by user")
    finally:
        state["running"] = False
        for s in socks:
            try:
                s.close()
            except OSError:
                pass
        for p in ports:
            unforward(serial, p)
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except RuntimeError as e:
        log(f"error: {e}")
        sys.exit(1)
