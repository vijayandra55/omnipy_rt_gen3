#!/usr/bin/env python3
"""
OmniPy Remote JTAG, Flash Programmer, Debugger & Debug6 UART Client (JLayer v1)
Connects to the external C++ JLayer server on TCP port 15554 (separate from
ESP32 Z-Layer port 15555).

Designed for STM32F429 learners to:
  - Erase and flash bare-metal STM32F4 binaries into internal Flash (0x08000000)
  - Verify flash via IEEE CRC32
  - Reset (run or reset-and-halt at entry vector)
  - Halt, run, single-step, and set/delete hardware breakpoints
  - Inspect, modify, and live-watch Cortex-M4 CPU registers
  - Read/write memory and peripheral registers
  - Stream, read, clear, and inject Debug6 UART (USART6 @ 0x40011400)
  - Restore the original 105C factory firmware at any time
"""

import argparse
import configparser
import os
import shlex
import socket
import struct
import sys
import threading
import time
import zlib

# JLayer v1 constants
JLAYER_MAGIC = b"JL"
JLAYER_VERSION = 1
JLAYER_DEFAULT_PORT = 15554

JLAYER_FLAG_RESPONSE = 0x01
JLAYER_FLAG_EVENT = 0x02
JLAYER_FLAG_ERROR = 0x04

HDR_FMT = "<2sBBHHII"
HDR_SIZE = struct.calcsize(HDR_FMT)  # 16 bytes

REGS_FMT = "<24I"
REGS_SIZE = struct.calcsize(REGS_FMT)  # 96 bytes

# Commands
JCMD_PING = 0x0001
JCMD_INFO = 0x0002
JCMD_JTAG_SCAN = 0x0003

JCMD_FLASH_ERASE = 0x0010
JCMD_FLASH_WRITE = 0x0011
JCMD_FLASH_VERIFY = 0x0012
JCMD_FLASH_READ = 0x0013
JCMD_FLASH_RESTORE = 0x0014

JCMD_CPU_HALT = 0x0020
JCMD_CPU_RUN = 0x0021
JCMD_CPU_RESET = 0x0022
JCMD_CPU_STEP = 0x0023
JCMD_CPU_REGS_READ = 0x0024
JCMD_CPU_REG_WRITE = 0x0025
JCMD_REG_WATCH = 0x0026

JCMD_BP_SET = 0x0030
JCMD_BP_DEL = 0x0031
JCMD_BP_CLEAR = 0x0032
JCMD_BP_LIST = 0x0033

JCMD_MEM_READ = 0x0040
JCMD_MEM_WRITE = 0x0041

JCMD_UART6_READ = 0x0050
JCMD_UART6_SUBSCRIBE = 0x0051
JCMD_UART6_WRITE = 0x0052
JCMD_UART6_CLEAR = 0x0053

JCMD_RAW_JTAG = 0x0060

# Async events
JEVT_UART6_DATA = 0x8001
JEVT_CPU_STOPPED = 0x8002
JEVT_REG_WATCH = 0x8003

STOP_REASONS = {
    0: "RUNNING",
    1: "HALTED",
    2: "STEP",
    3: "BREAKPOINT",
    4: "RESET",
}

REG_NAMES = {
    "r0": 0, "r1": 1, "r2": 2, "r3": 3,
    "r4": 4, "r5": 5, "r6": 6, "r7": 7,
    "r8": 8, "r9": 9, "r10": 10, "r11": 11,
    "r12": 12, "sp": 13, "r13": 13,
    "lr": 14, "r14": 14,
    "pc": 15, "r15": 15,
    "xpsr": 16,
}


def parse_int(s: str) -> int:
    return int(s, 0)


def crc32_ieee(data: bytes) -> int:
    if not data:
        return 0
    return zlib.crc32(data) & 0xFFFFFFFF


def unpack_regs(payload: bytes) -> dict:
    if len(payload) < REGS_SIZE:
        raise ValueError(f"Short JLayerRegs payload: {len(payload)} < {REGS_SIZE}")
    vals = struct.unpack(REGS_FMT, payload[:REGS_SIZE])
    return {
        "r": list(vals[:16]),
        "xpsr": vals[16],
        "msp": vals[17],
        "psp": vals[18],
        "primask": vals[19],
        "control": vals[20],
        "insn": vals[21],
        "halted": vals[22],
        "stop_reason": vals[23],
    }


def decode_xpsr_flags(xpsr: int) -> str:
    bits = [
        ("N", 31),
        ("Z", 30),
        ("C", 29),
        ("V", 28),
        ("Q", 27),
        ("T", 24),
    ]
    out = []
    for name, bit in bits:
        out.append(name if (xpsr & (1 << bit)) else name.lower())
    ipsr = xpsr & 0x1FF
    return "".join(out) + f" IPSR={ipsr}"


def format_regs(regs: dict, prev: dict = None, use_color: bool = None) -> str:
    if use_color is None:
        use_color = sys.stdout.isatty()

    def fmt_val(name: str, val: int, old_val=None) -> str:
        changed = (old_val is not None) and (old_val != val)
        s = f"{name:<4s}=0x{val:08X}"
        if changed:
            if use_color:
                return f"\033[1;33m{s}*\033[0m"
            return f"{s}*"
        return s + " "

    r = regs["r"]
    pr = prev["r"] if prev else None
    labels = [
        "R0", "R1", "R2", "R3",
        "R4", "R5", "R6", "R7",
        "R8", "R9", "R10", "R11",
        "R12", "SP", "LR", "PC",
    ]
    lines = []
    state = "HALTED" if regs["halted"] else "RUNNING"
    reason = STOP_REASONS.get(regs["stop_reason"], str(regs["stop_reason"]))
    lines.append(
        f"CPU: {state} ({reason})  "
        f"PC=0x{r[15]:08X}  INSN=0x{regs['insn']:08X}  "
        f"xPSR=0x{regs['xpsr']:08X} [{decode_xpsr_flags(regs['xpsr'])}]"
    )
    for row in range(0, 16, 4):
        cols = []
        for idx in range(row, row + 4):
            cols.append(fmt_val(labels[idx], r[idx], pr[idx] if pr else None))
        lines.append("  " + "  ".join(cols))
    lines.append(
        "  "
        + "  ".join([
            fmt_val("MSP", regs["msp"], prev["msp"] if prev else None),
            fmt_val("PSP", regs["psp"], prev["psp"] if prev else None),
            fmt_val("PMK", regs["primask"], prev["primask"] if prev else None),
            fmt_val("CTL", regs["control"], prev["control"] if prev else None),
        ])
    )
    return "\n".join(lines)


def hexdump(addr: int, data: bytes) -> str:
    lines = []
    for off in range(0, len(data), 16):
        chunk = data[off:off + 16]
        hex_part = " ".join(f"{b:02x}" for b in chunk)
        ascii_part = "".join(chr(b) if 32 <= b < 127 else "." for b in chunk)
        lines.append(f"0x{addr + off:08X}: {hex_part:<47s}  |{ascii_part}|")
    return "\n".join(lines)


class JLayerError(RuntimeError):
    pass


class JLayerClient:
    """Thread-safe JLayer v1 TCP client supporting request/response and async events."""

    def __init__(self, host: str = "127.0.0.1", port: int = JLAYER_DEFAULT_PORT, timeout: float = 15.0):
        self.host = host
        self.port = port
        self.timeout = timeout
        self._sock = None
        self._send_lock = threading.Lock()
        self._pending_lock = threading.Lock()
        self._pending = {}  # seq -> (Event, holder_dict)
        self._seq = 1
        self._running = False
        self._reader_thread = None

        self.on_uart6 = None
        self.on_cpu_stopped = None
        self.on_reg_watch = None
        self.on_disconnect = None

    def connect(self):
        sock = socket.create_connection((self.host, self.port), timeout=self.timeout)
        sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        sock.settimeout(0.5)
        self._sock = sock
        self._running = True
        self._reader_thread = threading.Thread(target=self._reader_loop, daemon=True)
        self._reader_thread.start()

    def close(self):
        self._running = False
        sock = self._sock
        self._sock = None
        if sock is not None:
            try:
                sock.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass
            try:
                sock.close()
            except OSError:
                pass
        if self._reader_thread and self._reader_thread.is_alive():
            self._reader_thread.join(timeout=1.5)

    def __enter__(self):
        self.connect()
        return self

    def __exit__(self, exc_type, exc, tb):
        self.close()

    def _recv_exact(self, n: int) -> bytes:
        buf = bytearray()
        while len(buf) < n and self._running:
            try:
                chunk = self._sock.recv(n - len(buf))
            except socket.timeout:
                continue
            except OSError:
                return b""
            if not chunk:
                return b""
            buf.extend(chunk)
        return bytes(buf) if len(buf) == n else b""

    def _reader_loop(self):
        try:
            while self._running:
                hdr_bytes = self._recv_exact(HDR_SIZE)
                if not hdr_bytes:
                    break
                magic, ver, flags, cmd, seq, plen, crc = struct.unpack(HDR_FMT, hdr_bytes)
                if magic != JLAYER_MAGIC or ver != JLAYER_VERSION:
                    break
                payload = self._recv_exact(plen) if plen > 0 else b""
                if plen > 0 and len(payload) != plen:
                    break
                if plen > 0 and crc != 0 and crc32_ieee(payload) != crc:
                    continue

                if flags & JLAYER_FLAG_EVENT:
                    self._dispatch_event(cmd, payload)
                else:
                    with self._pending_lock:
                        entry = self._pending.pop(seq, None)
                    if entry is not None:
                        ev, box = entry
                        box["flags"] = flags
                        box["cmd"] = cmd
                        box["payload"] = payload
                        ev.set()
        finally:
            self._running = False
            with self._pending_lock:
                for _, (ev, box) in list(self._pending.items()):
                    box["error"] = "Connection closed"
                    ev.set()
                self._pending.clear()
            if self.on_disconnect:
                try:
                    self.on_disconnect()
                except Exception:
                    pass

    def _dispatch_event(self, cmd: int, payload: bytes):
        if cmd == JEVT_UART6_DATA and len(payload) >= 8:
            seq = struct.unpack("<Q", payload[:8])[0]
            data = payload[8:]
            if self.on_uart6:
                self.on_uart6(seq, data)
        elif cmd == JEVT_CPU_STOPPED and len(payload) >= REGS_SIZE:
            regs = unpack_regs(payload)
            if self.on_cpu_stopped:
                self.on_cpu_stopped(regs)
        elif cmd == JEVT_REG_WATCH and len(payload) >= REGS_SIZE:
            regs = unpack_regs(payload)
            if self.on_reg_watch:
                self.on_reg_watch(regs)

    def request(self, cmd: int, payload: bytes = b"", timeout: float = None) -> bytes:
        if not self._running or self._sock is None:
            raise JLayerError("Not connected")
        if timeout is None:
            timeout = self.timeout

        ev = threading.Event()
        box = {}
        with self._pending_lock:
            seq = self._seq
            self._seq = (self._seq + 1) & 0xFFFF
            if self._seq == 0:
                self._seq = 1
            self._pending[seq] = (ev, box)

        hdr = struct.pack(
            HDR_FMT,
            JLAYER_MAGIC,
            JLAYER_VERSION,
            0,
            cmd,
            seq,
            len(payload),
            crc32_ieee(payload),
        )
        try:
            with self._send_lock:
                self._sock.sendall(hdr + payload)
        except OSError as exc:
            with self._pending_lock:
                self._pending.pop(seq, None)
            raise JLayerError(f"Send failed: {exc}") from exc

        if not ev.wait(timeout):
            with self._pending_lock:
                self._pending.pop(seq, None)
            raise JLayerError(f"Timed out waiting for response to cmd 0x{cmd:04X}")

        if "error" in box:
            raise JLayerError(box["error"])
        if box["flags"] & JLAYER_FLAG_ERROR:
            msg = box["payload"].decode("utf-8", errors="replace")
            raise JLayerError(msg)
        return box["payload"]

    # High-level API
    def ping(self) -> str:
        return self.request(JCMD_PING).decode("utf-8", errors="replace")

    def info(self) -> str:
        return self.request(JCMD_INFO).decode("utf-8", errors="replace")

    def scan(self) -> str:
        return self.request(JCMD_JTAG_SCAN).decode("utf-8", errors="replace")

    def flash_erase_all(self) -> str:
        return self.request(JCMD_FLASH_ERASE, struct.pack("<BII", 0, 0, 0), timeout=20.0).decode("utf-8", errors="replace")

    def flash_erase_sector(self, sector: int) -> str:
        return self.request(JCMD_FLASH_ERASE, struct.pack("<BII", 1, sector, 0), timeout=20.0).decode("utf-8", errors="replace")

    def flash_erase_range(self, addr: int, length: int) -> str:
        return self.request(JCMD_FLASH_ERASE, struct.pack("<BII", 2, addr, length), timeout=20.0).decode("utf-8", errors="replace")

    def flash_write(self, addr: int, data: bytes) -> int:
        resp = self.request(JCMD_FLASH_WRITE, struct.pack("<I", addr) + data, timeout=30.0)
        return struct.unpack("<I", resp[:4])[0]

    def flash_verify_crc(self, addr: int, length: int) -> int:
        resp = self.request(JCMD_FLASH_VERIFY, struct.pack("<II", addr, length))
        return struct.unpack("<I", resp[:4])[0]

    def flash_read(self, addr: int, length: int) -> bytes:
        return self.request(JCMD_FLASH_READ, struct.pack("<II", addr, length))

    def flash_restore(self) -> str:
        return self.request(JCMD_FLASH_RESTORE).decode("utf-8", errors="replace")

    def halt(self) -> dict:
        return unpack_regs(self.request(JCMD_CPU_HALT))

    def run(self) -> str:
        return self.request(JCMD_CPU_RUN).decode("utf-8", errors="replace")

    def reset(self, halt: bool = False):
        resp = self.request(JCMD_CPU_RESET, struct.pack("<B", 1 if halt else 0))
        if halt:
            return unpack_regs(resp)
        return resp.decode("utf-8", errors="replace")

    def step(self, count: int = 1) -> dict:
        return unpack_regs(self.request(JCMD_CPU_STEP, struct.pack("<I", count), timeout=20.0))

    def regs(self) -> dict:
        return unpack_regs(self.request(JCMD_CPU_REGS_READ))

    def set_reg(self, reg_id: int, value: int) -> str:
        return self.request(JCMD_CPU_REG_WRITE, struct.pack("<II", reg_id, value)).decode("utf-8", errors="replace")

    def reg_watch(self, interval_ms: int) -> int:
        resp = self.request(JCMD_REG_WATCH, struct.pack("<I", interval_ms))
        return struct.unpack("<I", resp[:4])[0]

    def bp_set(self, addr: int) -> int:
        resp = self.request(JCMD_BP_SET, struct.pack("<I", addr))
        return struct.unpack("<I", resp[:4])[0]

    def bp_del(self, addr: int) -> int:
        resp = self.request(JCMD_BP_DEL, struct.pack("<I", addr))
        return struct.unpack("<I", resp[:4])[0]

    def bp_clear(self) -> str:
        return self.request(JCMD_BP_CLEAR).decode("utf-8", errors="replace")

    def bp_list(self) -> list:
        resp = self.request(JCMD_BP_LIST)
        if len(resp) < 4:
            return []
        count = struct.unpack("<I", resp[:4])[0]
        addrs = []
        for i in range(count):
            off = 4 + i * 4
            if off + 4 <= len(resp):
                addrs.append(struct.unpack("<I", resp[off:off + 4])[0])
        return addrs

    def mem_read(self, addr: int, length: int) -> bytes:
        return self.request(JCMD_MEM_READ, struct.pack("<II", addr, length))

    def mem_write(self, addr: int, data: bytes) -> int:
        resp = self.request(JCMD_MEM_WRITE, struct.pack("<I", addr) + data)
        return struct.unpack("<I", resp[:4])[0]

    def uart6_read(self, since_seq: int = 0, max_len: int = 16384):
        resp = self.request(JCMD_UART6_READ, struct.pack("<QI", since_seq, max_len))
        next_seq = struct.unpack("<Q", resp[:8])[0]
        return next_seq, resp[8:]

    def uart6_subscribe(self, enable: bool = True, include_history: bool = False) -> int:
        resp = self.request(JCMD_UART6_SUBSCRIBE, struct.pack("<BB", 1 if enable else 0, 1 if include_history else 0))
        return struct.unpack("<Q", resp[:8])[0]

    def uart6_write(self, data: bytes) -> int:
        resp = self.request(JCMD_UART6_WRITE, data)
        return struct.unpack("<I", resp[:4])[0]

    def uart6_clear(self) -> str:
        return self.request(JCMD_UART6_CLEAR).decode("utf-8", errors="replace")

    def raw_jtag(self, cmd_line: str) -> str:
        return self.request(JCMD_RAW_JTAG, cmd_line.encode("utf-8")).decode("utf-8", errors="replace")


def resolve_reg_id(token: str) -> int:
    low = token.lower()
    if low in REG_NAMES:
        return REG_NAMES[low]
    val = parse_int(token)
    if 0 <= val <= 16:
        return val
    raise ValueError(f"Unknown register '{token}' (use r0..r12, sp, lr, pc, xpsr, or 0..16)")


def do_flash_file(cli: JLayerClient, bin_path: str, addr: int, erase: bool, verify: bool, reset_mode: str):
    with open(bin_path, "rb") as f:
        data = f.read()
    if not data:
        raise JLayerError(f"Binary file is empty: {bin_path}")

    print(f"Image: {bin_path} ({len(data)} bytes, target 0x{addr:08X})")
    if addr == 0x08000000 and len(data) >= 8:
        sp, reset_vec = struct.unpack("<II", data[:8])
        print(f"  Vector table: Initial SP=0x{sp:08X}, Reset_Handler=0x{reset_vec:08X} (Thumb entry 0x{reset_vec & ~1:08X})")

    cli.halt()
    if erase:
        print(f"  Erasing flash range 0x{addr:08X} ({len(data)} bytes)...")
        print("  " + cli.flash_erase_range(addr, len(data)))

    t0 = time.monotonic()
    written = cli.flash_write(addr, data)
    dt = time.monotonic() - t0
    print(f"  Programmed {written} bytes in {dt:.3f}s")

    if verify:
        local_crc = crc32_ieee(data)
        target_crc = cli.flash_verify_crc(addr, len(data))
        if local_crc != target_crc:
            raise JLayerError(f"CRC32 MISMATCH! local=0x{local_crc:08X} target=0x{target_crc:08X}")
        print(f"  Verify OK: CRC32=0x{target_crc:08X}")

    if reset_mode == "halt":
        regs = cli.reset(halt=True)
        print("  Reset & halted at entry vector:")
        print(format_regs(regs))
    elif reset_mode == "run":
        print("  " + cli.reset(halt=False))


def run_interactive_debugger(cli: JLayerClient):
    print("OmniPy STM32F429 Remote JTAG Debugger (JLayer v1)")
    print("Type 'help' for commands. Live Debug6 UART (USART6) streaming is ON.\n")

    print_lock = threading.Lock()
    last_regs = [None]
    uart_enabled = [True]

    def on_uart(seq: int, data: bytes):
        if not uart_enabled[0]:
            return
        text = data.decode("utf-8", errors="replace")
        with print_lock:
            sys.stdout.write(f"\n[UART6] {text}")
            if not text.endswith("\n"):
                sys.stdout.write("\n")
            sys.stdout.write("jtag> ")
            sys.stdout.flush()

    def on_stop(regs: dict):
        with print_lock:
            reason = STOP_REASONS.get(regs["stop_reason"], str(regs["stop_reason"]))
            sys.stdout.write(f"\n[CPU STOPPED: {reason} @ PC=0x{regs['r'][15]:08X}]\n")
            sys.stdout.write(format_regs(regs, last_regs[0]) + "\n")
            last_regs[0] = regs
            sys.stdout.write("jtag> ")
            sys.stdout.flush()

    def on_watch(regs: dict):
        with print_lock:
            sys.stdout.write("\n[REG WATCH]\n")
            sys.stdout.write(format_regs(regs, last_regs[0]) + "\n")
            last_regs[0] = regs
            sys.stdout.write("jtag> ")
            sys.stdout.flush()

    cli.on_uart6 = on_uart
    cli.on_cpu_stopped = on_stop
    cli.on_reg_watch = on_watch

    try:
        print(cli.info())
        cli.uart6_subscribe(enable=True, include_history=False)
        last_regs[0] = cli.regs()
        print(format_regs(last_regs[0]))
    except JLayerError as exc:
        print(f"Init warning: {exc}")

    help_text = """Commands:
  info | scan | ping                 Target & JTAG TAP chain info
  erase [all | sector N | addr len]  Erase internal STM32F4 flash
  flash <file.bin> [addr] [run|halt] Erase, program, CRC-verify, and optionally reset
  restore                            Restore default 105C firmware and reboot
  halt | h                           Halt Cortex-M4 CPU
  run | c                            Resume execution
  reset [halt]                       Reset STM32F4 (or reset & halt at entry vector)
  step [N] | s [N]                   Single-step N instructions (shows register diffs)
  regs | r                           Show CPU registers (R0-R15, xPSR, MSP, PSP, INSN)
  setreg <reg> <val>                 Write CPU register (e.g. setreg r0 0x1234)
  watch <ms>                         Live register watch every <ms> ms (0 = off)
  bp <addr>                          Set hardware breakpoint
  bpd <addr>                         Delete hardware breakpoint
  bpl                                List active breakpoints
  bpc                                Clear all breakpoints
  x <addr> [len]                     Read/hexdump memory or peripheral registers
  w32 <addr> <val>                   Write 32-bit word to memory/peripheral register
  uart [on|off|hist|clear|send ...]  Control Debug6 UART (USART6) stream/input
  raw <qemu_jtag_cmd>                Send raw QEMU JTAG/BSR command
  quit | q                           Exit debugger"""

    while True:
        try:
            line = input("jtag> ").strip()
        except (EOFError, KeyboardInterrupt):
            print()
            break
        if not line:
            continue
        try:
            parts = shlex.split(line)
        except ValueError as exc:
            print(f"Parse error: {exc}")
            continue

        op = parts[0].lower()
        args = parts[1:]
        try:
            if op in ("quit", "q", "exit"):
                break
            elif op in ("help", "?"):
                print(help_text)
            elif op == "ping":
                print(cli.ping())
            elif op == "info":
                print(cli.info())
            elif op == "scan":
                print(cli.scan())
            elif op == "erase":
                if not args or args[0].lower() == "all":
                    print(cli.flash_erase_all())
                elif args[0].lower() == "sector" and len(args) >= 2:
                    print(cli.flash_erase_sector(parse_int(args[1])))
                elif len(args) >= 2:
                    print(cli.flash_erase_range(parse_int(args[0]), parse_int(args[1])))
                else:
                    print("Usage: erase [all | sector N | <addr> <len>]")
            elif op == "flash":
                if not args:
                    print("Usage: flash <file.bin> [addr] [run|halt]")
                    continue
                path = args[0]
                addr = 0x08000000
                rmode = "halt"
                for a in args[1:]:
                    if a.lower() in ("run", "halt", "none"):
                        rmode = a.lower()
                    else:
                        addr = parse_int(a)
                do_flash_file(cli, path, addr, erase=True, verify=True, reset_mode=rmode)
                if rmode == "halt":
                    last_regs[0] = cli.regs()
            elif op == "restore":
                print(cli.flash_restore())
            elif op in ("halt", "h"):
                regs = cli.halt()
                print(format_regs(regs, last_regs[0]))
                last_regs[0] = regs
            elif op in ("run", "c", "cont"):
                print(cli.run())
            elif op == "reset":
                halt_after = (len(args) >= 1 and args[0].lower() == "halt")
                res = cli.reset(halt=halt_after)
                if halt_after:
                    print(format_regs(res, last_regs[0]))
                    last_regs[0] = res
                else:
                    print(res)
            elif op in ("step", "s", "si"):
                cnt = parse_int(args[0]) if args else 1
                regs = cli.step(cnt)
                print(format_regs(regs, last_regs[0]))
                last_regs[0] = regs
            elif op in ("regs", "r"):
                regs = cli.regs()
                print(format_regs(regs, last_regs[0]))
                last_regs[0] = regs
            elif op == "setreg":
                if len(args) < 2:
                    print("Usage: setreg <reg> <val>")
                    continue
                rid = resolve_reg_id(args[0])
                print(cli.set_reg(rid, parse_int(args[1])))
            elif op == "watch":
                ms = parse_int(args[0]) if args else 250
                actual = cli.reg_watch(ms)
                print(f"Register watch {'enabled every ' + str(actual) + 'ms' if actual else 'disabled'}")
            elif op == "bp":
                if not args:
                    print("Usage: bp <addr>")
                    continue
                aligned = cli.bp_set(parse_int(args[0]))
                print(f"Breakpoint set at 0x{aligned:08X}")
            elif op == "bpd":
                if not args:
                    print("Usage: bpd <addr>")
                    continue
                aligned = cli.bp_del(parse_int(args[0]))
                print(f"Breakpoint removed at 0x{aligned:08X}")
            elif op == "bpl":
                bps = cli.bp_list()
                if not bps:
                    print("No breakpoints set.")
                else:
                    for i, b in enumerate(bps):
                        print(f"  [{i}] 0x{b:08X}")
            elif op == "bpc":
                print(cli.bp_clear())
            elif op in ("x", "mem"):
                if not args:
                    print("Usage: x <addr> [len]")
                    continue
                addr = parse_int(args[0])
                length = parse_int(args[1]) if len(args) >= 2 else 64
                data = cli.mem_read(addr, length)
                print(hexdump(addr, data))
            elif op == "w32":
                if len(args) < 2:
                    print("Usage: w32 <addr> <val>")
                    continue
                addr = parse_int(args[0])
                val = parse_int(args[1])
                n = cli.mem_write(addr, struct.pack("<I", val))
                print(f"Wrote {n} bytes (0x{val:08X}) to 0x{addr:08X}")
            elif op == "uart":
                sub = args[0].lower() if args else "hist"
                if sub == "on":
                    uart_enabled[0] = True
                    cli.uart6_subscribe(True, False)
                    print("Debug6 UART live streaming enabled.")
                elif sub == "off":
                    uart_enabled[0] = False
                    cli.uart6_subscribe(False, False)
                    print("Debug6 UART live streaming disabled.")
                elif sub == "clear":
                    print(cli.uart6_clear())
                elif sub == "send":
                    text = " ".join(args[1:]) + "\r\n"
                    n = cli.uart6_write(text.encode("utf-8"))
                    print(f"Injected {n} bytes to USART6 RX.")
                elif sub == "hist":
                    seq, data = cli.uart6_read(0, 16384)
                    print(f"--- Debug6 UART buffer ({len(data)} bytes, seq={seq}) ---")
                    sys.stdout.write(data.decode("utf-8", errors="replace"))
                    if data and not data.endswith(b"\n"):
                        print()
                else:
                    print("Usage: uart [on|off|hist|clear|send <text>]")
            elif op == "raw":
                if not args:
                    print("Usage: raw <qemu_jtag_cmd>")
                    continue
                print(cli.raw_jtag(" ".join(args)))
            else:
                print(f"Unknown command '{op}'. Type 'help' for usage.")
        except (JLayerError, ValueError, OSError) as exc:
            print(f"Error: {exc}")


def load_emulator_ini(explicit_path: str = None):
    """Load default emulator host & JTAG port from emulator.ini."""
    host = "127.0.0.1"
    port = JLAYER_DEFAULT_PORT
    candidates = []
    if explicit_path:
        candidates.append(explicit_path)
    else:
        env_ini = os.environ.get("OMNIPY_EMU_INI", "").strip()
        if env_ini:
            candidates.append(env_ini)
        script_dir = os.path.dirname(os.path.abspath(__file__))
        candidates.extend([
            os.path.join(os.getcwd(), "emulator.ini"),
            os.path.join(os.getcwd(), "..", "emulator.ini"),
            os.path.join(os.getcwd(), "..", "..", "emulator.ini"),
            os.path.join(script_dir, "..", "emulator.ini"),
        ])

    ini_path = None
    for cand in candidates:
        if cand and os.path.isfile(cand):
            ini_path = cand
            break
    if not ini_path:
        return host, port, None

    cp = configparser.ConfigParser(inline_comment_prefixes=("#", ";"))
    cp.read(ini_path)
    emu_ip = cp.get("Emulator", "IP", fallback="").strip()
    jtag_host = cp.get("JTAG", "Host", fallback="").strip()
    if jtag_host:
        host = jtag_host
    elif emu_ip:
        host = emu_ip
    jtag_port_str = cp.get("JTAG", "Port", fallback="").strip()
    if jtag_port_str:
        try:
            p = int(jtag_port_str, 0)
            if 1 <= p <= 65535:
                port = p
        except ValueError:
            pass
    return host, port, ini_path


def build_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(
        description="OmniPy STM32F429 Remote JTAG, Flash & Debug6 UART Client (JLayer v1, Port 15554)"
    )
    p.add_argument("--ini", default=None, help="Path to emulator.ini (auto-discovered by default)")
    p.add_argument("--host", default=None, help="Remote JLayer server host (default from emulator.ini or 127.0.0.1)")
    p.add_argument("--port", type=int, default=None, help="Remote JLayer TCP port (default from emulator.ini or 15554)")
    p.add_argument("--timeout", type=float, default=15.0, help="Command timeout in seconds (default: 15)")

    sub = p.add_subparsers(dest="command", required=True)

    sub.add_parser("ping", help="Ping Port 15554 server and QEMU JTAG backend")
    sub.add_parser("info", help="Show target STM32F429 device & memory map info")
    sub.add_parser("scan", help="Scan JTAG TAP chain")

    pe = sub.add_parser("erase", help="Erase internal STM32F429 Flash")
    eg = pe.add_mutually_exclusive_group(required=True)
    eg.add_argument("--all", action="store_true", help="Mass erase all 2MB internal flash")
    eg.add_argument("--sector", type=parse_int, help="Erase single STM32F429 sector (0..23)")
    eg.add_argument("--range", nargs=2, metavar=("ADDR", "LEN"), help="Erase address range")

    pf = sub.add_parser("flash", help="Program raw binary into STM32F429 internal Flash")
    pf.add_argument("bin_file", help="Path to raw .bin image")
    pf.add_argument("--addr", type=parse_int, default=0x08000000, help="Flash target address (default: 0x08000000)")
    pf.add_argument("--no-erase", action="store_true", help="Skip pre-erase of target range")
    pf.add_argument("--no-verify", action="store_true", help="Skip CRC32 verification")
    rg = pf.add_mutually_exclusive_group()
    rg.add_argument("--reset", action="store_true", help="Reset and run immediately after programming")
    rg.add_argument("--reset-halt", action="store_true", help="Reset and halt at learner entry vector after programming")

    pv = sub.add_parser("verify", help="Verify flash range CRC32 against a local binary")
    pv.add_argument("bin_file", help="Path to raw .bin image")
    pv.add_argument("--addr", type=parse_int, default=0x08000000, help="Flash start address (default: 0x08000000)")

    pr = sub.add_parser("read", help="Read flash/memory bytes")
    pr.add_argument("addr", type=parse_int, help="Start address")
    pr.add_argument("length", type=parse_int, help="Byte count")
    pr.add_argument("--out", help="Write raw bytes to file instead of hexdump")

    sub.add_parser("restore", help="Restore default 105C factory kernel firmware and reset")

    sub.add_parser("halt", help="Halt Cortex-M4 CPU and print registers")

    prun = sub.add_parser("run", help="Resume Cortex-M4 execution")
    prun.add_argument("--wait-stop", type=float, default=0.0, help="Wait up to N seconds for a breakpoint/halt event")

    prst = sub.add_parser("reset", help="Reset STM32F429 target")
    prst.add_argument("--halt", action="store_true", help="Halt immediately at Reset_Handler entry vector")

    pstep = sub.add_parser("step", help="Single-step Cortex-M4 instructions")
    pstep.add_argument("count", nargs="?", type=parse_int, default=1, help="Number of instructions to step (default: 1)")

    sub.add_parser("regs", help="Read and display Cortex-M4 registers")

    psr = sub.add_parser("setreg", help="Write a Cortex-M4 CPU register")
    psr.add_argument("reg", help="Register name (r0..r12, sp, lr, pc, xpsr) or ID (0..16)")
    psr.add_argument("value", type=parse_int, help="32-bit value")

    pw = sub.add_parser("watch", help="Stream live CPU register updates")
    pw.add_argument("--interval", type=int, default=250, help="Watch poll interval in ms (default: 250)")
    pw.add_argument("--duration", type=float, default=0.0, help="Optional duration in seconds (0 = until Ctrl-C)")

    pbp = sub.add_parser("bp", help="Hardware breakpoint management")
    bpsub = pbp.add_subparsers(dest="bp_action", required=True)
    pbps = bpsub.add_parser("set", help="Set breakpoint at address")
    pbps.add_argument("addr", type=parse_int)
    pbpd = bpsub.add_parser("del", help="Delete breakpoint at address")
    pbpd.add_argument("addr", type=parse_int)
    bpsub.add_parser("list", help="List active breakpoints")
    bpsub.add_parser("clear", help="Clear all breakpoints")

    pmem = sub.add_parser("mem", help="Read or write arbitrary memory/peripheral registers")
    msub = pmem.add_subparsers(dest="mem_action", required=True)
    pmr = msub.add_parser("read", help="Read memory")
    pmr.add_argument("addr", type=parse_int)
    pmr.add_argument("length", type=parse_int)
    pmw = msub.add_parser("write", help="Write memory")
    pmw.add_argument("addr", type=parse_int)
    pmw.add_argument("value", help="Hex bytes (e.g. deadbeef) or with --u32 a 32-bit integer")
    pmw.add_argument("--u32", action="store_true", help="Interpret value as a single little-endian 32-bit integer")

    pu = sub.add_parser("uart", help="Debug6 UART (USART6 @ 0x40011400) console")
    pu.add_argument("--history", action="store_true", help="Include buffered UART6 output")
    pu.add_argument("--follow", action="store_true", help="Stream live UART6 output continuously")
    pu.add_argument("--duration", type=float, default=0.0, help="Stop --follow after N seconds (0 = until Ctrl-C)")
    pu.add_argument("--send", help="Inject string into USART6 RX")
    pu.add_argument("--newline", action="store_true", help="Append \\r\\n to --send")
    pu.add_argument("--clear", action="store_true", help="Clear Debug6 UART ring buffer")

    praw = sub.add_parser("raw", help="Send raw QEMU JTAG/DAP/BSR command")
    praw.add_argument("raw_cmd", nargs="+", help="Raw command tokens")

    sub.add_parser("debug", help="Launch interactive learner debugger REPL")
    return p


def main() -> int:
    parser = build_parser()
    args = parser.parse_args()

    ini_host, ini_port, _ = load_emulator_ini(args.ini)
    if args.host is None:
        args.host = ini_host
    if args.port is None:
        args.port = ini_port

    try:
        with JLayerClient(args.host, args.port, timeout=args.timeout) as cli:
            cmd = args.command
            if cmd == "ping":
                print(cli.ping())
            elif cmd == "info":
                print(cli.info())
            elif cmd == "scan":
                print(cli.scan())
            elif cmd == "erase":
                if args.all:
                    print(cli.flash_erase_all())
                elif args.sector is not None:
                    print(cli.flash_erase_sector(args.sector))
                else:
                    print(cli.flash_erase_range(parse_int(args.range[0]), parse_int(args.range[1])))
            elif cmd == "flash":
                rmode = "halt" if args.reset_halt else ("run" if args.reset else "none")
                do_flash_file(
                    cli,
                    args.bin_file,
                    args.addr,
                    erase=not args.no_erase,
                    verify=not args.no_verify,
                    reset_mode=rmode,
                )
            elif cmd == "verify":
                with open(args.bin_file, "rb") as f:
                    data = f.read()
                local_crc = crc32_ieee(data)
                target_crc = cli.flash_verify_crc(args.addr, len(data))
                print(f"Local CRC32 : 0x{local_crc:08X}")
                print(f"Target CRC32: 0x{target_crc:08X}")
                if local_crc != target_crc:
                    print("VERIFY FAILED: CRC32 mismatch!", file=sys.stderr)
                    return 2
                print("VERIFY OK")
            elif cmd == "read":
                data = cli.flash_read(args.addr, args.length)
                if args.out:
                    with open(args.out, "wb") as f:
                        f.write(data)
                    print(f"Saved {len(data)} bytes to {args.out}")
                else:
                    print(hexdump(args.addr, data))
            elif cmd == "restore":
                print(cli.flash_restore())
            elif cmd == "halt":
                print(format_regs(cli.halt()))
            elif cmd == "run":
                stopped_ev = threading.Event()
                stopped_regs = [None]
                if args.wait_stop > 0:
                    def _on_stop(regs):
                        stopped_regs[0] = regs
                        stopped_ev.set()
                    cli.on_cpu_stopped = _on_stop
                print(cli.run())
                if args.wait_stop > 0:
                    if stopped_ev.wait(args.wait_stop):
                        print(format_regs(stopped_regs[0]))
                    else:
                        print("Timed out waiting for CPU stop.", file=sys.stderr)
                        return 3
            elif cmd == "reset":
                res = cli.reset(halt=args.halt)
                if args.halt:
                    print(format_regs(res))
                else:
                    print(res)
            elif cmd == "step":
                print(format_regs(cli.step(args.count)))
            elif cmd == "regs":
                print(format_regs(cli.regs()))
            elif cmd == "setreg":
                rid = resolve_reg_id(args.reg)
                print(cli.set_reg(rid, args.value))
            elif cmd == "watch":
                last = [None]
                def _on_watch(regs):
                    print(f"[{time.strftime('%H:%M:%S')}]")
                    print(format_regs(regs, last[0]))
                    print()
                    last[0] = regs
                cli.on_reg_watch = _on_watch
                cli.reg_watch(args.interval)
                deadline = time.monotonic() + args.duration if args.duration > 0 else None
                try:
                    while True:
                        if deadline and time.monotonic() >= deadline:
                            break
                        time.sleep(0.05)
                except KeyboardInterrupt:
                    pass
                finally:
                    try:
                        cli.reg_watch(0)
                    except JLayerError:
                        pass
            elif cmd == "bp":
                if args.bp_action == "set":
                    aligned = cli.bp_set(args.addr)
                    print(f"Breakpoint set at 0x{aligned:08X}")
                elif args.bp_action == "del":
                    aligned = cli.bp_del(args.addr)
                    print(f"Breakpoint deleted at 0x{aligned:08X}")
                elif args.bp_action == "clear":
                    print(cli.bp_clear())
                elif args.bp_action == "list":
                    bps = cli.bp_list()
                    if not bps:
                        print("No breakpoints set.")
                    else:
                        for i, b in enumerate(bps):
                            print(f"  [{i}] 0x{b:08X}")
            elif cmd == "mem":
                if args.mem_action == "read":
                    print(hexdump(args.addr, cli.mem_read(args.addr, args.length)))
                else:
                    if args.u32:
                        raw = struct.pack("<I", parse_int(args.value))
                    else:
                        raw = bytes.fromhex(args.value)
                    n = cli.mem_write(args.addr, raw)
                    print(f"Wrote {n} bytes to 0x{args.addr:08X}")
            elif cmd == "uart":
                if args.clear:
                    print(cli.uart6_clear())
                if args.send is not None:
                    payload = (args.send + ("\r\n" if args.newline else "")).encode("utf-8")
                    n = cli.uart6_write(payload)
                    print(f"Sent {n} bytes to USART6 RX")
                if args.follow:
                    def _on_u6(seq, data):
                        sys.stdout.write(data.decode("utf-8", errors="replace"))
                        sys.stdout.flush()
                    cli.on_uart6 = _on_u6
                    cli.uart6_subscribe(True, include_history=args.history)
                    deadline = time.monotonic() + args.duration if args.duration > 0 else None
                    try:
                        while True:
                            if deadline and time.monotonic() >= deadline:
                                break
                            time.sleep(0.05)
                    except KeyboardInterrupt:
                        pass
                    finally:
                        try:
                            cli.uart6_subscribe(False, False)
                        except JLayerError:
                            pass
                elif args.history or (not args.clear and args.send is None):
                    seq, data = cli.uart6_read(0, 16384)
                    sys.stdout.write(data.decode("utf-8", errors="replace"))
                    sys.stdout.flush()
            elif cmd == "raw":
                print(cli.raw_jtag(" ".join(args.raw_cmd)))
            elif cmd == "debug":
                run_interactive_debugger(cli)
    except (JLayerError, ValueError, OSError) as exc:
        print(f"Error: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
