"""
wifi_bus.py — Simple Wi-Fi Extended I2C & SPI Library for OmniPy STM32F429

Talks to the STM32F429 over Wi-Fi UDP (Z-Layer Port 15555) using zero external
packages (Python 3 standard library only):
  - WifiI2C : Remote STM32 I2C1 / I2C2 bus  (opcode 28:  wenp_i2c)
  - WifiSPI : Remote STM32 SPI1 / SPI3 bus  (opcode 150: wenp_spi)
  - capture_flir_frame() : Full 80x60 FLIR frame pull (opcode 167, op 7)
"""

import select
import socket
import struct
import time

PROT_HEADER = 0x55
PKT_NORMAL  = 0x01
PKT_ACK     = 0x02
CRC_SEED    = 0xABCD

CMD_VERSION = 0
CMD_I2C     = 28   # wenp_i2c  (WENP_I2C_Msg: 24-byte header + up to 1024 B data)
CMD_SPI     = 150  # wenp_spi  (WENP_SPI_Msg: 30-byte header + up to 1024 B data)
CMD_MODE    = 167  # WENP_CMD_PERIPH_MODE (op 7 = FLIR_FRAME_CHUNK, 6 rows = 960 B)

I2C_HDR_FMT = "<BBBBiHHHI6s"     # 24 bytes
SPI_HDR_FMT = "<BBBBiHHHIIH6s"   # 30 bytes
MODE_HDR_FMT = "<BBBBHHiIB7s8s"  # 32 bytes


def _z_crc(data: bytes) -> int:
    return (CRC_SEED + sum(data)) & 0xFFFF


def _build_packet(cmd: int, mid: int, payload: bytes) -> bytes:
    icomm = (1 << 1) | (1 << 2)  # unicast + Z-Layer
    body = struct.pack("<HHHBB", cmd, icomm, len(payload), 0, 0) + payload
    hdr = struct.pack(">BBHHH", PROT_HEADER, PKT_NORMAL, mid & 0xFFFF, _z_crc(body), 8 + len(body))
    return hdr + body


def _build_ack(mid: int, crc: int, pkt_len: int) -> bytes:
    return struct.pack(">BBHHH", PROT_HEADER, PKT_ACK, mid & 0xFFFF, crc & 0xFFFF, pkt_len & 0xFFFF)


def _parse_frames(data: bytes):
    buf = bytearray(data)
    frames = []
    while len(buf) >= 8:
        idx = buf.find(PROT_HEADER)
        if idx < 0:
            break
        if idx > 0:
            del buf[:idx]
        if len(buf) < 8:
            break
        _, ptype, mid, crc, plen = struct.unpack_from(">BBHHH", buf, 0)
        if ptype == PKT_ACK:
            del buf[:8]
            continue
        if ptype != PKT_NORMAL or plen < 16 or plen > 4096 or len(buf) < plen:
            break
        body = bytes(buf[8:plen])
        del buf[:plen]
        cmd, _icomm, used = struct.unpack_from("<HHH", body, 0)
        frames.append((mid, crc, cmd, body[8 : 8 + used]))
    return frames


class OmniWifiClient:
    """Minimal Z-Layer Wi-Fi UDP client for OmniPy STM32F429 (Port 15555)."""

    def __init__(self, host: str, port: int = 15555):
        self.host = host
        self.port = port
        self.mid = 100
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.sock.bind(("0.0.0.0", 0))
        self.sock.settimeout(0.5)

    def close(self):
        self.sock.close()

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()

    def request(self, cmd: int, payload: bytes = b"", timeout: float = 1.5, retries: int = 3):
        """Send one Z-Layer command over Wi-Fi and return the response payload (or None)."""
        for _ in range(retries):
            mid = self.mid
            self.mid = (self.mid + 1) & 0x7FFF or 1
            self.sock.sendto(_build_packet(cmd, mid, payload), (self.host, self.port))
            deadline = time.monotonic() + timeout
            while time.monotonic() < deadline:
                rem = max(0.02, deadline - time.monotonic())
                r, _, _ = select.select([self.sock], [], [], rem)
                if not r:
                    break
                data, addr = self.sock.recvfrom(4096)
                for rx_mid, rx_crc, rx_cmd, rx_payload in _parse_frames(data):
                    self.sock.sendto(_build_ack(rx_mid, rx_crc, 16 + len(rx_payload)), addr)
                    if rx_cmd == cmd:
                        return rx_payload
        return None

    def version(self) -> str:
        resp = self.request(CMD_VERSION)
        return resp.split(b"\x00", 1)[0].decode("utf-8", errors="replace").strip() if resp else ""

    def capture_flir_frame(self):
        """Capture a full 80x60 FLIR Lepton frame in 10 Wi-Fi chunks (6 rows = 960 B each)."""
        pixels = []
        meta = {}
        for chunk in range(10):
            flags = 1 if chunk == 0 else 0  # flags=1 triggers a fresh local SPI3 capture on STM32
            hdr = struct.pack(MODE_HDR_FMT, 7, chunk, 0, 1, 0, 0, 0, 0, flags, b"", b"")
            resp = self.request(CMD_MODE, hdr, timeout=2.0, retries=3)
            if not resp or len(resp) < 32 + 960:
                return None, {}
            _op, _pid, src_mode, _mid, seq, _dlen, status, _ts, _fl, res, _err = struct.unpack_from(MODE_HDR_FMT, resp, 0)
            if status != 0:
                return None, {}
            if chunk == 0:
                fpa_dk = res[4] | (res[5] << 8)
                meta = {
                    "seq": seq,
                    "source_mode": src_mode,
                    "lepton_gen": res[0],
                    "vospi_live": bool(res[1]),
                    "width": res[2] or 80,
                    "height": res[3] or 60,
                    "fpa_temp_c": (fpa_dk * 0.01 - 273.15) if fpa_dk >= 20000 else None,
                }
            pixels.extend(struct.unpack_from("<480H", resp, 32))
        return pixels, meta


class WifiI2C:
    """Wi-Fi extended I2C bus (I2C1: PB6/PB7, I2C2: PB10/PB11) via opcode 28."""

    def __init__(self, client: OmniWifiClient, bus: int = 1):
        self.client = client
        self.bus = bus

    def _call(self, op: int, addr: int, tx: bytes = b"", rx_len: int = 0, timeout_ms: int = 500):
        hdr = struct.pack(I2C_HDR_FMT, op, self.bus, addr, 0, 0, len(tx), rx_len, timeout_ms, 0, b"")
        resp = self.client.request(CMD_I2C, hdr + tx, timeout=2.0, retries=2)
        if not resp or len(resp) < 24:
            return -99, b""
        _, _, _, _, status, _, rlen, _, _, _ = struct.unpack_from(I2C_HDR_FMT, resp, 0)
        return status, resp[24 : 24 + rlen]

    def scan(self):
        status, data = self._call(3, 0)
        return list(data) if status == 0 else []

    def write(self, addr: int, data: bytes) -> int:
        status, _ = self._call(0, addr, tx=data)
        return status

    def read(self, addr: int, length: int):
        return self._call(1, addr, rx_len=length)

    def write_read(self, addr: int, tx: bytes, rx_len: int):
        return self._call(2, addr, tx=tx, rx_len=rx_len)


class WifiSPI:
    """Wi-Fi extended SPI bus (bus=1: SPI4/U3, bus=3: SPI3/MOD1) via opcode 150."""

    def __init__(self, client: OmniWifiClient, bus: int = 3, mode: int = 3, baud_div: int = 2):
        self.client = client
        self.bus = bus            # 3 = SPI3 on MOD1/J10 (PA15 CS, PB3-5)
        self.mode = mode          # 3 = CPOL=1, CPHA=1 (FLIR Lepton VoSPI)
        self.baud_div = baud_div  # 2 = PCLK1/8 = 5.25 MHz on STM32F429

    def _call(self, op: int, tx: bytes = b"", rx_len: int = 0, timeout_ms: int = 500):
        hdr = struct.pack(SPI_HDR_FMT, op, self.bus, self.mode, self.baud_div,
                          0, len(tx), rx_len, timeout_ms, 0, 0, 0, b"")
        resp = self.client.request(CMD_SPI, hdr + tx, timeout=2.0, retries=2)
        if not resp or len(resp) < 30:
            return -99, b""
        _, _, _, _, status, _, rlen, _, _, _, _, _ = struct.unpack_from(SPI_HDR_FMT, resp, 0)
        return status, resp[30 : 30 + rlen]

    def read(self, length: int):
        return self._call(2, rx_len=min(length, 1024))

    def write(self, data: bytes) -> int:
        status, _ = self._call(1, tx=data[:1024])
        return status

    def xfer(self, data: bytes):
        return self._call(0, tx=data[:1024], rx_len=min(len(data), 1024))
