# MicroPython Sample: Piezo Buzzer BZ1 (`buzzer/`)

Controls the on-board active 3V piezo buzzer `BZ1` wired to STM32F429 `PA6` (active HIGH).

## API Summary (`import buzzer`)

| Function | Description |
|---|---|
| `buzzer.on()` | Turn buzzer continuously ON |
| `buzzer.off()` | Turn buzzer OFF |
| `buzzer.toggle()` | Invert buzzer state |
| `buzzer.write(val)` | Set buzzer to `1` (ON) or `0` (OFF) |
| `buzzer.beep(ms=100)` | Sound buzzer for `ms` milliseconds |
| `buzzer.read()` | Read current buzzer state (`0` or `1`) |

## Download & Run

```bash
# Over Wi-Fi (Port 15555):
python3 ../run_mpy.py --host 192.168.0.2 buzzer_demo.py

# Over USB-CDC (/dev/ttyACM1):
python3 ../run_mpy.py --usb /dev/ttyACM1 buzzer_demo.py
```
