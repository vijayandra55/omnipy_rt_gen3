# OmniPy STM32F429 Sample: Hardware 50 kHz DDS Function Generator (TIM6 -> DAC0/DAC1)
# Outputs on J5: DAC0 = PA4 (pins 4 & 7), DAC1 = PA5 (pin 2)
import siggen
import dac
import adc
import math
import time

print("=== DAC Signal Generator (TIM6 DDS) Sample ===")

# 1. 1 kHz Sine wave on DAC0 + concurrent ADC0 capture
st = siggen.sine(0, freq=1000, amp_mv=2400, offset_mv=1650)
cap = adc.capture(0, 64, 20000)
print("1. Sine 1 kHz on DAC0: active=%s fs=%d Hz | ADC0=[%d..%d]" % (
    st["active"], st["sample_rate_hz"], min(cap), max(cap)))

# 2. 500 Hz Square wave with 25% duty cycle on DAC0
st = siggen.square(0, freq=500, amp_mv=3000, offset_mv=1650, duty=25)
print("2. Square 500 Hz (duty=%.0f%%) on DAC0 | live DOR=%d" % (st["duty"], siggen.live(0)))
time.sleep_ms(50)

# 3. Dual-channel simultaneous output: DAC0 Triangle + DAC1 90-deg Sine
_ = siggen.triangle(0, freq=200, amp_mv=2200, offset_mv=1650)
_ = siggen.sine(1, freq=400, amp_mv=2200, offset_mv=1650, phase=90)
print("3. Dual-channel active: ch0_run=%s, ch1_run=%s" % (
    siggen.status(0)["ch0_run"], siggen.status(1)["ch1_run"]))
time.sleep_ms(50)

# 4. Custom 64-point waveform table (fundamental + 3rd harmonic)
lut = [int(2048 + 1300 * math.sin(2 * math.pi * i / 64) +
           450 * math.sin(6 * math.pi * i / 64)) for i in range(64)]
_ = siggen.custom(0, samples=lut, freq=500)
print("4. Custom 64-pt LUT running on DAC0 @ 500 Hz | live DOR=%d" % siggen.live(0))
time.sleep_ms(50)

# 5. Timed auto-stop burst (150 ms)
siggen.stop()
_ = siggen.sine(0, freq=1000, amp_mv=2000, offset_mv=1650, duration_ms=150)
print("5. Timed 150 ms burst: running now =", siggen.status(0)["ch0_run"])
time.sleep_ms(250)
print("   After 250 ms:       running now =", siggen.status(0)["ch0_run"])

# 6. Stop DDS and return both DACs to 0 V
siggen.stop()
dac.write(0, 0)
dac.write(1, 0)
print("Signal generator sample done!")
