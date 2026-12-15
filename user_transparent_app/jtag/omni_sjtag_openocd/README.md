# OmniPy Synthetic JTAG / SWD — OpenOCD Glue, GDB Server & PC CLI

Bridges **OpenOCD 0.12.0**, **`gdb-multiarch` / `arm-none-eabi-gdb`**, and direct PC firmware flashing over **Wi-Fi Z-Protocol (`zudp://`, `ztcp://`)** or **USB-CDC (`serial://`)** to an OmniPy Gen3 board running the hardware **TIM8 + DMA2 Software JTAG Core Library** (`WENP_CMD_SJTAG = 175`) on the 50 Ω-protected Wiegand Port (`J4`/`J3`).

## Build

```bash
make
```

## 1. Stock OpenOCD 0.12.0 + GDB over Wi-Fi Z-Protocol (SWD)

Terminal 1 — Start the OmniPy OpenOCD SWD Glue:
```bash
./omni_sjtag_bridge --target zudp://192.168.0.8:15555 --freq 1000000 --dma 1 \
    --openocd-swd-pty /tmp/omni_sjtag_swd
```

Terminal 2 — Start Stock OpenOCD:
```bash
openocd -f openocd_omni_swd.cfg
```

Terminal 3 — Attach GDB (step, breakpoints, regs, flash `load`):
```bash
gdb-multiarch -ex "target remote 127.0.0.1:3333" \
    -ex "monitor halt" -ex "info registers" -ex "stepi" -ex "continue"
```

## 2. Stock OpenOCD 0.12.0 over 4-Wire JTAG (`remote_bitbang`)

```bash
./omni_sjtag_bridge --target zudp://192.168.0.8:15555 --iface jtag --freq 500000 --dma 1 \
    --openocd-rbb-port 9824
openocd -f openocd_omni_rbb_jtag.cfg
```

## 3. Direct High-Speed GDB Server (No OpenOCD Required)

```bash
./omni_sjtag_bridge --target zudp://192.168.0.8:15555 --freq 1000000 --dma 1 --gdb-port 3333
gdb-multiarch -ex "target remote 127.0.0.1:3333"
```

## 4. Direct PC CLI (Configure Freq/Polarity/DMA, Flash, Step, Run)

```bash
./omni_sjtag_bridge --target zudp://192.168.0.8:15555 --freq 2000000 --cpol 0 --dma 1 probe
./omni_sjtag_bridge --target zudp://192.168.0.8:15555 halt
./omni_sjtag_bridge --target zudp://192.168.0.8:15555 step 5
./omni_sjtag_bridge --target zudp://192.168.0.8:15555 run
./omni_sjtag_bridge --target zudp://192.168.0.8:15555 flash firmware.bin 0x08000000
```
