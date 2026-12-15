# OmniPy STM32F429 Sample: Half-Duplex RS485 (Connector J2 -> USART2)
# Optional PC peer test: python3 rs485_host_peer.py --port /dev/ttyUSB3
import rs485
import time

BAUD = 115200

print("=== RS485 Sample (J2, %d 8N1) ===" % BAUD)

# 1. Initialize RS485 (DE/RE direction is handled automatically by hardware)
rs485.init(BAUD, 8, 1, 0)
rs485.flush()
time.sleep_ms(50)

# 2. Send two ASCII pings and wait for replies
for i in (1, 2):
    msg = ("STM32_RS485_PING:%d\r\n" % i).encode()
    rs485.flush()
    _ = rs485.write(msg)
    rx = rs485.read(128, 1200)
    print("Ping %d -> RX (%d B): %s" % (i, len(rx), repr(rx) if rx else "(timeout)"))
    time.sleep_ms(100)

# 3. One-call send + receive using rs485.trx()
req = bytes([0xAA, 0x55, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06])
rep = rs485.trx(req, 64, 1200)
hex_rep = " ".join(["%02X" % b for b in rep]) if rep else "(timeout)"
print("Binary trx -> RX (%d B): %s" % (len(rep), hex_rep))

print("RS485 sample done!")
