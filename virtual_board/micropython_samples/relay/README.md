# MicroPython Sample: Relay K1 (`relay/`)

Controls the on-board electromechanical Songle relay `K1` (connector `J6` NO/COM/NC) wired to STM32F429 `PD7` (active HIGH).

## API Summary (`import relay`)

| Function | Description |
|---|---|
| `relay.on(ch=0)` | Energize / close relay contacts |
| `relay.off(ch=0)` | De-energize / open relay contacts |
| `relay.toggle(ch=0)` | Invert relay state |
| `relay.write(ch, val)` | Set relay to `1` (ON) or `0` (OFF) |
| `relay.read(ch=0)` | Read current relay state (`0` or `1`) |

## Download & Run

```bash
# Over Wi-Fi (Port 15555):
python3 ../run_mpy.py --host 192.168.0.2 relay_demo.py

# Over USB-CDC (/dev/ttyACM1):
python3 ../run_mpy.py --usb /dev/ttyACM1 relay_demo.py
```
