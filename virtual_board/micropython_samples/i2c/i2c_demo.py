# OmniPy STM32F429 Sample: I2C Master (I2C1 PB6/PB7 & I2C2 PB10/PB11)
import i2c

print("=== I2C Bus Scan Sample ===")

for bus in (1, 2):
    i2c.init(100000, bus)  # 100 kHz Standard Mode
    _ = i2c.port(bus)
    devs = i2c.scan(bus)
    addrs = " ".join(["0x%02X" % a for a in devs]) if devs else "none"
    print("I2C%d devices: [%s]" % (bus, addrs))

    # Read a register if a common sensor is connected on this bus
    if 0x68 in devs:
        who = i2c.read(0x68, 0x75, 1)
        if who:
            print("  MPU-9250 (0x68) WHO_AM_I = 0x%02X" % who[0])
    if 0x33 in devs:
        ctrl = i2c.read(0x33, 0x800D, 2)
        if len(ctrl) == 2:
            print("  MLX90640 (0x33) CTRL1 = 0x%04X" % ((ctrl[0] << 8) | ctrl[1]))
    if 0x27 in devs:
        print("  LCD1602 (0x27) state =", i2c.read(0x27, 1))
    if 0x50 in devs:
        print("  EEPROM (0x50) header =", i2c.read(0x50, 0x00, 4))

_ = i2c.port(1)  # Restore default bus
print("I2C sample done!")
