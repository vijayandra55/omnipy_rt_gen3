# MicroPython Sample: 12-bit ADC & Temperature (`adc/`)

Single-shot 12-bit ADC readings, STM32F429 internal junction temperature, and DWT cycle-timed burst capture up to **200 kHz**.

## Hardware Pinout (`J5` Analog Header)

| Channel | STM32 Pin | ADC Peripheral | `J5` Pin(s) | Input Range |
|:---:|:---|:---|:---|:---|
| `0` (`"adc0"`, `"pc0"`) | `PC0` | `ADC1_IN10` | Pins 5 & 6 (tied) | `0.0 V` – `3.3 V` |
| `1` (`"adc1"`, `"pc1"`) | `PC1` | `ADC2_IN11` | Pin 8 | `0.0 V` – `3.3 V` |
| Internal Temp | On-die sensor | `ADC1_IN16` | Internal | `-40 °C` – `+125 °C` |

`J5` Pin 1 is `GND` and Pin 3 is `+3.3 V`.

## API Summary (`import adc`, `import temp`)

| Function | Description |
|---|---|
| `adc.read_raw(ch=0)` | Read raw 12-bit ADC code (`0..4095`) |
| `adc.read_mv(ch=0)` | Read voltage in millivolts (`0..3300`) |
| `adc.read_voltage(ch=0)` | Read voltage as float in Volts (`0.0..3.3`) |
| `adc.read(ch=0, unit="raw")` | Flexible read (`unit`: `"raw"`, `"mv"`, or `"v"`) |
| `adc.read_temp()` | Read STM32F429 internal die temperature in `°C` |
| `temp.read()` / `temp.read_f()` | Read STM32F429 internal die temperature in `°C` / `°F` |
| `adc.capture(ch=0, count=100, freq=1000, plot=False)` | DWT-timed capture (`1..256` samples, up to `200000` Hz); returns `list[int]` |
| `adc.plot(ch=0, count=100, freq=100)` | Capture and push waveform to GUI oscilloscope over UDP |

## Download & Run

```bash
python3 ../run_mpy.py --host 192.168.0.2 adc_demo.py
```

For an optional live analog loopback test, jumper `J5` Pin 4 (`DAC0/PA4`) to Pin 5 (`ADC0/PC0`) and run the `dac/` or `dac_siggen/` samples.
