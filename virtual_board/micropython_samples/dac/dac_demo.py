# OmniPy STM32F429 Sample: Dual 12-bit DAC (DAC0=PA4, DAC1=PA5 on J5)
# Tip: Jumper J5 pin 4 (DAC0) -> pin 5 (ADC0) to read back the voltage on ADC0.
import dac
import adc
import time

print("=== Dual 12-bit DAC Sample ===")

dac.start(0)
dac.start(1)

# 1. Sweep voltages from 0.0 V to 3.3 V (DAC1 moves opposite to DAC0)
for v in (0.0, 0.825, 1.65, 2.475, 3.3):
    dac.write_voltage(0, v)
    dac.write_voltage(1, 3.3 - v)
    time.sleep_ms(20)
    print("DAC0=%.2fV (DOR=%4d, ADC0=%.2fV) | DAC1=%.2fV (DOR=%4d, ADC1=%.2fV)" % (
        v, dac.read(0), adc.read_voltage(0),
        3.3 - v, dac.read(1), adc.read_voltage(1)))

# 2. Write raw 12-bit codes directly (0..4095)
dac.write(0, 2048)  # ~1.65 V (mid-scale)
dac.write(1, 1024)  # ~0.825 V (quarter-scale)
time.sleep_ms(10)
print("Raw write -> DAC0 DOR=%d, DAC1 DOR=%d" % (dac.read(0), dac.read(1)))

# 3. Reset outputs to 0 V and stop
dac.write(0, 0)
dac.write(1, 0)
dac.stop(0)
dac.stop(1)
print("DAC sample done!")
