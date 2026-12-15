# OmniPy STM32F429 Sample: TTL UART1 (K3 -> USART1 PA9 TX / PA10 RX)
# Tip: Jumper K3 Pin 2 (RX) <-> Pin 3 (TX) to see your message echoed back.
import uart
import time

PORT = 1
BAUD = 115200

print("=== TTL UART1 Sample (K3, %d 8N1) ===" % BAUD)

# 1. Initialize UART1 and clear old buffered bytes
uart.init(PORT, BAUD, 8, 1, 0)
uart.flush(PORT)

# 2. Send a text message and read any loopback or peer reply
msg = b"Hello from OmniPy UART1!\r\n"
sent = uart.write(PORT, msg)
time.sleep_ms(30)
print("TX (%d B): %s" % (sent, msg.decode().strip()))
print("RX waiting:", uart.available(PORT), "bytes")

rx = uart.read(PORT, 64, 300)
print("RX (%d B): %s" % (len(rx), repr(rx) if rx else "(none - jumper K3 RX<->TX for loopback)"))

# 3. Send a short binary packet
packet = bytes([0xAA, 0x55, 0x01, 0x02, 0x03, 0x04])
_ = uart.write(PORT, packet)
time.sleep_ms(30)
rx_bin = uart.read(PORT, 64, 300)
hex_rx = " ".join(["%02X" % b for b in rx_bin]) if rx_bin else "(none)"
print("BIN RX (%d B): %s" % (len(rx_bin), hex_rx))

print("TTL UART1 sample done!")
