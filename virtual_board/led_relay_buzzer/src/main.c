/*
 * OmniPy STM32F429 Bare-Metal Starter (No RTOS):
 * Non-Blocking LED1..6 Chase + Relay + Buzzer + SW2 + Debug6 UART CLI
 *
 * Uses a 1 ms SysTick `millis()` superloop so LED chase, 300 ms Relay pulse,
 * Buzzer beep, SW2 polling, and UART commands all run without blocking.
 * Compare side-by-side with `../freertos_led_relay_buzzer/src/main.c`!
 *
 * Build & run: ./compile.sh && ./run.sh <emulator-ip>
 */

#include "board_bsp.h"

/* Live status in SRAM — inspect in `./run_debug.sh` with: x <g_app_status> 36 */
typedef struct {
    uint32_t magic;          /* 0x42415245 ("BARE") */
    uint32_t tick_ms;
    uint32_t led_cycles;
    uint32_t led_mask;       /* Bit 0 = LED1 .. Bit 5 = LED6 */
    uint32_t relay_state;    /* 1 = CLOSED, 0 = OPEN */
    uint32_t relay_toggles;
    uint32_t buzzer_beeps;
    uint32_t uptime_sec;
    uint32_t auto_blink;     /* 1 = auto chase, 0 = manual */
} AppStatus;

volatile AppStatus g_app_status = { 0x42415245U, 0, 0, 0, 0, 0, 0, 0, 1U };

/* Non-blocking soft-timer state */
static uint32_t s_led_period_ms   = 250U;
static bool     s_relay_pulsing   = false;
static uint32_t s_relay_pulse_end = 0U;
static bool     s_buzzer_active   = false;
static uint32_t s_buzzer_end      = 0U;

static void print_help(void)
{
    uart6_puts(
        "\r\nControls (Debug6 UART):\r\n"
        "  1..6: Toggle LED  | a: Auto chase | f: Speed (250/125/500 ms)\r\n"
        "  r: Toggle Relay   | p: 300ms Pulse| b: Beep Buzzer\r\n"
        "  t: Self-test      | s: Status     | ?: Help\r\n\r\n"
    );
}

static void print_status(void)
{
    g_app_status.tick_ms     = millis();
    g_app_status.led_mask    = led_get_mask();
    g_app_status.relay_state = relay_is_on() ? 1U : 0U;

    uart6_printf("[BARE] tick=%u ms  up=%u s  leds=0x%X  relay=%s (%u)  beeps=%u  sw2=%s\r\n",
                 g_app_status.tick_ms, g_app_status.uptime_sec, g_app_status.led_mask,
                 g_app_status.relay_state ? "CLOSED" : "OPEN", g_app_status.relay_toggles,
                 g_app_status.buzzer_beeps, switch_is_pressed() ? "PRESSED" : "RELEASED");
}

__attribute__((noinline))
void demo_relay_toggle(void)
{
    s_relay_pulsing = false;
    relay_toggle();
    g_app_status.relay_state = relay_is_on() ? 1U : 0U;
    g_app_status.relay_toggles++;
    uart6_printf("[Relay] PD7 -> %s (toggles=%u)\r\n",
                 g_app_status.relay_state ? "CLOSED" : "OPEN", g_app_status.relay_toggles);
}

__attribute__((noinline))
void demo_relay_pulse(uint32_t ms)
{
    relay_on();
    g_app_status.relay_state = 1U;
    g_app_status.relay_toggles++;
    s_relay_pulsing   = true;
    s_relay_pulse_end = millis() + ms;
    uart6_printf("[Relay] PD7 -> PULSE CLOSED (%u ms)\r\n", ms);
}

__attribute__((noinline))
void demo_buzzer_start(uint32_t ms)
{
    g_app_status.buzzer_beeps++;
    buzzer_on();
    s_buzzer_active = true;
    s_buzzer_end    = millis() + ms;
    uart6_printf("[Buzzer] PA6 -> BEEP %u ms (count=%u)\r\n", ms, g_app_status.buzzer_beeps);
}

__attribute__((noinline))
void demo_led_step(uint32_t step)
{
    static const uint8_t kChase[10] = { 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x10, 0x08, 0x04, 0x02 };
    uint32_t mask = kChase[step % 10U];

    led_set_mask(mask);
    g_app_status.led_cycles = step;
    g_app_status.led_mask   = mask;
    g_app_status.tick_ms    = millis();
    uart6_printf("[LED] step=%u mask=0x%X tick=%u ms\r\n", step, mask, g_app_status.tick_ms);
}

__attribute__((noinline))
void demo_self_test(void)
{
    uart6_puts("[TEST] LED + Relay + Buzzer self-test...\r\n");

    /* 1. Walk LED1..LED6 */
    led_all_off();
    for (int i = 1; i <= BOARD_LED_COUNT; ++i) {
        led_on(i);
        delay_ms(60U);
    }
    delay_ms(80U);
    led_all_off();

    /* 2. Pulse Relay (300 ms) with a short Buzzer chirp */
    relay_on();
    g_app_status.relay_state = 1U;
    g_app_status.relay_toggles++;
    uart6_puts("[Relay] PD7 -> PULSE CLOSED (300 ms)\r\n");

    g_app_status.buzzer_beeps++;
    uart6_printf("[Buzzer] PA6 -> BEEP 80 ms (count=%u)\r\n", g_app_status.buzzer_beeps);
    buzzer_beep(80U);
    delay_ms(220U);

    relay_off();
    g_app_status.relay_state = 0U;
    g_app_status.relay_toggles++;
    uart6_puts("[Relay] PD7 -> PULSE OPEN\r\n[TEST] Done!\r\n");
}

static void handle_uart_key(int ch)
{
    if (ch >= '1' && ch <= '6') {
        int led = ch - '0';
        g_app_status.auto_blink = 0U;
        led_toggle(led);
        g_app_status.led_mask = led_get_mask();
        uart6_printf("[CLI] LED%d -> %s\r\n", led, led_is_on(led) ? "ON" : "OFF");
        return;
    }

    switch (ch) {
    case 'a': case 'A':
        g_app_status.auto_blink ^= 1U;
        uart6_printf("[CLI] Auto blink -> %s\r\n", g_app_status.auto_blink ? "ON" : "OFF");
        break;
    case 'f': case 'F':
        s_led_period_ms = (s_led_period_ms == 250U) ? 125U :
                          (s_led_period_ms == 125U) ? 500U : 250U;
        uart6_printf("[CLI] LED period -> %u ms\r\n", s_led_period_ms);
        break;
    case 'r': case 'R': demo_relay_toggle();      break;
    case 'p': case 'P': demo_relay_pulse(300U);   break;
    case 'b': case 'B': demo_buzzer_start(120U);  break;
    case 't': case 'T': demo_self_test();         break;
    case 's': case 'S': print_status();           break;
    case '?': case 'h': case 'H': print_help();   break;
    default: break;
    }
}

int main(void)
{
    board_init();

    uart6_puts("\r\n=== OmniPy STM32F429 Bare-Metal Starter (No RTOS) ===\r\n");
    print_help();
    demo_self_test();

    uint32_t step = 0U;
    uint32_t last_led_ms = millis();
    uint32_t last_sec_ms = millis();
    uint32_t last_sw_ms  = millis();
    bool     prev_sw     = false;

    for (;;) {
        uint32_t now = millis();
        g_app_status.tick_ms = now;

        /* 1. Finish non-blocking Relay pulse & Buzzer beep when deadlines expire */
        if (s_relay_pulsing && (int32_t)(now - s_relay_pulse_end) >= 0) {
            s_relay_pulsing = false;
            relay_off();
            g_app_status.relay_state = 0U;
            g_app_status.relay_toggles++;
            uart6_puts("[Relay] PD7 -> PULSE OPEN\r\n");
        }
        if (s_buzzer_active && (int32_t)(now - s_buzzer_end) >= 0) {
            s_buzzer_active = false;
            buzzer_off();
        }

        /* 2. Process incoming Debug6 UART keys */
        while (uart6_available()) {
            handle_uart_key(uart6_getc());
        }

        /* 3. Poll User Switch SW2 (PA8) every 20 ms */
        if ((uint32_t)(now - last_sw_ms) >= 20U) {
            last_sw_ms = now;
            bool sw = switch_is_pressed();
            if (sw && !prev_sw) {
                uart6_puts("[SW2] Pressed -> Relay toggle + Buzzer chirp\r\n");
                demo_relay_toggle();
                demo_buzzer_start(60U);
            }
            prev_sw = sw;
        }

        /* 4. Step LED1..LED6 chase periodically */
        if (g_app_status.auto_blink && (uint32_t)(now - last_led_ms) >= s_led_period_ms) {
            last_led_ms = now;
            demo_led_step(step++);
        }

        /* 5. Track uptime seconds */
        if ((uint32_t)(now - last_sec_ms) >= 1000U) {
            last_sec_ms += 1000U;
            g_app_status.uptime_sec++;
        }
    }
}
