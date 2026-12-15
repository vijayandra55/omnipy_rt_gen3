# External Target JTAG & SWD Programmer Examples (`user_transparent_app/jtag/`)

This folder provides modular C examples showing how end users can build their own PC programmer/debugger applications for **external ARM, RISC-V, FPGA, or custom boards** using `omni_transparent.h` (`user_transparent_lib/lib/jtag/`).

> **Important PCB Hardware Finding (`K8` next to Relay `K1`)**:
> See [HARDWARE_ANALYSIS.md](../../user_transparent_lib/lib/jtag/HARDWARE_ANALYSIS.md) for the complete netlist proof showing why `K8` (`PA14/PA15/PB3/PA13/NRST`) cannot safely program a third board under standard firmware (`K8.6` is OmniPy's own `NRST` and `K8.4` is shared with on-board `W25Q128` flash `SPI3_SCK`), and why the **50 Ω-protected Wiegand Port (`J4`/`J3`)** is the clean, zero-firmware-change host programmer interface.

## Wiring (`J4` & `J3` -> External Target Board)

| OmniPy Pin | STM32 Pin | 4/5-Wire JTAG | 2/3-Wire ARM SWD |
|---|---|---|---|
| `J4.2` (`GND`) | `VSS` | `GND` | `GND` |
| `J4.3` (`WD0`) | `PE10` | `TCK` | `SWCLK` |
| `J4.4` (`WD1`) | `PE9` | `TMS` | `SWDIO` |
| `J3.1` (`RED`) | `PE8` | `TDI` | *(unused)* |
| `J3.2` (`GRN`) | `PE7` | `TDO` | *(unused)* |
| `J3.3` (`YEL`) | `PA3` | `nSRST` (OD) | `nSRST` (OD) |
| `J3.4` (`BUZZ`) | `PA2` | `nTRST` (opt) | *(unused)* |

## Included Target Programmer Examples

| Folder | Target Architecture | Protocol / Backend | What It Demonstrates |
|---|---|---|---|
| [`omni_jtag_programmer_gui/`](omni_jtag_programmer_gui/README.md) | **Mass Programmer Qt5/Qt6 GUI (All Targets)** | On-Board W25Q128 SPI3 Flash Vault + In-Firmware SWD/JTAG (`USB-CDC`, `Z-UDP`, `Z-TCP`) | Load `.hex`/`.bin`/`.elf`/`.srec` with tag names into OmniPy's 16 MB SPI Flash, auto-detect external target attachment, choose SWD/JTAG, vendor, clock frequency & segments (or raw SPI addr pointer), mass-production PASS/FAIL mode |
| [`stm32f4_arm/`](stm32f4_arm/stm32f4_programmer.c) | **STM32F4xx (ARM Cortex-M4)** | SWD (`J4/J3`) **or** JLayer v1 (`TCP:15554`) | `DPIDR`/`CPUID`/`DBGMCU_IDCODE` probe, `FLASH_KEYR` unlock, sector erase, 32-bit flash programming, CRC32 verify, reset |
| [`nrf52_arm/`](nrf52_arm/nrf52_programmer.c) | **Nordic nRF52832/840 (ARM Cortex-M4F)** | SWD (`J4/J3`) | `FICR.INFO` identification, `NVMC` 4 KB page erase, word programming, reset |
| [`riscv_jtag/`](riscv_jtag/riscv_programmer.c) | **RISC-V Debug Spec 0.13** (ESP32-C3, GD32VF103, RP2350, FPGA) | IEEE 1149.1 JTAG (`J4/J3`) | IDCODE scan, `DTMCS` (`IR=0x10`), `DMI` (`IR=0x11`), `dmcontrol`/`dmstatus` halt, System Bus Access (`sbcs`/`sbaddress0`/`sbdata0`) |
| [`generic_jtag_scan/`](generic_jtag_scan/jtag_chain_scanner.c) | **Any IEEE 1149.1 Device** (Xilinx/Lattice/Intel FPGA, CPLD, MCU) | IEEE 1149.1 JTAG (`J4/J3`) | Multi-TAP IDCODE chain scan, JEDEC manufacturer decoding, custom arbitrary-width `--ir`/`--dr` shifts |
