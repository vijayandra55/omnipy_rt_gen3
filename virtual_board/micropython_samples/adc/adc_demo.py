# OmniPy STM32F429 Sample: 12-bit ADC & Internal Die Temperature
# Hardware (Connector J5): ADC0 = PC0 (pins 5 & 6), ADC1 = PC1 (pin 8)
import adc
import temp

print("=== ADC & Temperature Sample ===")

# 1. Single-shot readings on ADC0 and ADC1 (0..4095 -> 0.0..3.3 V)
for ch in (0, 1):
    raw = adc.read_raw(ch)
    mv  = adc.read_mv(ch)
    v   = adc.read_voltage(ch)
    print("ADC%d: raw=%4d | %4d mV | %.3f V" % (ch, raw, mv, v))

# 2. On-die STM32F429 temperature sensor
print("STM32 Die Temp: %.1f C (%.1f F)" % (temp.read(), temp.read_f()))

# 3. High-speed burst capture (128 samples @ 20 kHz on ADC0)
samples = adc.capture(0, 128, 20000)
avg = sum(samples) / len(samples)
print("ADC0 capture (%d @ 20 kHz): min=%d max=%d avg=%.1f" % (
    len(samples), min(samples), max(samples), avg))
print("  first 8 samples:", samples[:8])

print("ADC sample done!")
