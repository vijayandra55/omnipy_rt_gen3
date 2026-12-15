/*
 * OmniPy STM32F429 Beginner Starter: Simple LED Blink + Relay/Buzzer/SW2
 *
 * Build & run on the Android Omnipy RT Emulator (Pos 2: REMOTE JTAG):
 *   make
 *   make jtag_program JTAG_HOST=<phone-ip>
 *   make uart         JTAG_HOST=<phone-ip>
 */

#include "board_bsp.h"

/* Counter in SRAM — inspect anytime in `make debug` with: x <g_blink_count> 4 */
volatile uint32_t g_blink_count = 0U;

/* Blink LED1..LED6 one by one (breakpoint-friendly helper) */
__attribute__((noinline))
void demo_blink_once(void)
{
    for (int i = 1; i <= BOARD_LED_COUNT; ++i) {
        led_on(i);
        uart6_printf("[LED] LED%d ON (cycle=%u)\r\n", i, g_blink_count);
        delay_ms(200U);
        led_off(i);
    }
    g_blink_count++;
}

int main(void)
{
    board_init();

    uart6_puts("\r\n=== OmniPy STM32F429 Simple LED Blink ===\r\n");
    uart6_puts("Press SW2 (PA8) or send 'r'/'b' over Debug6 UART.\r\n\r\n");

    /* Quick startup check: click Relay once and chirp Buzzer */
    relay_on();
    buzzer_beep(80U);
    delay_ms(120U);
    relay_off();

    bool prev_sw = false;

    for (;;) {
        /* 1. Blink LED1..LED6 in sequence */
        demo_blink_once();

        /* 2. Check User Switch SW2 (PA8) -> toggle Relay + short beep */
        bool sw = switch_is_pressed();
        if (sw && !prev_sw) {
            relay_toggle();
            buzzer_beep(60U);
            uart6_printf("[SW2] Relay -> %s\r\n", relay_is_on() ? "CLOSED" : "OPEN");
        }
        prev_sw = sw;

        /* 3. Optional single-key UART6 controls: 'r' Relay, 'b' Buzzer */
        while (uart6_available()) {
            int ch = uart6_getc();
            if (ch == 'r' || ch == 'R') {
                relay_toggle();
                uart6_printf("[RELAY] PD7 -> %s\r\n", relay_is_on() ? "CLOSED" : "OPEN");
            } else if (ch == 'b' || ch == 'B') {
                uart6_puts("[BUZZER] PA6 -> BEEP 100 ms\r\n");
                buzzer_beep(100U);
            }
        }
    }
}
