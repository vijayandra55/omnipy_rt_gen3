# =============================================================================
# OmniPy Embedded MicroPython — On-Board JTAG / SWD Master Programmer Demo
#
# Runs directly inside the STM32F429 OmniPy board!
# Uses the built-in `jtag` MicroPython module to:
#   1. Probe an external target attached to OmniPy's Wiegand Port (J4 / J3)
#   2. List firmware images stored in the on-board 16 MB W25Q128 SPI3 Flash Vault
#   3. Program the attached target from a saved Vault tag (all or selected segments)
#   4. Program directly from a saved W25Q128 SPI Flash address pointer
#
# Wiegand Port Wiring (J4 / J3 -> External Target):
#   J4.2 (GND)  -> Target GND
#   J4.3 (WD0)  -> SWCLK / TCK
#   J4.4 (WD1)  -> SWDIO / TMS
#   J3.1 (RED)  -> TDI (JTAG only)
#   J3.2 (GRN)  -> TDO (JTAG only)
#   J3.3 (YEL)  -> nSRST (optional)
# =============================================================================

import jtag


def main():
    print("=== OmniPy On-Board JTAG/SWD Programmer (MicroPython) ===")

    # 1. Probe attached external target over SWD at 500 kHz
    info = jtag.probe(iface=jtag.SWD, vendor=jtag.VENDOR_AUTO, freq=500000)
    print("SWD Probe:", info)
    if not info["attached"]:
        # Fallback to 4-wire IEEE 1149.1 JTAG probe
        info = jtag.probe(iface=jtag.JTAG, vendor=jtag.VENDOR_AUTO, freq=500000)
        print("JTAG Probe:", info)

    if not info["attached"]:
        print("No external target detected on Wiegand Port J4/J3.")
        return

    print(
        "Detected:",
        info["name"],
        "IDCODE=" + info["idcode"],
        "Flash=%dKB" % info["flash_kb"],
    )

    # 2. List all tagged firmware images stored in W25Q128 SPI3 Flash Vault
    entries = jtag.list()
    print("SPI Flash Vault images (%d):" % len(entries))
    for e in entries:
        mark = "*" if e["default"] else " "
        print(
            "  [%2d]%s %-24s  SPI=%s  size=%d B  segs=%d  CRC=%s"
            % (
                e["slot"],
                mark,
                e["tag"],
                e["spi_addr"],
                e["size"],
                e["segs"],
                e["crc32"],
            )
        )

    if not entries:
        print("Vault is empty. Upload a HEX/ELF/SREC/BIN image via OmniPy JTAG GUI first.")
        return

    # 3. Program the default (or first) Vault image into the external target!
    target_img = entries[0]
    for e in entries:
        if e["default"]:
            target_img = e
            break

    print(
        "Programming tag '%s' over %s at 1 MHz (erase + CRC32 verify + reset)..."
        % (target_img["tag"], "JTAG" if info["iface"] == jtag.JTAG else "SWD")
    )
    res = jtag.program_tag(
        target_img["tag"],
        iface=info["iface"],
        vendor=jtag.VENDOR_AUTO,
        freq=1000000,
        seg_mask=0xFF,
        erase=1,
        verify=1,
        reset=1,
    )
    print("Program result:", res)

    if res["ok"]:
        print(
            "PASS! Flashed %d bytes in %d ms (CRC32=%s)"
            % (res["bytes"], res["ms"], res["crc_act"])
        )
    else:
        print("FAIL! rc=%d (%s)" % (res["status"], res["msg"]))

    # 4. Also demonstrate direct raw W25Q128 SPI address pointer programming (first 4 KB -> 0x08040000)
    raw_res = jtag.program_addr(
        target_img["spi_addr"],
        4096,
        target_addr="0x08040000",
        iface=info["iface"],
        vendor=jtag.VENDOR_STM32F4,
        freq=1000000,
        erase=1,
        verify=1,
        reset=1,
    )
    print("Raw SPI ptr result:", raw_res)


main()
