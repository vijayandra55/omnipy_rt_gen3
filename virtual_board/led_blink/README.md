# OmniPy STM32F429 End-User Starter SDK

A self-contained C starter template for writing, compiling, flashing, and debugging short STM32F429 embedded applications on the OmniPy Emulator (over Remote JTAG Port `15554`).

## Folder Layout

```
led_blink/
├── makefile                  Build, jtag_program, flash, run, debug & restore targets
├── config.inc                Toolchain, include paths & compiler/linker flags
├── config.src                Source file list (add your own .c files here)
├── emulator.ini              Target emulator IP address & Port 15554
├── linker/
│   └── stm32f429_flash.ld    2 MB Flash (0x08000000) / 256 KB SRAM (0x20000000)
├── bsp/
│   ├── startup_stm32f429.c   Cortex-M4 vector table, .data/.bss init, SysTick
│   ├── board_bsp.h           Simple API for LEDs, Relay, Buzzer, Switch & UART6
│   └── board_bsp.c           Bare-metal STM32F429 peripheral drivers
├── src/
│   └── main.c                Simple beginner app: LED1..LED6 blink + SW2/Relay/Buzzer
└── tools/
    └── stm32_remote_jtag.py  Standalone Python 3 JTAG flasher & debugger
```

## Hardware Pin Map

| Peripheral | STM32F429 Pin | BSP Functions |
|---|---|---|
| LED1 – LED6 | `PD15` – `PD10` | `led_on(1..6)`, `led_off()`, `led_toggle()`, `led_set_mask()` |
| Relay | `PD7` | `relay_on()`, `relay_off()`, `relay_toggle()`, `relay_is_on()` |
| Buzzer | `PA6` | `buzzer_on()`, `buzzer_off()`, `buzzer_beep(ms)` |
| User Switch SW2 | `PA8` (active-low) | `switch_is_pressed()` |
| Debug6 UART | `USART6` (`0x40011400`) | `uart6_puts()`, `uart6_printf()`, `uart6_getc()` |

## Quick Start

1. **Set emulator IP** in `emulator.ini`:
   ```ini
   [Emulator]
   IP=127.0.0.1        # or the host LAN IP of the PC running the emulator
   ```
2. **Compile the example**:
   ```bash
   make
   ```
   Outputs: `bin/user_app.elf`, `bin/user_app.bin`, `bin/user_app.hex`, `bin/user_app.lss` (disassembly), and `bin/user_app.sym`.
3. **Flash and run in the emulator**:
   ```bash
   make jtag_program JTAG_HOST=<phone-ip>  # erase, program, verify CRC32, and run
   make uart JTAG_HOST=<phone-ip>          # watch live Debug6 UART output
   ```
4. **Step-through & debug interactively**:
   ```bash
   make flash JTAG_HOST=<phone-ip>         # program and halt at Reset_Handler
   make debug JTAG_HOST=<phone-ip>         # interactive debugger: step, bp <addr>, regs, x <addr>, uart send r
   ```
5. **Restore factory OmniPy firmware**:
   ```bash
   make restore JTAG_HOST=<phone-ip>
   ```

## Adding Your Own Source Files

- Put new `.c` files in `src/` and add `SRC += src/my_file.c` to `config.src`.
- Add extra header directories with `INCL_DIR += my_inc` in `config.inc`.
