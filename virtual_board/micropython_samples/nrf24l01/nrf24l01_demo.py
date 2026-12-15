# OmniPy STM32F429 Sample: nRF24L01 / nRF24L01+ Radio over SPI1 (Socket U3)
# Wiring (HW SPI4): CSN=PE11, SCK=PE12, MISO=PE13, MOSI=PE14
import spi

BUS = 1

def to_hex(data, sep=":"):
    return sep.join(["%02X" % b for b in data])

def read_reg(reg, n=1):
    rx = spi.xfer(BUS, [reg & 0x1F] + ([0xFF] * n))
    return rx[1:]

def write_reg(reg, data):
    payload = [data & 0xFF] if isinstance(data, int) else list(data)
    _ = spi.xfer(BUS, [0x20 | (reg & 0x1F)] + payload)

print("=== nRF24L01+ Radio SPI Sample ===")
spi.init(BUS, 1000000, 0)

status = spi.xfer(BUS, [0xFF])[0]
cfg    = read_reg(0x00)[0]

if status in (0x00, 0xFF) or cfg == 0xFF:
    print("No nRF24L01+ detected on socket U3 (STATUS=0x%02X)" % status)
else:
    rf_ch  = read_reg(0x05)[0]
    rf_set = read_reg(0x06)[0]
    rx_p0  = read_reg(0x0A, 5)
    tx_adr = read_reg(0x10, 5)

    print("STATUS     = 0x%02X" % status)
    print("CONFIG     = 0x%02X (PWR_UP=%d, PRIM_RX=%d)" % (cfg, (cfg >> 1) & 1, cfg & 1))
    print("RF_CH      = %d (%d MHz)" % (rf_ch & 0x7F, 2400 + (rf_ch & 0x7F)))
    print("RF_SETUP   = 0x%02X" % rf_set)
    print("RX_ADDR_P0 =", to_hex(rx_p0))
    print("TX_ADDR    =", to_hex(tx_adr))

    # Non-destructive register write / verify / restore test on RF_CH (0x05)
    test_ch = 0x4C if rf_ch != 0x4C else 0x2A
    write_reg(0x05, test_ch)
    got = read_reg(0x05)[0]
    write_reg(0x05, rf_ch)  # Restore original channel
    restored = read_reg(0x05)[0]
    print("RF_CH test: orig=0x%02X -> wrote=0x%02X (read=0x%02X) -> restored=0x%02X (%s)" % (
        rf_ch, test_ch, got, restored, "OK" if got == test_ch and restored == rf_ch else "FAIL"))

print("nRF24L01+ sample done!")
