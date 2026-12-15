# MicroPython Sample: On-Board LEDs (`led/`)

Controls the 6 on-board LEDs (`L2`–`L7`, indexed `0`–`5`) wired to STM32F429 `PD15`–`PD10` (active HIGH).

## API Summary (`import led`)

| Function | Description |
|---|---|
| `led.on(idx=0)` | Turn LED `idx` (`0..5`) ON |
| `led.off(idx=0)` | Turn LED `idx` (`0..5`) OFF |
| `led.toggle(idx=0)` | Invert LED `idx` state |
| `led.write(idx, val)` | Set LED `idx` to `1` (ON) or `0` (OFF) |
| `led.read(idx=0)` | Read current LED output state (`0` or `1`) |

## Download & Run

```bash
# Over Wi-Fi (Z-UDP default, Port 15555):
python3 ../run_mpy.py --host 192.168.0.2 led_demo.py

# Over USB-CDC (/dev/ttyACM1):
python3 ../run_mpy.py --usb /dev/ttyACM1 led_demo.py

# Save & run directly from STM32 Bank 2 Flash:
python3 ../run_mpy.py --host 192.168.0.2 --flash led_demo.py
```
