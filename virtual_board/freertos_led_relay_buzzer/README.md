# OmniPy STM32F429 FreeRTOS Learning Starter (`freertos_led_relay_buzzer`)

A completely self-contained **FreeRTOS V10.3.1** (MicroOS / Real-Time Operating System) firmware project for the **OmniPy STM32F429ZIT6** board and emulator.

This directory includes the **entire FreeRTOS kernel source code**, Cortex-M4 startup & Board Support Package (BSP), linker script, `makefile`/`config.inc`/`config.src` build system, and standalone Remote JTAG programmer/debugger (`tools/stm32_remote_jtag.py`) so it can be delivered directly to students and end users for hands-on RTOS learning.

---

## Why FreeRTOS? (What This Example Teaches)

In a bare-metal superloop (`led_blink`), a blocking `delay_ms(300)` pauses the entire microcontroller. In this **FreeRTOS** project, the STM32F429 runs a **preemptive real-time scheduler** clocked at `1000 Hz` (1 ms SysTick), allowing multiple independent tasks to run concurrently:

- **LED1–LED6 keep blinking smoothly at exact `250 ms` intervals** (`vTaskDelayUntil`) even while the Relay is pulsing for `300 ms` and the Buzzer is beeping for `120 ms`!
- **Idle tasks consume 0% CPU** by blocking on FreeRTOS **Queues** (`xQueueReceive(..., portMAX_DELAY)`).
- **Shared Debug6 UART logging never garbles** thanks to a **FreeRTOS Mutex** (`xUartMutex`).
- **A 1-second Software Timer** (`xHeartbeatTimer`) tracks uptime and free heap automatically in the background.
- **Safety hooks** catch stack overflows (`configCHECK_FOR_STACK_OVERFLOW = 2`), heap exhaustion (`vApplicationMallocFailedHook`), and invalid API usage (`configASSERT`) with Debug6 UART diagnostics and debugger `bkpt #0` traps.

---

## System Architecture

```text
                      ┌──────────────────────────────────────────┐
                      │         FreeRTOS V10.3.1 Kernel          │
                      │   1 kHz SysTick • PendSV • SVCall • 32KB │
                      └──────────┬───────────┬──────────┬────────┘
                                 │           │          │
        ┌────────────────────────┤           │          ├──────────────────────┐
        ▼                        ▼           ▼          ▼                      ▼
┌───────────────┐      ┌─────────────────┐ ┌────────────────┐         ┌─────────────────┐
│ vLedBlinkTask │      │  vConsoleTask   │ │ xHeartbeatTimer│         │  vBuzzerTask    │
│  (Priority 2) │      │  (Priority 1)   │ │ (1 s SW Timer) │         │  (Priority 3)   │
│               │      │                 │ │                │         │                 │
│ vTaskDelay-   │      │ Polls USART6 RX │ │ Updates live   │         │ Blocks on       │
│ Until(250 ms) │      │ & SW2 (PA8)     │ │ uptime_sec &   │         │ xBuzzerQueue    │
│               │      │ every 20 ms     │ │ free_heap in   │         │                 │
└───────┬───────┘      └───┬─────────┬───┘ │ g_rtos_status  │         └────────┬────────┘
        │                  │         │     └────────────────┘                  │
        │         xRelayQueue     xBuzzerQueue                                 │
        │                  │         └──────────────────────────►(to Buzzer)   │
        │                  ▼                                                   │
        │         ┌─────────────────┐                                          │
        │         │   vRelayTask    │         All tasks share Debug6 UART      │
        │         │  (Priority 2)   │         safely via xUartMutex            │
        │         │                 │                                          │
        │         │ Toggle / 300 ms │                                          │
        │         │ non-blocking    │                                          │
        │         │ pulse on PD7    │                                          │
        │         └────────┬────────┘                                          │
        ▼                  ▼                                                   ▼
  GPIOD PD15..PD10      GPIOD PD7                                         GPIOA PA6
  (LED1..LED6 / L2..L7) (Relay K1)                                         (Buzzer)
```

---

## Folder & File Description

```text
freertos_led_relay_buzzer/
├── README.md                         This complete user & learner guide
├── compile.sh                        One-command firmware build script (./compile.sh [clean])
├── program.sh                        One-command build & JTAG flash script (./program.sh [ip])
├── run.sh                            Build, flash, run & stream live Debug6 UART (./run.sh [ip])
├── run_debug.sh                      Build, flash, halt at Reset & open debugger (./run_debug.sh [ip])
├── makefile                          Build, jtag_program, flash, debug, uart & restore targets
├── config.inc                        ARM GCC toolchain, include paths & Cortex-M4 flags
├── config.src                        BSP, FreeRTOS kernel & application C source file list
├── emulator.ini                      Default target IP (127.0.0.1) & Remote JTAG port (15554)
├── linker/
│   └── stm32f429_flash.ld            Memory map: 2 MB Flash @ 0x08000000, 256 KB SRAM @ 0x20000000
├── bsp/
│   ├── startup_stm32f429.c           Vector table (SVC, PendSV, SysTick -> FreeRTOS), .data/.bss init
│   ├── board_bsp.h                   Hardware API for LED1..6, Relay, Buzzer, SW2 & USART6
│   └── board_bsp.c                   Atomic BSRR GPIO drivers, USART6 driver, freestanding libc helpers
├── freertos/                         Bundled FreeRTOS V10.3.1 kernel source (MIT License)
│   ├── LICENSE                       MIT Open Source License
│   ├── include/                      FreeRTOS.h, task.h, queue.h, semphr.h, timers.h, event_groups.h ...
│   ├── tasks.c                       Scheduler, task creation, vTaskDelay / vTaskDelayUntil, watermarks
│   ├── queue.c                       Queues, binary/counting semaphores, and mutexes
│   ├── list.c                        Scheduler ready/delayed/event linked-list primitives
│   ├── timers.c                      Software timer daemon task & timer callbacks
│   ├── event_groups.c                Event flag groups (ready for learner experiments)
│   └── portable/
│       ├── GCC/ARM_CM3/
│       │   ├── port.c                Cortex-M3/M4 Thumb-2 SVC/PendSV/SysTick context switch
│       │   └── portmacro.h           BASEPRI critical sections, CLZ task selection, portYIELD()
│       └── MemMang/
│           └── heap_4.c              Coalescing dynamic allocator (32 KB RTOS heap)
├── src/
│   ├── FreeRTOSConfig.h              RTOS configuration (1 kHz tick, priorities, heap, hooks, asserts)
│   └── main.c                        Application tasks, queues, mutex, timer, CLI & SRAM watch struct
└── tools/
    └── stm32_remote_jtag.py          Standalone Python 3 JLayer v1 Remote JTAG flasher & debugger
```

---

## Hardware Pin Map & Memory Map

### STM32F429ZIT6 Peripherals

| Peripheral | STM32F429 Pin | Polarity | BSP Functions | Driven By |
|---|---|---|---|---|
| **LED1 – LED6** (`L2`–`L7`) | `PD15` – `PD10` | Active HIGH | `led_on()`, `led_off()`, `led_toggle()`, `led_set_mask()` | `vLedBlinkTask` / `vConsoleTask` |
| **Relay K1** | `PD7` | Active HIGH | `relay_on()`, `relay_off()`, `relay_toggle()`, `relay_is_on()` | `vRelayTask` (via `xRelayQueue`) |
| **Buzzer** | `PA6` | Active HIGH | `buzzer_on()`, `buzzer_off()` | `vBuzzerTask` (via `xBuzzerQueue`) |
| **User Switch SW2** | `PA8` | Active LOW (pull-up) | `switch_is_pressed()` | `vConsoleTask` (posts to Relay + Buzzer queues) |
| **Debug6 UART** | `USART6` (`0x40011400`) | 115200 8N1 | `uart6_putc()`, `uart6_puts()`, `uart6_printf()`, `uart6_getc()` | All tasks (serialized by `xUartMutex`) |

> **Thread Safety Note**: `board_bsp.c` uses the STM32 atomic Bit Set/Reset Register (`GPIOD_BSRR` / `GPIOA_BSRR`) so `vLedBlinkTask` updating `PD15..PD10` can never race with `vRelayTask` updating `PD7`.

### Memory Footprint

| Region | Address Range | Usage |
|---|---|---|
| **Internal Flash** | `0x08000000` – `0x081FFFFF` (2 MB) | Vector table + FreeRTOS kernel + application (~12.8 KB) |
| **Internal SRAM** | `0x20000000` – `0x2003FFFF` (256 KB) | `.data` + `.bss` + 32 KB FreeRTOS `heap_4` (~33.3 KB) + MSP stack (`0x20040000` downward) |

---

## FreeRTOS Tasks & Objects Summary

| Name | Type | Priority | Stack | Purpose |
|---|---|---|---|---|
| `vBuzzerTask` | Task | `3` (Highest user task) | `256` words (`1 KB`) | Blocks on `xBuzzerQueue`; turns `PA6` ON, sleeps via `vTaskDelay()`, turns `PA6` OFF |
| `vLedBlinkTask` | Task | `2` | `256` words (`1 KB`) | Periodic LED1–LED6 bounce chase using `vTaskDelayUntil()` (`250 ms` default) |
| `vRelayTask` | Task | `2` | `256` words (`1 KB`) | Blocks on `xRelayQueue`; handles `ON`, `OFF`, `TOGGLE`, and `300 ms PULSE` |
| `vConsoleTask` | Task | `1` | `384` words (`1.5 KB`) | Runs startup self-test, processes Debug6 UART commands, and polls `SW2` every `20 ms` |
| `Tmr Svc` | Kernel Daemon | `5` (`configMAX_PRIORITIES - 1`) | `256` words (`1 KB`) | Executes `xHeartbeatTimer` every `1000 ms` to update `uptime_sec` and `free_heap` |
| `IDLE` | Kernel Idle | `0` | `128` words (`512 B`) | Runs whenever all application tasks are blocked/sleeping |

---

## Quick Start

### Option A: Program & Run on the Android Phone Emulator (**Omnipy RT**)

1. Open **Omnipy RT** on your Android phone and tap **LAUNCH EMU MODE**.
2. On the **Board** tab, flip the **BOARD SWITCH** from **Pos 1 (`OMNIPY WIFI`)** to **Pos 2 (`REMOTE JTAG`)**.
   > **Important**: Remote JTAG programming (Port `15554`) is **only enabled in Pos 2 (`REMOTE JTAG`)**. In Pos 1 (`OMNIPY WIFI`), JTAG ports are closed and OmniPy Z-Layer Wi-Fi (`:15555`) is active.
3. Note your phone's Wi-Fi IP (shown in the **WiFi** tab, e.g., `192.168.0.213`).
4. Build and program over Wi-Fi:
   ```bash
   cd freertos_led_relay_buzzer
   make
   make jtag_program JTAG_HOST=192.168.0.213
   ```
   You will immediately see the LED self-test walk `L2–L7`, Relay `K1` pulse `CLOSED -> OPEN`, Buzzer chirp, and then **LED1–LED6 chasing continuously under FreeRTOS**!
5. Watch live Debug6 UART logs or interact with FreeRTOS:
   ```bash
   make uart JTAG_HOST=192.168.0.213
   make debug JTAG_HOST=192.168.0.213
   ```
6. To return to standard OmniPy Wi-Fi mode, tap **OMNIPY WIFI** on the phone's **BOARD SWITCH** (or run `make restore JTAG_HOST=192.168.0.213`).

### Option B: Program & Run on the PC QEMU Emulator

1. Start the PC emulator (`./run_emu.sh` from `omnipy_stm32_wifi_gen3/`).
2. `emulator.ini` already defaults to `IP=127.0.0.1` and `Port=15554`, so simply run:
   ```bash
   make jtag_program
   make uart
   ```

### Option C: Program Physical STM32F429 Hardware (ST-LINK/V2.1)

Because this project uses standard STM32F429 registers and the Cortex-M4 soft-float FreeRTOS port, the exact same `bin/user_app.bin` runs directly on physical hardware:
```bash
make
st-flash write bin/user_app.bin 0x08000000
st-flash reset
```
*(Or via OpenOCD: `openocd -f interface/stlink.cfg -f target/stm32f4x.cfg -c "program bin/user_app.elf verify reset exit"`.)*

---

## Helper Scripts & Makefile Targets Reference

### Quick Helper Scripts (Pass Optional Target IP)

| Script | Action | Example |
|---|---|---|
| `./compile.sh` | Build `bin/user_app.{elf,bin,hex,lss,sym}` (`./compile.sh clean` for full rebuild) | `./compile.sh` |
| `./program.sh [ip]` | Build, erase, flash via Port `15554`, verify CRC32 & start FreeRTOS | `./program.sh 192.168.0.213` |
| `./run.sh [ip]` | Program, run FreeRTOS & stream live Debug6 UART output (`--no-uart` to skip stream) | `./run.sh 192.168.0.213` |
| `./run_debug.sh [ip]` | Program, halt at `Reset_Handler` & open interactive JTAG debugger | `./run_debug.sh 192.168.0.213` |

### Makefile Targets

| Command | Action |
|---|---|
| `make` | Compile all BSP, FreeRTOS, and user files into `bin/user_app.{elf,bin,hex,lss,sym}` and display key breakpoint addresses |
| `make jtag_program` | Build, erase Flash, program `bin/user_app.bin` to `0x08000000` over Port `15554`, verify CRC32, and **run immediately** |
| `make run` | Alias for `make jtag_program` |
| `make flash` | Build, program via Port `15554`, verify CRC32, and **halt at `Reset_Handler`** for single-stepping |
| `make jtag_halt` | Alias for `make flash` |
| `make debug` | Launch interactive Remote JTAG debugger (`step`, `bp`, `regs`, `x`, `run`, `halt`, `uart send`) |
| `make uart` | Stream live Debug6 UART (`USART6`) output (`Ctrl+C` to exit) |
| `make restore` | Restore factory OmniPy firmware on the emulator |
| `make clean` | Delete `bin/` build directory |

**Overrides**:
- Target IP / Port: `make jtag_program JTAG_HOST=192.168.0.213 JTAG_PORT=15554`
- Toolchain path: `make TOOLCHAIN=/path/to/bin/arm-none-eabi`
- Optimization level: `make clean && make OPT_LEVEL=-O0` (for unoptimized instruction-by-instruction stepping)

---

## Interactive Debug6 UART Commands

Send single-key commands via `make debug` (`uart send <key>`) or `python3 tools/stm32_remote_jtag.py --host <ip> uart --send <key>`:

| Key | Action | FreeRTOS Mechanism Exercised |
|---|---|---|
| `1`–`6` | Toggle LED1–LED6 individually (pauses auto-blink) | Atomic `GPIOD_BSRR` |
| `a` | Toggle automatic FreeRTOS LED blink/chase ON/OFF | Shared flag read by `vLedBlinkTask` |
| `f` | Cycle LED blink speed: `250 ms` → `125 ms` → `500 ms` | Dynamic period in `vTaskDelayUntil()` |
| `r` | Toggle Relay (`PD7`) | `xQueueSend(xRelayQueue, RELAY_CMD_TOGGLE)` |
| `p` | Pulse Relay (`PD7`) ON for `300 ms` then OFF | Non-blocking `vTaskDelay(300)` inside `vRelayTask` |
| `b` | Beep Buzzer (`PA6`) for `120 ms` | `xQueueSend(xBuzzerQueue, {120})` |
| `t` | Re-run full LED + Relay + Buzzer multi-task self-test | Concurrent task dispatch |
| `s` | Print tick count, uptime, free heap, and per-task stack watermarks | `xTaskGetTickCount()`, `xPortGetFreeHeapSize()`, `uxTaskGetStackHighWaterMark()` |
| `?` / `h` | Print command help menu | `xUartMutex`-protected logging |

### Sample Live Debug6 UART Output

```text
========================================================
  OmniPy STM32F429 FreeRTOS V10.3.1 Learning Starter
  Tasks: vLedBlinkTask | vRelayTask | vBuzzerTask | CLI
========================================================

[TEST] Starting FreeRTOS LED + Relay + Buzzer self-test...
[Relay Task] PD7 -> PULSE CLOSED (300 ms)
[Buzzer Task] PA6 -> BEEP 80 ms (count=1)
[Relay Task] PD7 -> PULSE OPEN
[TEST] Self-test complete! FreeRTOS LED blink task resumed.
[LED Task] step=0 mask=0x00000001 tick=1000 ms
[LED Task] step=1 mask=0x00000002 tick=1250 ms
[Relay Task] PD7 -> CLOSED (toggles=3)
[LED Task] step=2 mask=0x00000004 tick=1500 ms
[Buzzer Task] PA6 -> BEEP 120 ms (count=2)
[RTOS] tick=2415 ms  up=2 s  heap=25360 B  leds=0x00000020  relay=CLOSED (3)  beeps=2  sw2=RELEASED
[STACK FREE WORDS] LED=212  Relay=218  Buzzer=214  Console=322
```

---

## Interactive JTAG Debugging Walkthrough (`make debug`)

When you run `make`, the build prints the exact addresses of all key FreeRTOS symbols:

```text
=== Key FreeRTOS Breakpoint & Watch Symbols ===
  Reset_Handler          0x08000048
  SVC_Handler            0x08001d10
  PendSV_Handler         0x08001db0
  SysTick_Handler        0x08001df4
  vLedBlinkTask          0x080022d8
  vRelayTask             0x0800237c
  vBuzzerTask            0x08002460
  vConsoleTask           0x08002574
  main                   0x080028ec
  g_rtos_status          0x2000000c
```

Try these commands inside `make debug JTAG_HOST=<ip>`:

1. **Inspect Cortex-M4 dual stack pointers (`MSP` vs `PSP`)**:
   ```text
   jtag> halt
   jtag> regs
   ```
   Notice `CTL = 0x00000002` (Thread mode using **PSP** — active FreeRTOS task stack in SRAM!) while `MSP` (`0x2003FFE0`) stays reserved for ISR handlers (`SVC`, `PendSV`, `SysTick`).
2. **Watch live RTOS telemetry directly in SRAM (`g_rtos_status`)**:
   ```text
   jtag> x 0x2000000c 36
   ```
   The 9 little-endian 32-bit words are: `magic ("RTOS" = 0x52544F53)`, `tick_count`, `led_cycles`, `led_mask`, `relay_state`, `relay_toggles`, `buzzer_beeps`, `uptime_sec`, `free_heap`.
3. **Break on a FreeRTOS context switch or task wakeup**:
   ```text
   jtag> bp 0x08001db0        # PendSV_Handler (context switcher)
   jtag> run
   jtag> step 5               # step through stmdb/vTaskSwitchContext/ldmia
   jtag> bp clear 0x08001db0
   jtag> run
   ```
4. **Trigger a FreeRTOS Queue wakeup from the debugger**:
   ```text
   jtag> uart send r          # wakes vRelayTask via xRelayQueue
   jtag> uart send b          # wakes vBuzzerTask via xBuzzerQueue
   jtag> uart send s          # prints live heap & stack watermarks
   ```

---

## Hands-On Exercises for Students & Learners

1. **Change LED Pattern & Speed**: Modify `kChase` or `g_led_period_ms` in `src/main.c`, run `make jtag_program`, and observe the new pattern live.
2. **Add a 5th Task**: Create `src/alarm_task.c` (and add `SRC += src/alarm_task.c` to `config.src`) that waits on a binary semaphore (`xSemaphoreCreateBinary()`) and flashes all 6 LEDs 3 times + chirps the buzzer whenever triggered.
3. **Experiment with Priorities**: Lower `vBuzzerTask` priority below `vLedBlinkTask` or raise `vConsoleTask` priority and inspect scheduling order via `tick=... ms` timestamps on Debug6 UART.
4. **Trigger Stack Overflow Protection**: Temporarily reduce `vConsoleTask`'s stack depth from `384` to `48` words, flash, and observe `vApplicationStackOverflowHook()` catching the overflow on Debug6 UART!
5. **Use Event Groups**: `freertos/event_groups.c` is already compiled in `config.src` — try coordinating `vLedBlinkTask` and `vRelayTask` with `xEventGroupCreate()`, `xEventGroupSetBits()`, and `xEventGroupWaitBits()`.

---

## Troubleshooting

- **`Connection refused` on port `15554`**: On the Android **Omnipy RT** app, verify the **BOARD SWITCH** is flipped to **Pos 2 (`REMOTE JTAG`)**. Port `15554` is intentionally closed in Pos 1 (`OMNIPY WIFI`).
- **`arm-none-eabi-gcc: No such file or directory`**: Install `gcc-arm-none-eabi` (e.g., `sudo apt install gcc-arm-none-eabi`) or pass `make TOOLCHAIN=/path/to/arm-none-eabi`.
- **Adding new `.c` or `.h` files**: Register new `.c` files with `SRC += src/my_file.c` in `config.src` and extra include directories with `INCL_DIR += my_inc` in `config.inc`.
