#!/usr/bin/env python3
"""
esp32_wasd_bridge.py - translate ASCII WASD ESP32 joystick firmware into
PhysicalALE's continuous binary 0x80|bits wire protocol over a virtual PTY.

PhysicalALE's SerialInput requires continuous 1-byte binary frames with bit 7
set (0x80 | state) at ~1 kHz (see devbox_code/esp32_joystick_bridge/). If your
ESP32 is currently flashed with an ASCII debug sketch that prints lines like
'W', 'A', 'S', 'D', 'F' while a switch is held, PhysicalALE silently drops
those bytes. This bridge translates them on the fly (and transparently passes
through real 0x80+ binary frames if you later flash the native firmware).

Usage:
    python3 devbox_code/tools/esp32_wasd_bridge.py
    PhysicalALE ./games/ pong --display=1 --input=serial:/tmp/atari_joystick_pty --log-input
"""
import argparse
import errno
import fcntl
import glob
import os
import pty
import select
import sys
import termios
import time

import serial

DEFAULT_PORT = (
    "/dev/serial/by-id/"
    "usb-Silicon_Labs_CP2102_USB_to_UART_Bridge_Controller_0001-if00-port0"
)

LINE_BITS = {
    b"W": 1 << 0, b"UP": 1 << 0,
    b"S": 1 << 1, b"DOWN": 1 << 1,
    b"A": 1 << 2, b"LEFT": 1 << 2,
    b"D": 1 << 3, b"RIGHT": 1 << 3,
    b"F": 1 << 4, b"FIRE": 1 << 4,
}


def find_port(explicit):
    if explicit:
        return explicit
    for candidate in [DEFAULT_PORT] + sorted(glob.glob("/dev/ttyUSB*")):
        if os.path.exists(candidate):
            return candidate
    raise SystemExit("No ESP32 serial device found. Pass --port /dev/serial/by-id/...")


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", default=None, help="ESP32 serial path (default: CP2102 by-id or /dev/ttyUSB*)")
    ap.add_argument("--baud", type=int, default=115200, help="ESP32 baud rate (default: 115200)")
    ap.add_argument("--link", default="/tmp/atari_joystick_pty",
                    help="symlink path to pass to PhysicalALE --input=serial:<link>")
    ap.add_argument("--hold-ms", type=int, default=160,
                    help="hold timeout in ms for repeated ASCII lines (default: 160)")
    ap.add_argument("--tx-hz", type=float, default=100.0,
                    help="binary frame output rate to PhysicalALE (default: 100 Hz)")
    args = ap.parse_args()

    esp_port = find_port(args.port)
    hold_sec = args.hold_ms / 1000.0
    tx_period = 1.0 / args.tx_hz

    master_fd, slave_fd = pty.openpty()
    flags = fcntl.fcntl(master_fd, fcntl.F_GETFL)
    fcntl.fcntl(master_fd, fcntl.F_SETFL, flags | os.O_NONBLOCK)

    attrs = termios.tcgetattr(slave_fd)
    attrs[0] = 0
    attrs[1] = 0
    attrs[3] = 0
    termios.tcsetattr(slave_fd, termios.TCSANOW, attrs)

    slave_name = os.ttyname(slave_fd)
    if os.path.lexists(args.link):
        os.unlink(args.link)
    os.symlink(slave_name, args.link)
    print(f"[wasd-bridge] PTY ready at {args.link} -> {slave_name}", flush=True)

    def open_esp(port_path):
        s = serial.Serial()
        s.port = port_path
        s.baudrate = args.baud
        s.timeout = 0
        s.dtr = False
        s.rts = False
        s.open()
        print(f"[wasd-bridge] opened {port_path} @ {args.baud} baud", flush=True)
        return s

    ser = open_esp(esp_port)

    bit_until = {}
    binary_state = None
    last_binary_time = 0.0
    line_buf = bytearray()
    last_tx = 0.0
    last_printed = -1
    last_reopen = 0.0

    try:
        while True:
            now = time.monotonic()
            if ser is None:
                if now - last_reopen >= 1.0:
                    last_reopen = now
                    try:
                        if os.path.exists(esp_port):
                            ser = open_esp(esp_port)
                            line_buf.clear()
                    except serial.SerialException:
                        pass
                time.sleep(tx_period)
            else:
                try:
                    r, _, _ = select.select([ser.fileno()], [], [], tx_period)
                    if r:
                        chunk = ser.read(4096)
                        if not chunk:
                            raise serial.SerialException("EOF on ESP32 serial port")
                        for b in chunk:
                            if b & 0x80:
                                binary_state = b
                                last_binary_time = now
                            elif b in (10, 13):
                                if line_buf:
                                    token = bytes(line_buf).strip().upper()
                                    line_buf.clear()
                                    if token in LINE_BITS:
                                        bit_until[LINE_BITS[token]] = now + hold_sec
                            else:
                                if len(line_buf) < 64:
                                    line_buf.append(b)
                except (serial.SerialException, OSError) as e:
                    print(f"[wasd-bridge] ESP32 disconnected ({e}); releasing buttons and retrying...",
                          file=sys.stderr, flush=True)
                    try:
                        ser.close()
                    except Exception:
                        pass
                    ser = None
                    bit_until.clear()
                    binary_state = None
                    last_reopen = now

            if binary_state is not None and (now - last_binary_time) < 0.5:
                frame = binary_state
            else:
                bits = 0
                for bit, until in list(bit_until.items()):
                    if now < until:
                        bits |= bit
                    else:
                        del bit_until[bit]
                frame = 0x80 | bits

            if now - last_tx >= tx_period:
                try:
                    os.write(master_fd, bytes([frame]))
                except OSError as e:
                    if e.errno not in (errno.EAGAIN, errno.EWOULDBLOCK, errno.EIO):
                        raise
                last_tx = now
                if frame != last_printed:
                    print(f"[wasd-bridge] state -> 0x{frame:02X}", flush=True)
                    last_printed = frame
    except KeyboardInterrupt:
        print("\n[wasd-bridge] stopped", file=sys.stderr)
    finally:
        if ser is not None:
            ser.close()
        os.close(master_fd)
        os.close(slave_fd)
        if os.path.lexists(args.link):
            os.unlink(args.link)


if __name__ == "__main__":
    main()
