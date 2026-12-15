# Bare-Metal STM32F429 Programming Tutorial (Cortex-M4)

This minimal bare-metal example is structured for learning STM32F429 embedded programming from the ground up without HAL or vendor libraries.

---

## What You Will Learn

1. **How Microcontrollers Boot**:
   - The vector table in `startup_stm32f429.c` placed at address `0x08000000` (Flash memory).
   - How hardware loads the Main Stack Pointer (MSP) from `0x08000000` and the Reset vector (`Reset_Handler`) from `0x08000004`.
2. **C Runtime Startup**:
   - Copying initialized global variables (`.data`) from Flash into SRAM.
   - Zeroing uninitialized global variables (`.bss`) in SRAM.
   - Branching into `main()`.
3. **Register-Level Peripheral Control**:
   - Enabling the `GPIOD` clock via `RCC_AHB1ENR`.
   - Configuring `PD15` (LED1) and `PD14` (LED2) as outputs via `GPIOD_MODER` and alternating them via `GPIOD_ODR`.
4. **Flashing and Debugging with JTAG**:
   - Discovering the JTAG scan chain (STM32 Boundary Scan TAP + ARM CoreSight DAP).
   - Sampling live pin states via JTAG Boundary Scan (`--bsr`).
   - Halting, single-stepping, inspecting registers/SRAM, and flashing over JTAG.

---

## Building the Binary

Make sure `arm-none-eabi-gcc` is installed (or run `source ../../../setup_tools.sh` once from the SDK root):

```bash
cd cli_jtag/example/led_blink
make
```

Outputs:
- `blink.elf`: ELF executable with debug symbols.
- `blink.bin`: Raw flash binary image for address `0x08000000`.

---

## Flashing via JTAG

Ensure your target emulator JTAG port (`4545`) is active (Android **Omnipy RT** in **Pos 2: REMOTE JTAG**, or local PC QEMU), then run:

```bash
# Local PC QEMU (127.0.0.1:4545):
make flash

# Remote Android Omnipy RT Emulator:
make flash JTAG_HOST=192.168.0.213
# or manually:
../../bin/cli_jtag -h 192.168.0.213 -p 4545 -f blink.bin
```

---

## Educational Experiments with `cli_jtag`

```bash
# 1. Inspect JTAG scan chain (Boundary Scan TAP + Cortex-M4 DAP):
../../bin/cli_jtag -h <emulator-ip> -s

# 2. Scan live GPIO pins across ports A to I:
../../bin/cli_jtag -h <emulator-ip> -b

# 3. Halt the CPU and inspect registers:
../../bin/cli_jtag -h <emulator-ip> --halt
../../bin/cli_jtag -h <emulator-ip> --regs

# 4. Single-step an instruction:
../../bin/cli_jtag -h <emulator-ip> --step
../../bin/cli_jtag -h <emulator-ip> --regs

# 5. Inspect SRAM (g_heartbeat_counter & g_app_banner at 0x20000000):
../../bin/cli_jtag -h <emulator-ip> --read 0x20000000 64

# 6. Resume execution:
../../bin/cli_jtag -h <emulator-ip> --resume
```
