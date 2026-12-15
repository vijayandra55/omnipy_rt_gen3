# MicroPython Sample: Dual 12-bit DAC (`dac/`)

Direct 12-bit voltage and raw register output on both STM32F429 hardware DAC channels (`DAC0/PA4` and `DAC1/PA5`), with live hardware `DAC->DOR` readback and optional `J5` ADC loopback detection.

## Hardware Pinout (`J5` Analog Header)

| Channel | STM32 Pin | DAC Peripheral | `J5` Pin(s) | Board Silkscreen |
|:---:|:---|:---|:---|:---|
| `0` (`"dac0"`, `"pa4"`) | `PA4` | `DAC_OUT1` | Pins 4 & 7 (tied) | `DAC2` |
| `1` (`"dac1"`, `"pa5"`) | `PA5` | `DAC_OUT2` | Pin 2 | `DAC1` |

> **Note:** On `wifi_omnipy_v105C` PCBs, the `J5` silkscreen labels `DAC1` and `DAC2` are swapped relative to STM32 `DAC_OUT1` (`PA4`) and `DAC_OUT2` (`PA5`). In software, `channel=0` always drives `PA4` (`DAC_OUT1`) and `channel=1` always drives `PA5` (`DAC_OUT2`).

## API Summary (`import dac`)

| Function | Description |
|---|---|
| `dac.start(ch=0)` | Enable DAC channel (`0` or `1`) |
| `dac.stop(ch=0)` | Stop DAC channel (also stops TIM6 DDS on that channel) |
| `dac.write(ch, val)` | Write 12-bit raw code (`0..4095`); single-arg form `dac.write(val)` targets `ch=0` |
| `dac.write_voltage(ch, volts)` | Write analog output voltage (`0.0..3.3 V`) |
| `dac.read(ch=0)` | Read live 12-bit `DAC->DOR` output register (`0..4095`) |
| `dac.siggen_start(...)` / `dac.siggen_stop(...)` / `dac.siggen_status(...)` / `dac.live(...)` | Hardware TIM6 DDS function generator control (also exposed via `import siggen`) |

## Download & Run

```bash
python3 ../run_mpy.py --host 192.168.0.2 dac_demo.py
```

For real-time analog loopback verification, jumper `J5` Pin 4 (`DAC0/PA4`) → Pin 5 (`ADC0/PC0`) and/or Pin 2 (`DAC1/PA5`) → Pin 8 (`ADC1/PC1`).
