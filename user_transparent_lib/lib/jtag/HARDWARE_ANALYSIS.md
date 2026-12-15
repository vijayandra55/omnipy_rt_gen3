# Hardware Investigation: Can the On-Board JTAG Port (`K8`, Next to Relay `K1`) Program a Third Board?

## Short Engineering Answer

**No — the on-board `K8` ("JTAG") and `K6` ("SWIM") headers next to Relay `K1` CANNOT be safely used under standard firmware to program an external third board.**

**Yes — the OmniPy STM32F429 board CAN program an external third board (ARM Cortex-M, STM32F4, nRF52, RISC-V, FPGA, etc.) with ZERO firmware modifications using the 6-pin, 50 Ω-protected Wiegand Port (`J4`/`J3`) over standard Z-Protocol (`UDP` or `TCP` port `15555`), OR at full native speed via JLayer v1 (`TCP:15554`) / Raw JTAG (`TCP:4545`).**

---

## Netlist Proof from PCB `wifi_omnipy_v105C` (`omnipy.kicad_pcb`)

Direct inspection of the KiCad 9.0 PCB netlist (`omnipy.kicad_pcb`) next to Relay `K1` (`pos 123.4, 77.2`) reveals two 1×6 headers:

### Connector `K8` (Silkscreen: `JTAG`, `pos 116.9, 64.3`)
| K8 Pin | Silkscreen | PCB Net | STM32F429 (`U4`) Pin | Hardware Conflict / Constraint |
|:---:|:---|:---|:---|:---|
| 1 | `GND` | `GND` | `VSS` | Common ground |
| 2 | `TCK` | `TCK` | `U4.76` (**`PA14`**) | OmniPy's own `SWCLK/JTCK` debug port; blocked by standard FW allowlist |
| 3 | `TDI` | `SPI3_NSS` | `U4.77` (**`PA15`**) | Shared with `MOD1.10` / `J10.8` / `J11.5` (`SPI3_NSS` / FLIR `~CS`) |
| 4 | `TDO` | `SPI3_CLK` | `U4.89` (**`PB3`**) | **Hard-wired to on-board Winbond `W25Q128` 16 MB SPI NOR Flash (`U9.6`) & `MOD1.7`** |
| 5 | `TMS` | `TMS` | `U4.72` (**`PA13`**) | OmniPy's own `SWDIO/JTMS` debug port; blocked by standard FW allowlist |
| 6 | `RST` | `~{RESET}` | `U4.14` (**`NRST`**) | **OmniPy's own non-GPIO hardware Reset pin (`NRST`)** |

### Connector `K6` (Silkscreen: `SWIM`, `pos 113.0, 67.1`)
| K6 Pin | Silkscreen | PCB Net | STM32F429 (`U4`) Pin |
|:---:|:---|:---|:---|
| 1 | `VCC` / `3.3V` | `+3.3V` | `VDD` |
| 2 | `CLK` | `TCK` | `U4.76` (`PA14`) |
| 3 | `GND` | `GND` | `VSS` |
| 4 | `SWIO` | `TMS` | `U4.72` (`PA13`) |
| 5 | `RST` | `~{RESET}` | `U4.14` (`NRST`) |
| 6 | `SWO` | `SPI3_CLK` | `U4.89` (`PB3` -> `W25Q128` `U9.6`) |

### Four Technical Reasons `K8` Is a Target-In Debug Header (Not a Host Programmer Port)
1. **`K8.6 (RST)` is `U4.14 (NRST)`**: It is not a GPIO pin. The STM32F429 cannot drive it to reset a third board, and connecting it to a target's reset circuit will hard-reset the OmniPy board itself.
2. **`K8.4 (TDO = PB3)` is shared with `U9` (`W25Q128JVSIQ` SPI NOR Flash)**: Driving or sampling `PB3` as a JTAG TDO input collides with external SPI3 flash traffic (OTA, MicroPython storage, config) and `MOD1` SPI3 devices.
3. **`K8.3 (TDI = PA15)` is shared with `SPI3_NSS`**: Conflicts with `MOD1`/`J10`/`J11` SPI3 chip-select.
4. **Standard Firmware Security Allowlist (`firmware/app/omnipi_gpio.c`)**: `wenp_gpio_*` strictly permits only `gpio_id 0..5` (Wiegand `J4`/`J3`) and `6..9` (FLIR `MOD1`). `PA13`/`PA14` are intentionally kept in AF0 SWD mode so OmniPy can always be recovered via ST-Link without `BOOT0` strapping.

*(Note: In custom non-standard firmware, `PA13` and `PA14` could theoretically be remapped to GPIO mode to bit-bang 2-wire SWD on `K6`/`K8` with `RST` left disconnected, at the cost of disabling OmniPy's own ST-Link SWD interface until reset/BOOT0 — which is unsafe for general users.)*

---

## Recommended Solution Implemented in `lib/jtag/`

### Method 1: External Board Programming via Wiegand Port (`J4`/`J3`) — Zero Firmware Changes!
The Wiegand terminal blocks (`J4` + `J3`) provide **6 dedicated, 5 V-tolerant, 50 Ω series-protected bidirectional GPIOs** already exposed over standard Z-Protocol (`UDP` & `TCP` port `15555`), with zero conflict against `W25Q128` flash, `SPI3`, `NRST`, or OmniPy's own SWD port:

| OmniPy Connector | Pin | STM32 Pin | Series R | 4/5-Wire JTAG Role | 2/3-Wire ARM SWD Role |
|:---|:---:|:---|:---:|:---|:---|
| `J4` Pin 2 | `GND` | `VSS` | — | Target `GND` | Target `GND` |
| `J4` Pin 3 (`WD0`) | GPIO 0 | `PE10` | 50 Ω (`R14`) | **`TCK`** | **`SWCLK`** |
| `J4` Pin 4 (`WD1`) | GPIO 1 | `PE9` | 50 Ω (`R20`) | **`TMS`** | **`SWDIO`** (Bidirectional) |
| `J3` Pin 1 (`RED`) | GPIO 2 | `PE8` | 50 Ω (`R22`) | **`TDI`** | *(unused)* |
| `J3` Pin 2 (`GRN`) | GPIO 3 | `PE7` | 50 Ω (`R21`) | **`TDO`** (Input) | *(unused)* |
| `J3` Pin 3 (`YEL`) | GPIO 4 | `PA3` | 50 Ω (`R11`) | **`nSRST`** (Open-Drain) | **`nSRST`** (Open-Drain) |
| `J3` Pin 4 (`BUZZ`) | GPIO 5 | `PA2` | 50 Ω (`R10`) | **`nTRST`** (Optional OD) | *(unused)* |

> **Throughput Note**: Because each individual bit edge travels as a Z-Protocol GPIO packet over Wi-Fi (~5–15 ms RTT), Wiegand-GPIO JTAG/SWD is ideal for **IDCODE chain discovery, target identification, register inspection, small bootloader/patch writes, and educational debugging** without touching OmniPy firmware. For flashing large multi-hundred-kilobyte images at high speed, use **Method 2 (JLayer v1)** or add a batched SWD/JTAG burst endpoint in a future firmware build.

### Method 2: High-Speed Remote JTAG via `JLayer v1` (`TCP:15554`) & Raw JTAG (`TCP:4545`)
Provided in `lib/jtag/jlayer.h` for full-speed Flash erase, binary write, IEEE CRC32 verification, CPU halt/run/reset/single-step, hardware breakpoints, memory R/W, and Debug6 UART streaming against OmniPy Remote JTAG servers / virtual boards / external JTAG bridges.
