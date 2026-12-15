# MicroPython Sample: I2C Master (`i2c/`)

Hardware I2C master bus scanning and register read/write on **I2C1** (`PB6` SCL / `PB7` SDA, `MOD1`/`J10`/`J11`) and **I2C2** (`PB10` SCL / `PB11` SDA, `K4`).

## API Summary (`import i2c`)

| Function | Description |
|---|---|
| `i2c.init(freq=100000, bus=1)` | Initialize `bus` (`1` = I2C1, `2` = I2C2) at `freq` Hz |
| `i2c.port(bus)` | Select active bus (`1` or `2`) for subsequent `read`/`write`/`scan` calls |
| `i2c.scan(bus=active)` | Scan 7-bit addresses `0x08..0x77`; prints & returns list of found addresses |
| `i2c.read(addr, [memaddr,] nbytes[, addrsize])` | Read `nbytes` (auto-selects 16-bit memaddr when `memaddr > 0xFF`) |
| `i2c.write(addr, [memaddr,] data[, addrsize])` | Write `int`, `bytes`, or `list[int]` to device or register |

*(Top-level builtins `i2c_scan()`, `i2c_read()`, and `i2c_write()` are also available without `import i2c`.)*

## Download & Run

```bash
python3 ../run_mpy.py --host 192.168.0.2 i2c_demo.py
```
