# OmniPy Transparent User Library (`user_transparent_lib`)

A human-intuitive, zero-dependency C11 (C++ compatible) host SDK for controlling every user-exposed hardware peripheral on the **OmniPy STM32F429 Gen3** board (`wifi_omnipy_v105C`) over standard firmware **Z-Protocol (UDP or TCP Port `15555`, plus USB-CDC Serial)**.

Include a single header in your PC application:

```c
#include "omni_transparent.h"
```

---

## Directory Layout (Single `lib/` Directory)

```
user_transparent_lib/
├── omni_transparent.h            # Single master include file for all peripherals
├── Makefile                      # cli-style Makefile (includes config.opt/inc/src)
├── config.opt                    # Compiler flags & options
├── config.inc                    # Include directories & linker libraries
├── config.src                    # Peripheral C source list
├── CMakeLists.txt                # Cross-platform Linux / macOS / Windows build
└── lib/
    ├── transport/                # Z-Protocol UDP, TCP & USB-CDC transport core
    ├── gpio/                     # Wiegand-port-only GPIO (J4/J3: 6 protected pins)
    ├── uart/usart1/              # TTL UART: STM32 USART1 (K3: PA9/PA10)
    ├── rs485/usart2/             # Half-Duplex RS485 + OSDP: STM32 USART2 (J2: PD5/PD6)
    ├── relay/                    # Relay K1 SPDT (J6: PD7)
    ├── spi/
    │   ├── spi3/                 # STM32 SPI3 (MOD1/J10/J11: PB3-5, PA15 CS, 42 MHz APB1)
    │   └── spi4/                 # STM32 SPI4 (U3 socket: PE11-14, 84 MHz APB2)
    ├── i2c/
    │   ├── i2c1/                 # STM32 I2C1 (MOD1/J10/J11: PB6/PB7)
    │   └── i2c2/                 # STM32 I2C2 (K4/J7: PB10/PB11)
    ├── adc/
    │   ├── adc1/                 # STM32 ADC1 (J5: PC0 + internal junction temp)
    │   └── adc2/                 # STM32 ADC2 (J5: PC1)
    ├── dac/
    │   ├── dac1/                 # STM32 DAC1 (J5: PA4 — discrete + TIM6 DDS waveforms)
    │   └── dac2/                 # STM32 DAC2 (J5: PA5 — discrete + TIM6 DDS waveforms)
    ├── wiegand/                  # Wiegand 26/34/35/37-bit codec + J4/J3 port control
    ├── jtag/                     # IEEE 1149.1 JTAG & ARM SWD Master + JLayer v1 + K8 report
    └── test/                     # Automated end-to-end loopback UDP/TCP test suite
```

---

## STM32F429VIT6 Hardware Peripheral Map (`wifi_omnipy_v105C`)

| Library Folder | STM32 Peripheral | MCU Pins | Board Connector | Notes |
|---|---|---|---|---|
| `lib/uart/usart1/` | **`USART1`** | `PA9` TX, `PA10` RX | `K3` (`TTL UART 6 MBPS`) | **`USART3` (`PD8/PD9`) is connected to ESP32 Wi-Fi and intentionally NOT exposed.** |
| `lib/rs485/usart2/` | **`USART2`** | `PD5` TX, `PD6` RX, `PD4` DE, `PD3` ~RE | `J2` (`HALF DUPLEX RS485`) | Auto DE/~RE via `SP3481CN`; supports raw RS485 & OSDP Master/Slave |
| `lib/spi/spi3/` | **`SPI3`** | `PB3` SCK, `PB4` MISO, `PB5` MOSI, `PA15` ~CS | `MOD1` / `J10` / `J11` | APB1 42 MHz, Modes 0–3, auto-protects shared W25Q128 flash (`PD2`) |
| `lib/spi/spi4/` | **`SPI4`** | `PE12` SCK, `PE13` MISO, `PE14` MOSI, `PE11` ~CS | `U3` (2×4 nRF24/SPI) | APB2 84 MHz, Modes 0–3 |
| `lib/i2c/i2c1/` | **`I2C1`** | `PB6` SCL, `PB7` SDA | `MOD1` / `J10` / `J11` | 100/400 kHz, 7/10-bit (FLIR `0x2A`, MLX90640 `0x33`, IMU `0x68`, LCD `0x27`) |
| `lib/i2c/i2c2/` | **`I2C2`** | `PB10` SCL, `PB11` SDA | `K4` / `J7` | 100/400 kHz, 7/10-bit |
| `lib/gpio/` | **Wiegand Port Only** | `PE10, PE9, PE8, PE7, PA3, PA2` | `J4` & `J3` | 6 dedicated 5 V-tolerant 50 Ω-protected GPIOs (`OMNI_GPIO_WD0..BUZZER`) |
| `lib/relay/` | **Relay `K1`** | `PD7` (`N_RELAY`) | `J6` (`NO`, `COM`, `NC`) | SPDT relay: `on`, `off`, `toggle`, `get_state`, `pulse_ms` |
| `lib/adc/adc1/` | **`ADC1`** | `PC0` (`ADC1_IN10`) + Temp | `J5.5`, `J5.6` | 12-bit 0–3.3 V, configurable burst frequency up to 200 kHz + MCU temp |
| `lib/adc/adc2/` | **`ADC2`** | `PC1` (`ADC2_IN11`) | `J5.8` | 12-bit 0–3.3 V, configurable burst frequency up to 200 kHz |
| `lib/dac/dac1/` | **`DAC1`** | `PA4` (`DAC_OUT1`) | `J5.4`, `J5.7` | 12-bit discrete value + 50 kHz TIM6 DDS Sine/Square/Triangle/Saw/Custom |
| `lib/dac/dac2/` | **`DAC2`** | `PA5` (`DAC_OUT2`) | `J5.2` | 12-bit discrete value + 50 kHz TIM6 DDS Sine/Square/Triangle/Saw/Custom |
| `lib/wiegand/` | **Wiegand `J4`/`J3`** | `PE10/PE9` + `J3` LEDs/Buzz | `J4` & `J3` | 26/34/35/37-bit parity codecs + reader LED/buzzer & D0/D1 signaling |
| `lib/jtag/` | **JTAG / SWD Master** | Wiegand `J4`/`J3` + TCP `:15554` | `J4`/`J3` or JLayer | See [lib/jtag/HARDWARE_ANALYSIS.md](lib/jtag/HARDWARE_ANALYSIS.md) for `K8` PCB findings |

---

## Transfer Size Limits & Chunking Reference (Z-Protocol MTU)

Standard STM32F429 firmware uses a **`BIG_PKT_SIZE` of 1280 bytes** on Z-Protocol (`8 B` outer Z-Layer header + `8 B` inner command header = **`1264 B` max payload**). Every streaming peripheral allocates up to **`1024 B` (1 KB)** of user data per single Z-Protocol packet:

| Peripheral | Max Per Single Z-Packet | Wire Struct Size | Multi-Packet / Chunking Behavior in `user_transparent_lib` | Public Size Constant |
|---|---|---|---|---|
| **I2C** (`I2C1`, `I2C2`) | **1024 bytes** | `24 B` hdr + `1024 B` = **1048 B** | **Strict 1024 B max** per `write` / `read` / `write_read` call (`> 1024 B` returns `OMNI_ERR_INVALID_ARG`). Not auto-chunked because splitting inserts extra I2C `STOP`/`START` bus conditions; segment large EEPROM/RAM reads by register address (e.g., 128 B/chunk for MLX90640). | `OMNI_I2C_MAX_TRANSFER_BYTES` (`1024U`) |
| **SPI** (`SPI3`, `SPI4`) | **1024 bytes** | `30 B` hdr + `1024 B` = **1054 B** | • `write_read` (atomic single `~CS` LOW): **strict 1024 B TX / 1024 B RX** (`OMNI_ERR_INVALID_ARG` if exceeded).<br>• `xfer` / `write` / `read`: **arbitrary length** (auto-chunked into `1024 B` packets; firmware deasserts `~CS` between chunks — keep `<= 1024 B` when a slave requires continuous `~CS` assertion). | `OMNI_SPI_MAX_PACKET_BYTES` (`1024U`) |
| **TTL UART (`USART1`)** | **1024 bytes** | `34 B` hdr + `1024 B` = **1058 B** | • `write`: **arbitrary length** (auto-chunked in `1024 B` packets).<br>• `read`: **up to 1024 B per call**; call in a loop (or check `available()`) to drain STM32's **`8192 B` DMA RX ring buffer**. | `OMNI_USART1_MAX_PACKET_BYTES` (`1024U`), `OMNI_USART1_FW_RX_BUF_BYTES` (`8192U`) |
| **RS485 (`USART2`)** | **1024 bytes** | `34 B` hdr + `1024 B` = **1058 B** | • `write`: **arbitrary length** (auto-chunked in `1024 B` packets; DE/`~RE` toggled automatically per packet).<br>• `read` / `transact`: **up to 1024 B per call** (STM32 RX buffer is **`8192 B`**). | `OMNI_RS485_MAX_PACKET_BYTES` (`1024U`), `OMNI_RS485_FW_RX_BUF_BYTES` (`8192U`) |
| **ADC Burst** (`ADC1`, `ADC2`) | **512 samples** (`1024 B`) | `32 B` hdr + `1024 B` = **1056 B** | Up to `512 × uint16_t` single-channel (or `256` pairs dual-channel) per burst capture at up to 200 kHz. | `OMNI_ADC_MAX_BURST` (`512U`) |
| **DAC Custom LUT** (`DAC1`, `DAC2`) | **256 points** (`512 B`) | `48 B` hdr + `512 B` = **560 B** | Up to `256 × uint16_t` 12-bit waveform samples loaded into STM32 TIM6 50 kHz DDS engine. | `OMNI_DAC_MAX_LUT_POINTS` (`256U`) |
| **FLIR Frame Pull** | **960 B / chunk** (`10` chunks) | `32 B` hdr + `960 B` = **992 B** | `omni_flir_pull_frame()` automatically pulls all `10 × 6` rows = **`80×60` (9600 B)** radiometric frame. | `OMNI_FLIR_CHUNK_BYTES` (`960U`) |

---

## Quick Start

```bash
cd user_transparent_lib
make          # builds lib/libomni_transparent.a and lib/libomni_transparent.so
make test     # runs full loopback UDP + TCP + JLayer unit & integration suite
```

### Example Application

```c
#include "omni_transparent.h"
#include <stdio.h>

int main(void) {
    /* Connect over Z-UDP (or use "ztcp://192.168.0.7:15555" for Z-TCP) */
    omni_device_t *dev = omni_connect("zudp://192.168.0.7:15555");
    if (!dev) return 1;

    char ver[128];
    if (omni_get_version(dev, ver, sizeof(ver)) == OMNI_OK)
        printf("Board: %s\n", ver);

    /* TTL UART (USART1 on K3): 115200 8N1 */
    omni_usart1_open(dev, 115200, 8, 1, OMNI_UART_PARITY_NONE);
    omni_usart1_write_str(dev, "Hello from PC!\r\n");

    /* SPI3 (MOD1): Mode 3 (CPOL=1, CPHA=1) at 5.25 MHz */
    omni_spi3_t spi3;
    omni_spi3_open(&spi3, dev, OMNI_SPI_MODE_3, 5250000);

    /* DAC1 (PA4): 1 kHz, 2.0 Vpp Sine wave centered at 1.65 V */
    omni_dac1_wave_sine(dev, 1000.0f, 2.0f, 1.65f);

    /* ADC1 (PC0): Capture 256 samples at 20 kHz */
    omni_adc1_t adc1;
    omni_adc1_open(&adc1, dev, 20000, 3.3f);
    uint16_t samples[256];
    omni_adc_burst_info_t info;
    omni_adc1_capture_burst(&adc1, samples, 256, &info);

    /* Relay K1: 250 ms pulse */
    omni_relay_k1_pulse_ms(dev, 250);

    /* GPIO (Wiegand Port J4/J3 only) */
    omni_gpio_set_dir(dev, OMNI_GPIO_WD0, OMNI_GPIO_DIR_OUTPUT);
    omni_gpio_write(dev, OMNI_GPIO_WD0, OMNI_GPIO_HIGH, NULL);

    omni_disconnect(dev);
    return 0;
}
```
