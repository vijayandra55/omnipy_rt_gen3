# OmniPy STM32F429 Sample: On-Board LEDs (LED0..LED5 -> PD15..PD10)
import led
import time

print("=== LED Sample (LED0..LED5) ===")

# 1. Basic control on LED0: on, read, toggle, write
led.on(0)
print("LED0 on     -> state =", led.read(0))
time.sleep_ms(200)

led.toggle(0)
print("LED0 toggle -> state =", led.read(0))
time.sleep_ms(200)

led.write(0, 1)
time.sleep_ms(200)
led.write(0, 0)

# 2. Bounce chase across all 6 LEDs (LED0 -> LED5 -> LED0)
print("Running LED chase...")
for i in [0, 1, 2, 3, 4, 5, 4, 3, 2, 1, 0]:
    led.on(i)
    time.sleep_ms(80)
    led.off(i)

# 3. Flash all 6 LEDs together, then turn all OFF
for i in range(6):
    led.on(i)
time.sleep_ms(200)
for i in range(6):
    led.off(i)

print("LED sample done!")
