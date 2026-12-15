# OmniPy STM32F429 Sample: Piezo Buzzer BZ1 (PA6)
import buzzer
import time

print("=== Buzzer Sample ===")

# 1. Manual ON / OFF and state readback
buzzer.on()
print("Buzzer ON     -> state =", buzzer.read())
time.sleep_ms(80)
buzzer.off()
print("Buzzer OFF    -> state =", buzzer.read())
time.sleep_ms(100)

# 2. Toggle and write
buzzer.toggle()
time.sleep_ms(60)
buzzer.write(0)
time.sleep_ms(100)

# 3. Simple double-beep helper
print("Playing double beep...")
buzzer.beep(80)
time.sleep_ms(100)
buzzer.beep(80)
buzzer.off()

print("Buzzer sample done!")
