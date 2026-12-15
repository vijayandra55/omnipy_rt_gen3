# MicroPython Sample: Hardware TIM6 DDS DAC Function Generator (`dac_siggen/`)

Interrupt-driven **50 kHz** dual-channel Direct Digital Synthesis (DDS) waveform generator powered by STM32F429 `TIM6_DAC_IRQHandler`. Generates continuous or timed waveforms in the background while MicroPython continues executing or sampling ADC inputs.

## Hardware Outputs (`J5` Analog Header)

| Channel | Selector Values | STM32 Pin | `J5` Pin(s) |
|:---:|:---|:---|:---|
| `DAC0` | `0`, `"dac0"`, `"pa4"` | `PA4` (`DAC_OUT1`) | Pins 4 & 7 (tied) |
| `DAC1` | `1`, `"dac1"`, `"pa5"` | `PA5` (`DAC_OUT2`) | Pin 2 |
| Both | `2`, `"both"`, `"all"` | `PA4` + `PA5` | Pins 2, 4, 7 |

## Supported Shapes

| Shape Name | ID | Description |
|---|:---:|---|
| `"dc"` | `0` | Constant DC offset (`offset_mv`) |
| `"sine"` | `1` | High-resolution 256-entry interpolated sine wave |
| `"square"` | `2` | Variable duty-cycle square / PWM (`duty`: `0..100 %`) |
| `"triangle"` | `3` | Symmetric triangle wave |
| `"sawtooth"` | `4` | Rising sawtooth ramp |
| `"revsaw"` | `5` | Falling reverse-sawtooth ramp |
| `"custom"` | `6` | Arbitrary 12-bit waveform LUT (up to 220 samples, `0..4095`) |

## API Summary (`import siggen` or `dac.siggen_*`)

| Function | Description |
|---|---|
| `siggen.start(channel=0, shape="sine", freq=1000, amp_mv=2400, offset_mv=1650, duty=50, phase=0, duration_ms=0, samples=None)` | Start hardware DDS; returns status `dict` (`dac.siggen_start(...)` is an alias) |
| `siggen.sine(channel=0, freq=1000, amp_mv=2400, offset_mv=1650, phase=0, duration_ms=0)` | Convenience helper for Sine |
| `siggen.square(channel=0, freq=1000, amp_mv=2400, offset_mv=1650, duty=50, phase=0, duration_ms=0)` | Convenience helper for Square/PWM |
| `siggen.triangle(...)` / `siggen.sawtooth(...)` / `siggen.revsaw(...)` / `siggen.dc(channel=0, offset_mv=1650)` | Convenience helpers for Triangle, Sawtooth, Reverse-Sawtooth, and DC |
| `siggen.custom(channel, samples, freq=500, phase=0, duration_ms=0)` | Upload & play a custom 12-bit LUT (`0..4095`, up to 220 points) |
| `siggen.stop(channel="both")` | Stop one or both DDS channels (`dac.siggen_stop(...)` alias) |
| `siggen.status(channel=0)` | Return `dict`: `active`, `ch0_run`, `ch1_run`, `shape` (`0..6`), `freq_hz`, `amp_mv`, `offset_mv`, `duty`, `phase`, `sample_rate_hz`, `live_val0`, `live_val1` |
| `siggen.live(channel=0)` | Read instantaneous 12-bit hardware `DAC->DOR1`/`DAC->DOR2` value (`dac.live(...)` alias) |

## Download & Run

```bash
python3 ../run_mpy.py --host 192.168.0.2 dac_siggen_demo.py
```

Probe `J5` Pin 4 (`DAC0/PA4`) and Pin 2 (`DAC1/PA5`) with an oscilloscope, or jumper `J5` Pin 4 → Pin 5 (`ADC0/PC0`) to observe the live sine wave directly in the script's concurrent `adc.capture()` readout.
