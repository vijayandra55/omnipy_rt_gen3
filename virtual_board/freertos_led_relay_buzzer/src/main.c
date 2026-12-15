/*
 * OmniPy STM32F429 FreeRTOS V10.3.1 Learning Starter:
 *   4 Tasks (LED, Relay, Buzzer, Console) + 2 Queues + 1 Mutex + 1s SW Timer
 *
 * Compare side-by-side with `../led_relay_buzzer/src/main.c` (bare-metal):
 *   - vLedBlinkTask (Pri 2): Drift-free periodic chase via vTaskDelayUntil()
 *   - vRelayTask    (Pri 2): Blocks on xRelayQueue (toggle or 300 ms pulse)
 *   - vBuzzerTask   (Pri 3): Blocks on xBuzzerQueue (non-blocking vTaskDelay)
 *   - vConsoleTask  (Pri 1): Debug6 UART CLI + User Switch SW2 polling
 *   - xUartMutex           : Serializes Debug6 UART logs across tasks
 *   - xHeartbeatTimer      : 1-second software timer updating uptime & heap
 *
 * Build & run: ./compile.sh && ./run.sh <emulator-ip>
 */

#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "semphr.h"
#include "timers.h"
#include "board_bsp.h"

/* Live RTOS status in SRAM — inspect in `./run_debug.sh` with: x <g_rtos_status> 36 */
typedef struct {
    uint32_t magic;          /* 0x52544F53 ("RTOS") */
    uint32_t tick_count;
    uint32_t led_cycles;
    uint32_t led_mask;       /* Bit 0 = LED1 .. Bit 5 = LED6 */
    uint32_t relay_state;    /* 1 = CLOSED, 0 = OPEN */
    uint32_t relay_toggles;
    uint32_t buzzer_beeps;
    uint32_t uptime_sec;
    uint32_t free_heap;
} RtosStatus;

volatile RtosStatus g_rtos_status = { 0x52544F53U, 0, 0, 0, 0, 0, 0, 0, 0 };

static volatile uint32_t g_led_auto_blink = 1U;
static volatile uint32_t g_led_period_ms  = 250U;

typedef enum { RELAY_OFF = 0, RELAY_ON, RELAY_TOGGLE, RELAY_PULSE_300MS } RelayCmd_t;
typedef struct { uint32_t duration_ms; } BuzzerReq_t;

/* FreeRTOS handles */
static QueueHandle_t     xRelayQueue     = NULL;
static QueueHandle_t     xBuzzerQueue    = NULL;
static SemaphoreHandle_t xUartMutex      = NULL;
static TimerHandle_t     xHeartbeatTimer = NULL;
static TaskHandle_t      xLedTaskHandle, xRelayTaskHandle, xBuzzerTaskHandle, xConsoleTaskHandle;

/* --- Thread-safe Debug6 UART logging (protected by xUartMutex) --- */

static void rtos_log_printf(const char *fmt, ...)
{
    bool lock = (xUartMutex != NULL && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING);
    if (lock) (void)xSemaphoreTake(xUartMutex, portMAX_DELAY);

    va_list ap;
    va_start(ap, fmt);
    uart6_vprintf(fmt, ap);
    va_end(ap);

    if (lock) (void)xSemaphoreGive(xUartMutex);
}

/* --- FreeRTOS Safety Hooks (Assert, Stack Overflow, Out-of-Heap) --- */

void app_assert_failed(const char *file, int line)
{
    taskDISABLE_INTERRUPTS();
    uart6_printf("\r\n[FREERTOS ASSERT] %s:%d\r\n", file, line);
    for (;;) { __asm volatile("bkpt #0"); }
}

void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName)
{
    (void)xTask;
    taskDISABLE_INTERRUPTS();
    uart6_printf("\r\n[FREERTOS ERROR] Stack overflow in: %s\r\n", pcTaskName ? pcTaskName : "?");
    for (;;) { __asm volatile("bkpt #0"); }
}

void vApplicationMallocFailedHook(void)
{
    taskDISABLE_INTERRUPTS();
    uart6_puts("\r\n[FREERTOS ERROR] Out of heap (increase configTOTAL_HEAP_SIZE)\r\n");
    for (;;) { __asm volatile("bkpt #0"); }
}

/* --- 1-Second Software Timer Callback --- */

static void vHeartbeatTimerCallback(TimerHandle_t xTimer)
{
    (void)xTimer;
    g_rtos_status.uptime_sec++;
    g_rtos_status.tick_count = (uint32_t)xTaskGetTickCount();
    g_rtos_status.free_heap  = (uint32_t)xPortGetFreeHeapSize();
}

/* --- Console Helpers --- */

static void print_help(void)
{
    rtos_log_printf(
        "\r\nControls (Debug6 UART):\r\n"
        "  1..6: Toggle LED  | a: Auto chase | f: Speed (250/125/500 ms)\r\n"
        "  r: Toggle Relay   | p: 300ms Pulse| b: Beep Buzzer\r\n"
        "  t: Self-test      | s: Status/Stack | ?: Help\r\n\r\n"
    );
}

static void print_status(void)
{
    g_rtos_status.tick_count  = (uint32_t)xTaskGetTickCount();
    g_rtos_status.led_mask    = led_get_mask();
    g_rtos_status.relay_state = relay_is_on() ? 1U : 0U;
    g_rtos_status.free_heap   = (uint32_t)xPortGetFreeHeapSize();

    rtos_log_printf("[RTOS] tick=%u ms  up=%u s  heap=%u B  leds=0x%X  relay=%s (%u)  beeps=%u  sw2=%s\r\n",
                    g_rtos_status.tick_count, g_rtos_status.uptime_sec, g_rtos_status.free_heap,
                    g_rtos_status.led_mask, g_rtos_status.relay_state ? "CLOSED" : "OPEN",
                    g_rtos_status.relay_toggles, g_rtos_status.buzzer_beeps,
                    switch_is_pressed() ? "PRESSED" : "RELEASED");

    rtos_log_printf("[STACK FREE WORDS] LED=%u  Relay=%u  Buzzer=%u  Console=%u\r\n",
                    (uint32_t)uxTaskGetStackHighWaterMark(xLedTaskHandle),
                    (uint32_t)uxTaskGetStackHighWaterMark(xRelayTaskHandle),
                    (uint32_t)uxTaskGetStackHighWaterMark(xBuzzerTaskHandle),
                    (uint32_t)uxTaskGetStackHighWaterMark(xConsoleTaskHandle));
}

static void trigger_self_test(void)
{
    rtos_log_printf("[TEST] FreeRTOS LED + Relay + Buzzer self-test...\r\n");

    uint32_t prev_auto = g_led_auto_blink;
    g_led_auto_blink = 0U;

    led_all_off();
    for (int i = 1; i <= BOARD_LED_COUNT; ++i) {
        led_on(i);
        vTaskDelay(pdMS_TO_TICKS(60U));
    }
    vTaskDelay(pdMS_TO_TICKS(80U));
    led_all_off();

    /* Trigger Relay pulse and Buzzer chirp concurrently via their queues */
    RelayCmd_t  rcmd = RELAY_PULSE_300MS;
    BuzzerReq_t breq = { 80U };
    (void)xQueueSend(xRelayQueue, &rcmd, pdMS_TO_TICKS(50U));
    (void)xQueueSend(xBuzzerQueue, &breq, pdMS_TO_TICKS(50U));

    vTaskDelay(pdMS_TO_TICKS(350U));
    g_led_auto_blink = prev_auto;
    rtos_log_printf("[TEST] Done! LED task resumed.\r\n");
}

/* --- TASK 1: Periodic LED1..LED6 Chase (Priority 2) --- */

__attribute__((noinline))
void vLedBlinkTask(void *pvParameters)
{
    (void)pvParameters;
    static const uint8_t kChase[10] = { 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x10, 0x08, 0x04, 0x02 };

    uint32_t step = 0U;
    TickType_t last_wake = xTaskGetTickCount();

    for (;;) {
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(g_led_period_ms));
        if (!g_led_auto_blink) continue;

        uint32_t mask = kChase[step % 10U];
        led_set_mask(mask);
        g_rtos_status.led_cycles = step;
        g_rtos_status.led_mask   = mask;
        g_rtos_status.tick_count = (uint32_t)xTaskGetTickCount();
        rtos_log_printf("[LED Task] step=%u mask=0x%X tick=%u ms\r\n", step, mask, g_rtos_status.tick_count);
        step++;
    }
}

/* --- TASK 2: Queue-Driven Relay Control (Priority 2) --- */

__attribute__((noinline))
void vRelayTask(void *pvParameters)
{
    (void)pvParameters;
    RelayCmd_t cmd;

    for (;;) {
        if (xQueueReceive(xRelayQueue, &cmd, portMAX_DELAY) != pdPASS) continue;

        if (cmd == RELAY_PULSE_300MS) {
            relay_on();
            g_rtos_status.relay_state = 1U;
            g_rtos_status.relay_toggles++;
            rtos_log_printf("[Relay Task] PD7 -> PULSE CLOSED (300 ms)\r\n");
            vTaskDelay(pdMS_TO_TICKS(300U));
            relay_off();
            g_rtos_status.relay_state = 0U;
            g_rtos_status.relay_toggles++;
            rtos_log_printf("[Relay Task] PD7 -> PULSE OPEN\r\n");
        } else {
            if (cmd == RELAY_ON)       relay_on();
            else if (cmd == RELAY_OFF) relay_off();
            else                       relay_toggle();

            g_rtos_status.relay_state = relay_is_on() ? 1U : 0U;
            g_rtos_status.relay_toggles++;
            rtos_log_printf("[Relay Task] PD7 -> %s (toggles=%u)\r\n",
                            g_rtos_status.relay_state ? "CLOSED" : "OPEN",
                            g_rtos_status.relay_toggles);
        }
    }
}

/* --- TASK 3: Queue-Driven Buzzer Beep (Priority 3) --- */

__attribute__((noinline))
void vBuzzerTask(void *pvParameters)
{
    (void)pvParameters;
    BuzzerReq_t req;

    for (;;) {
        if (xQueueReceive(xBuzzerQueue, &req, portMAX_DELAY) != pdPASS) continue;

        uint32_t ms = (req.duration_ms < 10U) ? 10U : (req.duration_ms > 2000U ? 2000U : req.duration_ms);
        g_rtos_status.buzzer_beeps++;
        rtos_log_printf("[Buzzer Task] PA6 -> BEEP %u ms (count=%u)\r\n", ms, g_rtos_status.buzzer_beeps);

        buzzer_on();
        vTaskDelay(pdMS_TO_TICKS(ms));
        buzzer_off();
    }
}

/* --- TASK 4: Debug6 UART CLI & User Switch SW2 (Priority 1) --- */

static void handle_uart_key(int ch)
{
    if (ch >= '1' && ch <= '6') {
        int led = ch - '0';
        g_led_auto_blink = 0U;
        led_toggle(led);
        g_rtos_status.led_mask = led_get_mask();
        rtos_log_printf("[CLI] LED%d -> %s\r\n", led, led_is_on(led) ? "ON" : "OFF");
        return;
    }

    RelayCmd_t  rcmd;
    BuzzerReq_t breq = { 120U };

    switch (ch) {
    case 'a': case 'A':
        g_led_auto_blink ^= 1U;
        rtos_log_printf("[CLI] Auto blink -> %s\r\n", g_led_auto_blink ? "ON" : "OFF");
        break;
    case 'f': case 'F':
        g_led_period_ms = (g_led_period_ms == 250U) ? 125U :
                          (g_led_period_ms == 125U) ? 500U : 250U;
        rtos_log_printf("[CLI] LED period -> %u ms\r\n", g_led_period_ms);
        break;
    case 'r': case 'R': rcmd = RELAY_TOGGLE;      (void)xQueueSend(xRelayQueue, &rcmd, 0U); break;
    case 'p': case 'P': rcmd = RELAY_PULSE_300MS; (void)xQueueSend(xRelayQueue, &rcmd, 0U); break;
    case 'b': case 'B':                           (void)xQueueSend(xBuzzerQueue, &breq, 0U); break;
    case 't': case 'T': trigger_self_test();      break;
    case 's': case 'S': print_status();           break;
    case '?': case 'h': case 'H': print_help();   break;
    default: break;
    }
}

__attribute__((noinline))
void vConsoleTask(void *pvParameters)
{
    (void)pvParameters;

    rtos_log_printf("\r\n=== OmniPy STM32F429 FreeRTOS V10.3.1 Learning Starter ===\r\n");
    print_help();
    trigger_self_test();

    bool prev_sw = false;

    for (;;) {
        while (uart6_available()) {
            handle_uart_key(uart6_getc());
        }

        bool sw = switch_is_pressed();
        if (sw && !prev_sw) {
            rtos_log_printf("[SW2] Pressed -> Relay toggle + Buzzer chirp\r\n");
            RelayCmd_t  rcmd = RELAY_TOGGLE;
            BuzzerReq_t breq = { 60U };
            (void)xQueueSend(xRelayQueue, &rcmd, 0U);
            (void)xQueueSend(xBuzzerQueue, &breq, 0U);
        }
        prev_sw = sw;

        vTaskDelay(pdMS_TO_TICKS(20U));
    }
}

/* --- main(): Init hardware, create FreeRTOS objects, start scheduler --- */

int main(void)
{
    board_init();

    xUartMutex   = xSemaphoreCreateMutex();
    xRelayQueue  = xQueueCreate(8U, sizeof(RelayCmd_t));
    xBuzzerQueue = xQueueCreate(8U, sizeof(BuzzerReq_t));
    configASSERT(xUartMutex && xRelayQueue && xBuzzerQueue);

    /* 1-second auto-reload software timer */
    xHeartbeatTimer = xTimerCreate("Heartbeat", pdMS_TO_TICKS(1000U), pdTRUE, NULL, vHeartbeatTimerCallback);
    configASSERT(xHeartbeatTimer != NULL);
    (void)xTimerStart(xHeartbeatTimer, 0U);

    BaseType_t ok = pdPASS;
    ok &= xTaskCreate(vLedBlinkTask, "LedBlink", 256U, NULL, 2U, &xLedTaskHandle);
    ok &= xTaskCreate(vRelayTask,    "Relay",    256U, NULL, 2U, &xRelayTaskHandle);
    ok &= xTaskCreate(vBuzzerTask,   "Buzzer",   256U, NULL, 3U, &xBuzzerTaskHandle);
    ok &= xTaskCreate(vConsoleTask,  "Console",  384U, NULL, 1U, &xConsoleTaskHandle);
    configASSERT(ok == pdPASS);

    g_rtos_status.free_heap = (uint32_t)xPortGetFreeHeapSize();

    vTaskStartScheduler();
    for (;;) { __asm volatile("bkpt #0"); }
}
