#!/usr/bin/env python3
"""
PC Host Companion Peer for testing STM32F429 MicroPython RS485 (`rs485_demo.py`)
over a half-duplex USB-RS485 adapter (default: /dev/ttyUSB3, FT4232H RTS DE/~RE).

FT4232H RS485 direction control:
  RTS=True  (RTS# LOW)  -> Receiver enabled (listen for STM32 TX)
  RTS=False (RTS# HIGH) -> Driver enabled   (transmit reply to STM32 RX)

Usage:
  python3 rs485_host_peer.py --port /dev/ttyUSB3 --baud 115200 --timeout 15
"""

import argparse
import fcntl
import struct
import sys
import time
import serial

TIOCSERGETLSR = 0x5459
TIOCSER_TEMT = 0x01


def wait_tx_empty(ser: serial.Serial, payload_len: int, baud: int) -> None:
    ser.flush()
    byte_time = 11.0 / float(baud)
    time.sleep(payload_len * byte_time + max(0.004, byte_time * 3.0))
    deadline = time.monotonic() + 0.25
    while time.monotonic() < deadline:
        try:
            buf = struct.pack("I", 0)
            res = fcntl.ioctl(ser.fileno(), TIOCSERGETLSR, buf)
            lsr = struct.unpack("I", res)[0]
            if lsr & TIOCSER_TEMT:
                break
        except OSError:
            break
        time.sleep(0.001)
    time.sleep(max(0.002, byte_time * 2.5))


def rs485_tx(ser: serial.Serial, data: bytes, baud: int) -> None:
    ser.rts = False  # Enable FTDI RS485 driver (TX)
    time.sleep(0.002)
    ser.write(data)
    wait_tx_empty(ser, len(data), baud)
    ser.rts = True   # Back to RX mode
    time.sleep(0.012)  # Allow any FTDI half-duplex self-echo USB packet to arrive
    ser.reset_input_buffer()


def main() -> int:
    ap = argparse.ArgumentParser(description="RS485 half-duplex echo/reply peer for STM32 MicroPython")
    ap.add_argument("--port", default="/dev/ttyUSB3", help="Host USB-RS485 serial device (default: /dev/ttyUSB3)")
    ap.add_argument("--baud", type=int, default=115200, help="Baud rate (default: 115200)")
    ap.add_argument("--timeout", type=float, default=15.0, help="Total run duration in seconds (0 = forever)")
    ap.add_argument("--expected", type=int, default=3, help="Exit early after replying to N exchanges (0 = don't exit early)")
    args = ap.parse_args()

    print(f"[RS485-PEER] Opening {args.port} at {args.baud} 8N1 (RTS=True RX / RTS=False TX)...", flush=True)
    with serial.Serial(args.port, args.baud, bytesize=8, parity="N", stopbits=1, timeout=0.05) as ser:
        ser.rts = True  # RX enabled
        time.sleep(0.02)
        ser.reset_input_buffer()
        print("[RS485-PEER] Ready and listening for STM32 RS485 frames...", flush=True)

        buf = bytearray()
        last_rx = 0.0
        replied = 0
        t_start = time.monotonic()

        while True:
            if args.timeout > 0 and (time.monotonic() - t_start) >= args.timeout:
                break
            chunk = ser.read(256)
            now = time.monotonic()
            if chunk:
                buf.extend(chunk)
                last_rx = now
                continue

            # Process frame after short idle gap (25 ms)
            if buf and (now - last_rx) >= 0.025:
                frame = bytes(buf)
                buf.clear()
                # Ignore any residual half-duplex self-echo of our own replies
                if frame.startswith(b"HOST_RS485_PONG:") or frame.startswith(b"HOST_ECHO:") or frame.startswith(b"\x55\xaa"):
                    continue
                print(f"[RS485-PEER] RX ({len(frame)} B): {frame!r} | hex={frame.hex(' ')}", flush=True)

                reply = None
                if b"STM32_RS485_PING:" in frame:
                    idx = frame.find(b"STM32_RS485_PING:") + len(b"STM32_RS485_PING:")
                    tail = frame[idx:].split(b"\r")[0].split(b"\n")[0]
                    reply = b"HOST_RS485_PONG:" + tail + b"\r\n"
                elif b"\xaa\x55" in frame:
                    pos = frame.find(b"\xaa\x55")
                    payload = frame[pos + 2 : pos + 8]
                    reply = b"\x55\xaa" + payload
                else:
                    reply = b"HOST_ECHO:" + frame

                # Brief turnaround pause so STM32 has switched from TX back to RX
                time.sleep(0.015)
                print(f"[RS485-PEER] TX ({len(reply)} B): {reply!r} | hex={reply.hex(' ')}", flush=True)
                rs485_tx(ser, reply, args.baud)
                replied += 1

                if args.expected > 0 and replied >= args.expected:
                    print(f"[RS485-PEER] Completed {replied} exchanges. Exiting.", flush=True)
                    return 0

        print(f"[RS485-PEER] Done (replied to {replied} frames).", flush=True)
        return 0 if (args.expected == 0 or replied >= args.expected) else 1


if __name__ == "__main__":
    sys.exit(main())
