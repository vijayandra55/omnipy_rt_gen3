#!/usr/bin/env python3
"""
OmniPy STM32F429 MicroPython Script Uploader & Runner (`run_mpy.py`)

Downloads and executes any MicroPython `.py` script on a physical OmniPy
STM32F429 board (or Omnipy RT Android/PC Emulator in Pos 1: OMNIPY WIFI mode)
over:
  - Wi-Fi Z-UDP (default, Port 15555)
  - Wi-Fi Z-TCP (`--transport tcp`, Port 15555)
  - USB-CDC Serial (`--usb /dev/ttyACM1`)

Zero external Python packages required for Wi-Fi mode (`pyserial` used only
when `--usb` or `--console` is specified).

Examples:
  python3 run_mpy.py --host 192.168.0.2 led/led_demo.py
  python3 run_mpy.py --host 192.168.0.2 --console /dev/ttyUSB2 rs485/rs485_demo.py
  python3 run_mpy.py --usb /dev/ttyACM1 spi/spi_demo.py
  python3 run_mpy.py --host 192.168.0.2 --flash i2c/i2c_demo.py
"""

import argparse
import os
import select
import socket
import struct
import sys
import threading
import time

PROT_HEADER = 0x55
PKT_NORMAL  = 0x01
PKT_ACK     = 0x02
CRC_SEED    = 0xABCD

CMD_VERSION       = 0
CMD_REBOOT        = 1
CMD_PY_WRITE      = 8    # Download Python script (RAM or SPI Flash staging on Gen3)
CMD_RUN_PY        = 10   # Run Python script
CMD_SETHOST       = 160
CMD_PYLOG         = 161
CMD_FLASH_PY_WR   = 162  # Flash download Python script
CMD_FLASH_PY_RUN  = 163  # Flash run Python script
CMD_PY_AUTO_CFG   = 172  # Gen3 Task 0055: query Sector 23 / SPI staging status


def z_crc(data: bytes) -> int:
    return (CRC_SEED + sum(data)) & 0xFFFF


def build_z_packet(cmd: int, mid: int, payload: bytes, is_tcp: bool = False, use_zlayer: bool = True) -> bytes:
    icomm = (1 << 1)  # unicast
    if use_zlayer:
        icomm |= (1 << 2)
    if is_tcp:
        icomm |= (1 << 7)
    body = struct.pack("<HHHBB", cmd, icomm, len(payload), 0, 0) + payload
    pkt_len = 8 + len(body)
    crc = z_crc(body)
    hdr = struct.pack(">BBHHH", PROT_HEADER, PKT_NORMAL, mid & 0xFFFF, crc, pkt_len)
    return hdr + body


def build_z_ack(mid: int, crc: int, pkt_len: int) -> bytes:
    return struct.pack(">BBHHH", PROT_HEADER, PKT_ACK, mid & 0xFFFF, crc & 0xFFFF, pkt_len & 0xFFFF)


def parse_z_frames(buf: bytearray):
    """Extract (pkt_type, mid, crc, cmd, payload) tuples from a byte stream."""
    frames = []
    while len(buf) >= 8:
        idx = buf.find(PROT_HEADER)
        if idx < 0:
            buf.clear()
            break
        if idx > 0:
            del buf[:idx]
        if len(buf) < 8:
            break
        _, ptype, mid, crc, plen = struct.unpack_from(">BBHHH", buf, 0)
        if ptype == PKT_ACK:
            frames.append((PKT_ACK, mid, crc, 0, b""))
            del buf[:8]
            continue
        if ptype != PKT_NORMAL or plen < 16 or plen > 4096:
            del buf[:1]
            continue
        if len(buf) < plen:
            break
        raw = bytes(buf[:plen])
        del buf[:plen]
        body = raw[8:]
        cmd, _icomm, used_size = struct.unpack_from("<HHH", body, 0)
        payload = body[8 : 8 + used_size]
        frames.append((PKT_NORMAL, mid, crc, cmd, payload))
    return frames


class UdpTransport:
    def __init__(self, host: str, port: int):
        self.host = host
        self.port = port
        self.mid = 100
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        try:
            self.sock.bind(("0.0.0.0", port))
        except OSError:
            self.sock.bind(("0.0.0.0", 0))
        self.sock.settimeout(0.5)

    def close(self):
        self.sock.close()

    def send_and_wait(self, cmd: int, payload: bytes = b"", timeout: float = 2.5, retries: int = 3):
        for attempt in range(retries):
            mid = self.mid
            self.mid = (self.mid + 1) & 0x7FFF or 1
            pkt = build_z_packet(cmd, mid, payload, is_tcp=False, use_zlayer=True)
            self.sock.sendto(pkt, (self.host, self.port))
            deadline = time.monotonic() + timeout
            while time.monotonic() < deadline:
                rem = max(0.05, deadline - time.monotonic())
                r, _, _ = select.select([self.sock], [], [], rem)
                if not r:
                    break
                data, addr = self.sock.recvfrom(4096)
                for ptype, rx_mid, rx_crc, rx_cmd, rx_payload in parse_z_frames(bytearray(data)):
                    if ptype == PKT_NORMAL:
                        self.sock.sendto(build_z_ack(rx_mid, rx_crc, 16 + len(rx_payload)), addr)
                        if rx_cmd == cmd:
                            return rx_payload
                        if rx_cmd == CMD_PYLOG and rx_payload:
                            sys.stdout.write(rx_payload.decode("utf-8", errors="replace"))
                            sys.stdout.flush()
            if attempt + 1 < retries:
                time.sleep(0.1)
        return None

    def listen_pylog(self, seconds: float, idle_stop: float = 2.0):
        deadline = time.monotonic() + seconds
        got_any = False
        last_rx = 0.0
        while time.monotonic() < deadline:
            if got_any and idle_stop > 0 and (time.monotonic() - last_rx) >= idle_stop:
                break
            rem = max(0.05, min(0.25, deadline - time.monotonic()))
            r, _, _ = select.select([self.sock], [], [], rem)
            if not r:
                continue
            data, _addr = self.sock.recvfrom(4096)
            for ptype, _m, _c, rx_cmd, rx_payload in parse_z_frames(bytearray(data)):
                if ptype == PKT_NORMAL and rx_cmd == CMD_PYLOG and rx_payload:
                    got_any = True
                    last_rx = time.monotonic()
                    sys.stdout.write(rx_payload.decode("utf-8", errors="replace"))
                    sys.stdout.flush()
        return got_any


class TcpTransport:
    def __init__(self, host: str, port: int):
        self.host = host
        self.port = port
        self.mid = 100
        self.rx_buf = bytearray()
        # Probe UDP version first so ESP32 initializes TCP server & learns host IP
        udp = UdpTransport(host, port)
        try:
            udp.send_and_wait(CMD_VERSION, b"", timeout=1.5, retries=2)
        finally:
            udp.close()
        time.sleep(0.2)
        self.sock = socket.create_connection((host, port), timeout=3.0)
        self.sock.settimeout(0.5)

    def close(self):
        self.sock.close()

    def send_and_wait(self, cmd: int, payload: bytes = b"", timeout: float = 3.0, retries: int = 2):
        for _ in range(retries):
            mid = self.mid
            self.mid = (self.mid + 1) & 0x7FFF or 1
            pkt = build_z_packet(cmd, mid, payload, is_tcp=True, use_zlayer=True)
            self.sock.sendall(pkt)
            deadline = time.monotonic() + timeout
            while time.monotonic() < deadline:
                rem = max(0.05, deadline - time.monotonic())
                r, _, _ = select.select([self.sock], [], [], rem)
                if not r:
                    break
                chunk = self.sock.recv(4096)
                if not chunk:
                    break
                self.rx_buf.extend(chunk)
                for ptype, rx_mid, rx_crc, rx_cmd, rx_payload in parse_z_frames(self.rx_buf):
                    if ptype == PKT_NORMAL:
                        self.sock.sendall(build_z_ack(rx_mid, rx_crc, 16 + len(rx_payload)))
                        if rx_cmd == cmd:
                            return rx_payload
        return None


class UsbCdcTransport:
    def __init__(self, device: str, baud: int = 115200):
        import serial  # optional dependency, only needed for --usb
        self.ser = serial.Serial(device, baud, timeout=0.05)
        self.mid = 100
        self.rx_buf = bytearray()
        time.sleep(0.15)
        self._drain()

        # Check if already in binary Z-Layer mode before sending menu commands
        if self.send_and_wait(CMD_VERSION, b"", timeout=0.4, retries=1) is not None:
            return

        # Enter direct binary Z-Layer mode on STM32 USB-CDC (handle AT submenu if stuck)
        for _ in range(3):
            self.ser.write(b"u\r\n")
            self.ser.flush()
            buf = b""
            deadline = time.monotonic() + 0.8
            while time.monotonic() < deadline:
                chunk = self.ser.read(self.ser.in_waiting or 1)
                if chunk:
                    buf += chunk
                    if b"Z-Layer" in buf or b"Z-LAYER" in buf:
                        break
            if b"Z-Layer" in buf or b"Z-LAYER" in buf:
                break
            if b"at>" in buf:
                self.ser.write(b"exit\r\n")
                self.ser.flush()
                time.sleep(0.25)
                self._drain()
                continue
        time.sleep(0.05)
        self._drain()

    def _drain(self):
        self.rx_buf.clear()
        self.ser.reset_input_buffer()
        while True:
            n = getattr(self.ser, "in_waiting", 0)
            if not n:
                break
            self.ser.read(n)

    def close(self):
        self.ser.close()

    def send_and_wait(self, cmd: int, payload: bytes = b"", timeout: float = 3.0, retries: int = 3):
        for attempt in range(retries):
            if attempt > 0:
                self._drain()
            mid = self.mid
            self.mid = (self.mid + 1) & 0x7FFF or 1
            pkt = build_z_packet(cmd, mid, payload, is_tcp=False, use_zlayer=True)
            self.ser.write(pkt)
            self.ser.flush()
            deadline = time.monotonic() + timeout
            while time.monotonic() < deadline:
                chunk = self.ser.read(self.ser.in_waiting or 1)
                if chunk:
                    self.rx_buf.extend(chunk)
                    for ptype, _rx_mid, _rx_crc, rx_cmd, rx_payload in parse_z_frames(self.rx_buf):
                        if ptype == PKT_NORMAL and rx_cmd == cmd:
                            return rx_payload
        return None


def query_py_cfg(tr):
    """Query Gen3 Task 0055 Python staging/Sector 23 status (opcode 172)."""
    resp = tr.send_and_wait(CMD_PY_AUTO_CFG, b"\x00" * 28, timeout=1.5, retries=2)
    if resp is not None and len(resp) >= 28:
        _op, _st, _flags, _dly, _rep, int_len, spi_len, _runs, _prop = struct.unpack_from("<BBHIIIIIB", resp, 0)
        return int_len, spi_len
    return None


def connect_transport(args):
    if args.usb:
        return UsbCdcTransport(args.usb)
    if args.transport == "tcp":
        return TcpTransport(args.host, args.port)
    return UdpTransport(args.host, args.port)


def main() -> int:
    ap = argparse.ArgumentParser(description="Download and run a MicroPython script on OmniPy STM32F429")
    ap.add_argument("script", help="Path to MicroPython .py file")
    ap.add_argument("--host", default="192.168.0.2", help="STM32 Wi-Fi IP address (default: 192.168.0.2)")
    ap.add_argument("--port", type=int, default=15555, help="Z-Layer TCP/UDP port (default: 15555)")
    ap.add_argument("--transport", choices=["udp", "tcp"], default="udp", help="Wi-Fi transport (default: udp)")
    ap.add_argument("--usb", default="", help="Use USB-CDC serial device instead of Wi-Fi (e.g. /dev/ttyACM1)")
    ap.add_argument("--flash", action="store_true", help="Use Flash upload/run opcodes (162/163)")
    ap.add_argument("--no-reboot", action="store_true", help="Do not auto-reboot when Gen3 stages script in SPI Flash")
    ap.add_argument("--no-run", action="store_true", help="Upload script only without executing")
    ap.add_argument("--chunk", type=int, default=512, help="Download chunk size in bytes (default: 512)")
    ap.add_argument("--wait", type=float, default=6.0, help="Seconds to capture script output (default: 6.0)")
    ap.add_argument("--console", default="", help="Optional STM32 Debug6 UART console to capture (e.g. /dev/ttyUSB2)")
    ap.add_argument("--console-baud", type=int, default=921600, help="Debug console baud rate (default: 921600)")
    args = ap.parse_args()

    if not os.path.isfile(args.script):
        print(f"[ERROR] Script not found: {args.script}", file=sys.stderr)
        return 1

    with open(args.script, "rb") as f:
        py_bytes = f.read()

    if not py_bytes or len(py_bytes) > 131064:
        print(f"[ERROR] Script size {len(py_bytes)} out of valid range (1..131064 bytes)", file=sys.stderr)
        return 1

    # Optional STM32 Debug6 console capture thread
    console_lines = []
    console_done = threading.Event()
    console_stop = threading.Event()
    console_thread = None

    if args.console:
        import serial

        def _capture_console():
            try:
                with serial.Serial(args.console, args.console_baud, timeout=0.1) as ser:
                    ser.reset_input_buffer()
                    buf = ""
                    while not console_stop.is_set():
                        chunk = ser.read(4096)
                        if chunk:
                            text = chunk.decode("utf-8", errors="replace")
                            buf += text
                            while "\n" in buf:
                                line, buf = buf.split("\n", 1)
                                clean = line.rstrip("\r").replace("\x00", "")
                                console_lines.append(clean)
                                print(f"[STM32] {clean}", flush=True)
                                if "MicroPython execution" in clean and "finished" in clean:
                                    console_done.set()
            except Exception as exc:
                print(f"[WARN] Console capture error on {args.console}: {exc}", file=sys.stderr)

        console_thread = threading.Thread(target=_capture_console, daemon=True)
        console_thread.start()
        time.sleep(0.15)

    # Connect transport
    if args.usb:
        print(f"[*] Connecting via USB-CDC: {args.usb} ...", flush=True)
    elif args.transport == "tcp":
        print(f"[*] Connecting via Wi-Fi Z-TCP: {args.host}:{args.port} ...", flush=True)
    else:
        print(f"[*] Connecting via Wi-Fi Z-UDP: {args.host}:{args.port} ...", flush=True)
    tr = connect_transport(args)

    try:
        ver = tr.send_and_wait(CMD_VERSION, b"", timeout=2.0, retries=3)
        if ver is not None:
            ver_txt = ver.split(b"\x00", 1)[0].decode("utf-8", errors="replace").strip()
            print(f"[+] Target connected (version response: {ver_txt or f'{len(ver)} bytes'})", flush=True)
        else:
            print("[!] Warning: no version reply (continuing upload anyway)...", flush=True)

        # Upload script in chunks
        wr_cmd = CMD_FLASH_PY_WR if args.flash else CMD_PY_WRITE
        run_cmd = CMD_FLASH_PY_RUN if args.flash else CMD_RUN_PY
        mode_lbl = "Flash" if args.flash else "RAM"

        total = len(py_bytes)
        chunk_sz = max(64, min(1024, args.chunk))
        offset = 0
        print(f"[*] Uploading {os.path.basename(args.script)} ({total} bytes) to STM32 {mode_lbl}...", flush=True)

        while offset < total:
            chunk = py_bytes[offset : offset + chunk_sz]
            hdr = struct.pack("<IHHI", offset, len(chunk), z_crc(chunk), total)
            resp = tr.send_and_wait(wr_cmd, hdr + chunk, timeout=3.0, retries=4)
            if resp is None:
                print(f"[ERROR] Upload failed at offset {offset}/{total}", file=sys.stderr)
                return 2
            offset += len(chunk)
            time.sleep(0.02)

        print(f"[+] Upload complete ({total} bytes).", flush=True)

        # On Gen3 (Task 0055) firmware, uploaded scripts stage in External SPI Flash
        # and require a reboot so the bootloader installs them into Internal Flash Sector 23.
        py_cfg = query_py_cfg(tr)
        if py_cfg is not None and py_cfg[1] > 0 and not args.no_reboot:
            print(f"[*] Gen3 SPI staging detected ({py_cfg[1]} B); rebooting STM32 to install into Sector 23...", flush=True)
            try:
                tr.send_and_wait(CMD_REBOOT, b"", timeout=1.0, retries=1)
            except Exception:
                pass  # USB-CDC / TCP disconnects immediately when target reboots
            try:
                tr.close()
            except Exception:
                pass
            tr = None
            time.sleep(2.5)
            reconnected = False
            deadline = time.monotonic() + 25.0
            while time.monotonic() < deadline:
                try:
                    if args.usb and not os.path.exists(args.usb):
                        time.sleep(0.3)
                        continue
                    tr = connect_transport(args)
                    v2 = tr.send_and_wait(CMD_VERSION, b"", timeout=1.2, retries=1)
                    if v2 is not None:
                        reconnected = True
                        break
                    tr.close()
                    tr = None
                except Exception:
                    if tr is not None:
                        try:
                            tr.close()
                        except Exception:
                            pass
                        tr = None
                time.sleep(0.5)
            if not reconnected or tr is None:
                print("[ERROR] Timed out waiting for STM32 to reboot!", file=sys.stderr)
                return 5
            post_cfg = query_py_cfg(tr)
            if post_cfg is not None:
                print(f"[+] Reboot complete (Sector 23={post_cfg[0]} B, SPI staging={post_cfg[1]} B).", flush=True)
            else:
                print("[+] Reboot complete.", flush=True)

        if args.no_run:
            return 0

        console_done.clear()
        print(f"[*] Executing script on STM32...", flush=True)
        resp = tr.send_and_wait(run_cmd, b"", timeout=3.0, retries=3)
        if resp is None:
            print("[ERROR] Run command timed out!", file=sys.stderr)
            return 3
        print("[+] Execution triggered on STM32!", flush=True)

        if args.console:
            console_done.wait(timeout=args.wait)
            time.sleep(0.25)
            if any(("Traceback (most recent call last):" in ln or
                    "MemoryError:" in ln or "SyntaxError:" in ln)
                   for ln in console_lines):
                print("[ERROR] MicroPython script raised an exception!", file=sys.stderr)
                return 4
        elif isinstance(tr, UdpTransport) and args.wait > 0:
            print(f"[*] Listening for live MicroPython pylog output (up to {args.wait:.1f}s)...", flush=True)
            tr.listen_pylog(args.wait)
        elif args.wait > 0:
            time.sleep(args.wait)

        return 0
    finally:
        if tr is not None:
            tr.close()
        if console_thread is not None:
            console_stop.set()
            console_thread.join(timeout=1.0)


if __name__ == "__main__":
    sys.exit(main())
