# Embedded MicroPython On-Board JTAG / SWD Master Programmer (`import jtag`)

This sample demonstrates running OmniPy as a **standalone, self-contained JTAG / SWD programmer** directly from embedded MicroPython!

## API Summary (`import jtag`)

- `jtag.probe(iface=jtag.SWD, freq=500000, vendor=jtag.VENDOR_AUTO)` -> `dict` (`status`, `attached`, `iface`, `vendor`, `idcode`, `ap_idr`, `cpuid`, `dev_id`, `flash_kb`, `ram_kb`, `taps`, `name`)
- `jtag.list()` -> `list[dict]` of all committed firmware images stored in the on-board 16 MB Winbond `W25Q128` SPI3 Flash Vault (`slot`, `tag`, `vendor`, `iface`, `freq`, `spi_addr`, `size`, `target_addr`, `crc32`, `segs`, `default`)
- `jtag.program_tag(tag, freq=500000, vendor=jtag.VENDOR_AUTO, iface=jtag.SWD, seg_mask=0xFF, erase=1, verify=1, reset=1)` -> `dict` (`ok`, `status`, `bytes`, `crc_exp`, `crc_act`, `ms`, `msg`)
- `jtag.program_addr(spi_addr, length, target_addr="0x08000000", freq=500000, vendor=jtag.VENDOR_STM32F4, iface=jtag.SWD, erase=1, verify=1, reset=1)` -> `dict` (`spi_addr` & `target_addr` accept either hex string `"0x90240000"` or int)
- `jtag.erase(target_addr="0x08000000", length=16384, vendor=jtag.VENDOR_STM32F4, iface=jtag.SWD, freq=500000)` -> `int` (`0` on success)
- `jtag.reset(halt=0, iface=jtag.SWD, freq=500000)` -> `int` (`0` on success)

### Constants
- Interfaces: `jtag.SWD` (`0`), `jtag.JTAG` (`1`)
- Vendors: `jtag.VENDOR_AUTO`, `jtag.VENDOR_STM32F4`, `jtag.VENDOR_STM32F1`, `jtag.VENDOR_NRF52`, `jtag.VENDOR_CORTEXM`, `jtag.VENDOR_RISCV`

## Running on QEMU Virtual Board or Physical Hardware

```bash
python3 ../run_mpy.py --host 127.0.0.1 --transport tcp --flash jtag/jtag_programmer_demo.py
```

Or trigger the default saved Vault image offline without any PC at all by holding the on-board **`SW2`** button for ~0.6 seconds!
