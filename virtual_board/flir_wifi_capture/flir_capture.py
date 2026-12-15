#!/usr/bin/env python3
"""
flir_capture.py — Capture a FLIR Lepton 80x60 Thermal Image over Wi-Fi

Demonstrates using the Wi-Fi-extended I2C and SPI libraries (`wifi_bus.py`):
  1. Wi-Fi I2C (`WifiI2C`, I2C1 @ 0x2A) : Probe FLIR Lepton CCI registers
  2. Wi-Fi SPI (`WifiSPI`, SPI3 Mode 3) : Read live 164-byte VoSPI packets + CRC-16
  3. Full 80x60 frame reconstruction    : Save thermal PPM/PNG + CSV + terminal heatmap
                                          (default palette matches Android Omnipy RT app:
                                           OpenApp Calibrated 0°C – 102.3°C)

Usage:
  python3 flir_capture.py --host 192.168.0.7
  python3 flir_capture.py --host 192.168.0.7 --palette dynamic
  python3 flir_capture.py --host 192.168.0.213 --out emu_flir
"""

import argparse
import struct
import sys
import time

from wifi_bus import OmniWifiClient, WifiI2C, WifiSPI

# FLIR Lepton Hardware Constants (MOD1 Connector on OmniPy STM32F429)
FLIR_I2C_ADDR  = 0x2A
CCI_REG_STATUS = 0x0002
CCI_REG_CMD_ID = 0x0004
CCI_REG_DLEN   = 0x0006
CCI_REG_DATA_0 = 0x0008
CID_AUX_TEMP   = 0x0210  # SYS Auxiliary / Housing Temp (centi-Kelvin)
CID_FPA_TEMP   = 0x0214  # SYS FPA Sensor Temp (centi-Kelvin)

WIDTH, HEIGHT  = 80, 60
VOSPI_PKT_LEN  = 164     # 2B ID + 2B CRC16 + 160B (80 x uint16 pixels)
PKTS_PER_READ  = 6       # 6 * 164 = 984 B <= 1024 B Wi-Fi SPI payload limit


# --- 1. FLIR CCI over Wi-Fi I2C (16-bit Big-Endian Registers) ---

def cci_read_reg(i2c: WifiI2C, reg: int):
    st, data = i2c.write_read(FLIR_I2C_ADDR, struct.pack(">H", reg), 2)
    return struct.unpack(">H", data)[0] if (st == 0 and len(data) == 2) else None


def cci_write_reg(i2c: WifiI2C, reg: int, val: int) -> bool:
    return i2c.write(FLIR_I2C_ADDR, struct.pack(">HH", reg, val)) == 0


def cci_get_word(i2c: WifiI2C, cmd_id: int):
    """Run a 1-word FLIR CCI GET command over Wi-Fi I2C."""
    for _ in range(10):
        st = cci_read_reg(i2c, CCI_REG_STATUS)
        if st is None:
            return None
        if (st & 0x0001) == 0:  # Not busy
            break
        time.sleep(0.005)
    if not cci_write_reg(i2c, CCI_REG_DLEN, 1):
        return None
    if not cci_write_reg(i2c, CCI_REG_CMD_ID, cmd_id):
        return None
    for _ in range(10):
        st = cci_read_reg(i2c, CCI_REG_STATUS)
        if st is not None and (st & 0x0001) == 0:
            return cci_read_reg(i2c, CCI_REG_DATA_0)
        time.sleep(0.005)
    return None


# --- 2. FLIR VoSPI CRC-16-CCITT & Raw Wi-Fi SPI Reader ---

def vospi_crc16(pkt: bytes) -> int:
    """Compute Lepton VoSPI CRC-16/XMODEM (masks top 4 bits of byte 0; zeroes CRC bytes 2..3)."""
    crc = 0
    for i, b in enumerate(pkt):
        if i == 0:
            b &= 0x0F
        elif i in (2, 3):
            b = 0
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if (crc & 0x8000) else (crc << 1) & 0xFFFF
    return crc


def probe_vospi_via_wifi_spi(spi: WifiSPI, max_reads: int = 16):
    """
    Read live 164-byte VoSPI packets directly over Wi-Fi SPI3 (Mode 3, 5.25 MHz).
    Returns (rows_dict, crc_errors, discards).
    """
    time.sleep(0.22)  # Official FLIR VoSPI resync: CS HIGH > 185 ms
    rows = {}
    crc_errs = 0
    discards = 0

    for _ in range(max_reads):
        st, raw = spi.read(PKTS_PER_READ * VOSPI_PKT_LEN)
        if st != 0 or len(raw) != PKTS_PER_READ * VOSPI_PKT_LEN:
            break
        for k in range(PKTS_PER_READ):
            pkt = raw[k * VOSPI_PKT_LEN : (k + 1) * VOSPI_PKT_LEN]
            hdr, rx_crc = struct.unpack_from(">HH", pkt, 0)
            if (hdr & 0x0F00) == 0x0F00:  # Discard / sync packet
                discards += 1
                continue
            pnum = hdr & 0x0FFF
            if pnum < HEIGHT:
                if vospi_crc16(pkt) != rx_crc:
                    crc_errs += 1
                    continue
                rows[pnum] = struct.unpack_from(">80H", pkt, 4)
        if len(rows) == HEIGHT:
            break
    return rows, crc_errs, discards


# --- 3. Thermal Conversion, Android App Colormaps & Output Writers ---

def raw_to_celsius(pixels, fpa_c=30.0):
    mn, mx = min(pixels), max(pixels)
    if 20000 <= mn and mx <= 45000:
        return [p * 0.01 - 273.15 for p in pixels]           # Radiometric centi-Kelvin
    return [fpa_c + (p - 8192) * 0.025 for p in pixels]      # Non-radiometric 14-bit fallback


def openapp_jet_rgb(idx: int):
    """Exact bit-for-bit match to Android Omnipy RT / OpenApp 1024-entry thermal LUT."""
    stops = [
        (0.0, (0,   0, 128)),
        (0.2, (0,   0, 255)),
        (0.4, (0, 255, 255)),
        (0.6, (255, 255, 0)),
        (0.8, (255, 0,   0)),
        (1.0, (128, 0,   0)),
    ]
    t = max(0, min(1023, idx)) / 1024.0
    for i in range(len(stops) - 1):
        t0, c0 = stops[i]
        t1, c1 = stops[i + 1]
        if t <= t1:
            f = (t - t0) / (t1 - t0)
            return tuple(int(round(c0[c] + f * (c1[c] - c0[c]))) for c in range(3))
    return stops[-1][1]


def temp_to_rgb(temp_c: float, t_min: float, t_max: float, palette: str = "calibrated"):
    """Map temperature (°C) to (R, G, B) matching Android Omnipy RT's 4 palettes."""
    if palette == "calibrated":
        # Default in Android Omnipy RT app: fixed 0.0°C – 102.3°C calibrated LUT
        return openapp_jet_rgb(int(10.0 * temp_c))

    span = max(0.1, t_max - t_min)
    norm = max(0.0, min(1.0, (temp_c - t_min) / span))
    if palette == "dynamic":
        return openapp_jet_rgb(int(norm * 1023.0))
    if palette == "grayscale":
        g = int(norm * 255.0)
        return (g, g, g)
    # "ironbow" (matches Android Omnipy RT ThermalColorMode.ironbow)
    if norm < 0.33:
        f = norm / 0.33
        return (int(f * 128), 0, int(128 + f * 127))
    if norm < 0.66:
        f = (norm - 0.33) / 0.33
        return (int(128 + f * 127), int(f * 200), int(255 * (1.0 - f)))
    f = (norm - 0.66) / 0.34
    return (255, int(200 + f * 55), int(f * 255))


def save_outputs(prefix: str, temps_c, palette: str = "calibrated", scale: int = 4):
    t_min, t_max = min(temps_c), max(temps_c)

    # 1. CSV temperature matrix (80x60 in deg C)
    csv_path = f"{prefix}.csv"
    with open(csv_path, "w") as f:
        for y in range(HEIGHT):
            row = temps_c[y * WIDTH : (y + 1) * WIDTH]
            f.write(",".join(f"{v:.2f}" for v in row) + "\n")

    # 2. Upscaled RGB image (320x240 PPM — zero external libraries)
    rgb = bytearray()
    for y in range(HEIGHT):
        row_rgb = bytearray()
        for x in range(WIDTH):
            r, g, b = temp_to_rgb(temps_c[y * WIDTH + x], t_min, t_max, palette)
            row_rgb.extend(bytes((r, g, b)) * scale)
        rgb.extend(row_rgb * scale)

    ppm_path = f"{prefix}.ppm"
    with open(ppm_path, "wb") as f:
        f.write(f"P6\n{WIDTH * scale} {HEIGHT * scale}\n255\n".encode())
        f.write(rgb)

    # 3. Also save PNG if Pillow is installed
    png_path = None
    try:
        from PIL import Image
        png_path = f"{prefix}.png"
        Image.frombytes("RGB", (WIDTH * scale, HEIGHT * scale), bytes(rgb)).save(png_path)
    except ImportError:
        pass

    return ppm_path, png_path, csv_path


def print_ansi_preview(temps_c, palette: str = "calibrated"):
    """Print a compact 40x15 true-color thermal preview right in the terminal."""
    t_min, t_max = min(temps_c), max(temps_c)
    for y in range(0, HEIGHT, 4):
        line = []
        for x in range(0, WIDTH, 2):
            r, g, b = temp_to_rgb(temps_c[y * WIDTH + x], t_min, t_max, palette)
            line.append(f"\033[48;2;{r};{g};{b}m  ")
        print("  " + "".join(line) + "\033[0m")


def main() -> int:
    ap = argparse.ArgumentParser(description="Capture FLIR Lepton 80x60 image using Wi-Fi extended I2C & SPI")
    ap.add_argument("--host", default="192.168.0.7", help="OmniPy STM32F429 or Emulator IP (default: 192.168.0.7)")
    ap.add_argument("--port", type=int, default=15555, help="Wi-Fi Z-Layer UDP port (default: 15555)")
    ap.add_argument("--out", default="flir_frame", help="Output filename prefix (default: flir_frame)")
    ap.add_argument("--palette", choices=["calibrated", "dynamic", "ironbow", "grayscale"],
                    default="calibrated",
                    help="Color palette matching Android Omnipy RT app (default: calibrated 0-102.3 C)")
    ap.add_argument("--raw-spi-only", action="store_true", help="Only read via raw Wi-Fi SPI (no full-frame pull)")
    args = ap.parse_args()

    print(f"=== FLIR Lepton Wi-Fi I2C + SPI Capture ({args.host}:{args.port}) ===")

    with OmniWifiClient(args.host, args.port) as client:
        ver = client.version()
        if not ver:
            print(f"[ERROR] No response from {args.host}:{args.port}. Check Wi-Fi IP / Pos 1 (OMNIPY WIFI).")
            return 1
        print(f"[1/4] Connected over Wi-Fi: {ver}")

        # --- Step 1: Wi-Fi Extended I2C (I2C1 @ 0x2A FLIR CCI) ---
        i2c = WifiI2C(client, bus=1)
        devs = i2c.scan()
        print(f"[2/4] Wi-Fi I2C1 scan: {[hex(a) for a in devs]}")
        fpa_c = 30.0
        cci_status = cci_read_reg(i2c, CCI_REG_STATUS)
        if cci_status is not None:
            fpa_raw = cci_get_word(i2c, CID_FPA_TEMP)
            aux_raw = cci_get_word(i2c, CID_AUX_TEMP)
            if fpa_raw:
                fpa_c = fpa_raw * 0.01 - 273.15
            aux_c = (aux_raw * 0.01 - 273.15) if aux_raw else 0.0
            print(f"      FLIR CCI (0x2A) online: STATUS=0x{cci_status:04X}, FPA={fpa_c:.2f} C, AUX={aux_c:.2f} C")
        else:
            print("      FLIR CCI (0x2A) in standby/unwired (continuing with VoSPI over SPI3)")

        # --- Step 2: Wi-Fi Extended SPI (SPI3 Mode 3, 5.25 MHz VoSPI) ---
        spi = WifiSPI(client, bus=3, mode=3, baud_div=2)
        rows, crc_errs, discards = probe_vospi_via_wifi_spi(spi)
        print(f"[3/4] Wi-Fi SPI3 VoSPI probe: {len(rows)}/{HEIGHT} live rows verified "
              f"(crc_err={crc_errs}, discards={discards})")

        pixels = None
        if len(rows) == HEIGHT:
            print("      Full 80x60 frame captured directly via raw Wi-Fi SPI3!")
            pixels = [px for y in range(HEIGHT) for px in rows[y]]
        elif args.raw_spi_only:
            fill = next(iter(rows.values()))[0] if rows else 30000
            pixels = [px for y in range(HEIGHT) for px in rows.get(y, (fill,) * WIDTH)]
        else:
            # Note: A physical Lepton 2.x clocks 60 VoSPI lines inside a 37 ms (27 Hz) window,
            # while 10 Wi-Fi SPI calls take ~240 ms. Pull the full locally-clocked 80x60 frame:
            print("      Pulling full 80x60 frame (STM32 clocks 60 SPI3 lines locally inside 37 ms window)...")
            pixels, meta = client.capture_flir_frame()
            if not pixels or len(pixels) != WIDTH * HEIGHT:
                print("[ERROR] Full FLIR frame capture failed!")
                return 2
            if meta.get("fpa_temp_c") is not None:
                fpa_c = meta["fpa_temp_c"]
            src = "LIVE VoSPI" if meta.get("vospi_live") else "Simulated/Bench"
            print(f"      Frame #{meta.get('seq')} captured [{src}] | FPA={fpa_c:.2f} C")

        # --- Step 3: Convert to Celsius, Preview & Save Image ---
        temps_c = raw_to_celsius(pixels, fpa_c=fpa_c)
        t_min, t_max = min(temps_c), max(temps_c)
        t_avg = sum(temps_c) / len(temps_c)
        t_ctr = temps_c[(HEIGHT // 2) * WIDTH + (WIDTH // 2)]
        hi = temps_c.index(t_max)
        hx, hy = hi % WIDTH, hi // WIDTH

        ppm, png, csv = save_outputs(args.out, temps_c, palette=args.palette)
        print(f"[4/4] Thermal stats: Min={t_min:.2f} C | Max={t_max:.2f} C @ ({hx},{hy}) | Avg={t_avg:.2f} C | Center={t_ctr:.2f} C")
        print(f"      Palette: {args.palette} | Saved: {ppm}" + (f", {png}" if png else "") + f", {csv}\n")
        print_ansi_preview(temps_c, palette=args.palette)
        return 0


if __name__ == "__main__":
    sys.exit(main())
