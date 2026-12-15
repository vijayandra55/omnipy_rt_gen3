# OmniPy STM32F429 Sample: SPI Master (SPI1 on U3 & SPI2 on MOD1)
import spi

def to_hex(data):
    return " ".join(["%02X" % b for b in data])

print("=== SPI Master Sample ===")

# 1. SPI1 (bus=1, U3 socket -> HW SPI4) at 1 MHz, Mode 0
spi.init(1, 1000000, 0)
status = spi.xfer(1, [0xFF])[0]       # Full-duplex transfer (nRF24 NOP)
cfg    = spi.xfer(1, [0x00, 0xFF])    # Read 1-byte register 0x00 (CONFIG)
addr   = spi.write_read(1, [0x0A], 5) # Single-CS command + 5-byte read
print("SPI1 STATUS     = 0x%02X" % status)
print("SPI1 CONFIG     =", to_hex(cfg))
print("SPI1 RX_ADDR_P0 =", to_hex(addr))

# If a radio responds on SPI1, test writing and restoring RF_CH (0x05)
if status not in (0x00, 0xFF):
    orig_ch = spi.xfer(1, [0x05, 0xFF])[1]
    test_ch = 0x4C if orig_ch != 0x4C else 0x2A
    _ = spi.write(1, [0x20 | 0x05, test_ch])
    got_ch = spi.xfer(1, [0x05, 0xFF])[1]
    _ = spi.write(1, [0x20 | 0x05, orig_ch])  # Restore original channel
    print("SPI1 RF_CH write/restore: 0x%02X -> 0x%02X -> 0x%02X" % (orig_ch, got_ch, orig_ch))

# 2. SPI2 (bus=2, MOD1/J10 -> HW SPI3) at 1 MHz, Mode 0
spi.init(2, 1000000, 0)
rx2 = spi.xfer(2, [0x9F, 0x00, 0x00, 0x00])
print("SPI2 xfer       =", to_hex(rx2))

print("SPI sample done!")
