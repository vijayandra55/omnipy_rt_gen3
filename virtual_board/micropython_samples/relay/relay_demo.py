# OmniPy STM32F429 Sample: Relay K1 (PD7 / Connector J6)
import relay
import time

print("=== Relay K1 Sample ===")

# 1. Turn relay ON (closed) and read back its state
relay.on(0)
print("Relay ON     -> state =", relay.read(0))
time.sleep_ms(300)

# 2. Turn relay OFF (open)
relay.off(0)
print("Relay OFF    -> state =", relay.read(0))
time.sleep_ms(300)

# 3. Toggle relay ON then OFF
relay.toggle(0)
print("Relay toggle -> state =", relay.read(0))
time.sleep_ms(300)
relay.toggle(0)
print("Relay toggle -> state =", relay.read(0))
time.sleep_ms(200)

# 4. Write explicit state (1 = ON, 0 = OFF)
relay.write(0, 1)
time.sleep_ms(300)
relay.write(0, 0)

print("Relay sample done!")
