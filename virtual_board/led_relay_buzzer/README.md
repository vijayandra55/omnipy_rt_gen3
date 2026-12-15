# OmniPy STM32F429 Bare-Metal Learning Starter (`led_relay_buzzer`)

A completely self-contained **bare-metal C (no FreeRTOS)** starter project for the **OmniPy STM32F429ZIT6** board and emulator.

This project implements the **exact same interactive features** as [../freertos_led_relay_buzzer](../freertos_led_relay_buzzer/README.md) — LED1–LED6 bounce chase, non-blocking Relay `300 ms` pulse & toggle, non-blocking Buzzer beep, User Switch `SW2`, 1-second uptime counter, and Debug6 UART CLI — using a **1 ms SysTick non-blocking cooperative superloop** (~3.7 KB Flash, zero RTOS overhead). Comparing the two projects side-by-side is an ideal way to learn how bare-metal firmware contrasts with a preemptive RTOS.

---

## Folder Layout

```text
led_relay_buzzer/
├── README.md                         This guide
├── compile.sh                        Build firmware (./compile.sh [clean])
├── program.sh                        Build & flash via Remote JTAG :15554 (./program.sh [ip])
├── run.sh                            Flash, run & stream live Debug6 UART (./run.sh [ip])
├── run_debug.sh                      Flash, halt at Reset & open debugger (./run_debug.sh [ip])
├── makefile                          Build, jtag_program, flash, debug, uart & restore targets
├── config.inc                        Toolchain, include paths & Cortex-M4 flags
├── config.src                        BSP & application source file list
├── emulator.ini                      Default target IP (127.0.0.1) & JTAG port (15554)
├── linker/
│   └── stm32f429_flash.ld            2 MB Flash (0x08000000) / 256 KB SRAM (0x20000000)
├── bsp/
│   ├── startup_stm32f429.c           Vector table (SysTick -> 1 ms tick), .data/.bss init
│   ├── board_bsp.h                   Hardware API for LED1..6, Relay, Buzzer, SW2 & USART6
│   └── board_bsp.c                   Atomic BSRR GPIO drivers, SysTick & USART6 driver
├── src/
│   └── main.c                        Non-blocking superloop: LED + Relay + Buzzer + SW2 + CLI
└── tools/
    └── stm32_remote_jtag.py          Standalone Python 3 JLayer v1 flasher & debugger
```

---

## Hardware Pin Map

| Peripheral | STM32F429 Pin | Polarity | BSP Functions |
|---|---|---|---|
| **LED1 – LED6** (`L2`–`L7`) | `PD15` – `PD10` | Active HIGH | `led_on()`, `led_off()`, `led_toggle()`, `led_set_mask()` |
| **Relay K1** | `PD7` | Active HIGH | `relay_on()`, `relay_off()`, `relay_toggle()`, `relay_is_on()` |
| **Buzzer** | `PA6` | Active HIGH | `buzzer_on()`, `buzzer_off()`, `buzzer_beep()` |
| **User Switch SW2** | `PA8` | Active LOW (pull-up) | `switch_is_pressed()` |
| **Debug6 UART** | `USART6` (`0x40011400`) | 115200 8N1 | `uart6_putc()`, `uart6_puts()`, `uart6_printf()`, `uart6_getc()` |

---

## Quick Start

1. **Put the emulator in Remote JTAG mode**:
   - **Android Omnipy RT App**: Go to **Emu Mode → Board** and flip **BOARD SWITCH** to **Pos 2 (`REMOTE JTAG`)**.
   - **PC QEMU Emulator**: Run `./run_emu.sh` (defaults to `127.0.0.1:15554`).
2. **Use the helper scripts** (pass your phone IP or set `IP=` in `emulator.ini`):
   ```bash
   ./compile.sh                      # build bin/user_app.{elf,bin,hex,lss,sym}
   ./program.sh 192.168.0.213        # flash via :15554, verify CRC32 & start immediately
   ./run.sh 192.168.0.213            # flash, run & stream live Debug6 UART logs
   ./run_debug.sh 192.168.0.213      # flash, halt at Reset_Handler & open JTAG debugger
   ```
3. **Or use `make` directly**:
   ```bash
   make
   make jtag_program JTAG_HOST=192.168.0.213
   make uart JTAG_HOST=192.168.0.213
   make debug JTAG_HOST=192.168.0.213
   make restore JTAG_HOST=192.168.0.213
   ```

---

## Interactive Debug6 UART Commands

| Key | Action |
|---|---|
| `1`–`6` | Toggle LED1–LED6 individually (pauses auto-blink) |
| `a` | Toggle automatic LED blink/chase ON/OFF |
| `f` | Cycle LED blink speed (`250 ms` → `125 ms` → `500 ms`) |
| `r` | Toggle Relay (`PD7`) |
| `p` | Pulse Relay (`PD7`) ON for `300 ms` then OFF (non-blocking) |
| `b` | Beep Buzzer (`PA6`) for `120 ms` (non-blocking) |
| `t` | Run full LED + Relay + Buzzer self-test sequence |
| `s` | Show live board status (`tick`, `up`, `leds`, `relay`, `beeps`, `sw2`) |
| `?` / `h` | Print command help |

---

## Bare-Metal (`led_relay_buzzer`) vs FreeRTOS (`freertos_led_relay_buzzer`)

| Feature | `led_relay_buzzer` (Bare-Metal) | `freertos_led_relay_buzzer` (FreeRTOS V10.3.1) |
|---|---|---|
| Flash Size | ~3.7 KB | ~12.8 KB |
| SRAM / Heap | ~64 B globals + single `MSP` stack | ~33 KB (32 KB `heap_4` + per-task `PSP` stacks) |
| Concurrency | Single `for (;;)` loop polling `millis()` timers | 4 preemptive tasks + 2 Queues + Mutex + SW Timer |
| Blocking Calls | `delay_ms()` inside `demo_self_test()` stalls loop | `vTaskDelay()` yields CPU so other tasks keep running |
| Live SRAM Struct | `g_app_status` (`magic = "BARE"`) | `g_rtos_status` (`magic = "RTOS"`) |
