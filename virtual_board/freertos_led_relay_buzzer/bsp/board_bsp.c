#include "board_bsp.h"
#include <stdarg.h>

/* RCC registers */
#define RCC_AHB1ENR   (*(volatile uint32_t *)0x40023830U)
#define RCC_APB2ENR   (*(volatile uint32_t *)0x40023844U)

/* GPIOA (PA6 = Buzzer, PA8 = User Switch SW2) */
#define GPIOA_MODER   (*(volatile uint32_t *)0x40020000U)
#define GPIOA_PUPDR   (*(volatile uint32_t *)0x4002000CU)
#define GPIOA_IDR     (*(volatile uint32_t *)0x40020010U)
#define GPIOA_ODR     (*(volatile uint32_t *)0x40020014U)
#define GPIOA_BSRR    (*(volatile uint32_t *)0x40020018U)

/* GPIOD (PD7 = Relay, PD10..PD15 = LED6..LED1) */
#define GPIOD_MODER   (*(volatile uint32_t *)0x40020C00U)
#define GPIOD_ODR     (*(volatile uint32_t *)0x40020C14U)
#define GPIOD_BSRR    (*(volatile uint32_t *)0x40020C18U)

/* USART6 (Debug6 UART) */
#define USART6_SR     (*(volatile uint32_t *)0x40011400U)
#define USART6_DR     (*(volatile uint32_t *)0x40011404U)
#define USART6_BRR    (*(volatile uint32_t *)0x40011408U)
#define USART6_CR1    (*(volatile uint32_t *)0x4001140CU)

#define USART_SR_RXNE (1U << 5)
#define USART_SR_TXE  (1U << 7)
#define USART_CR1_RE  (1U << 2)
#define USART_CR1_TE  (1U << 3)
#define USART_CR1_UE  (1U << 13)

/* ============================================================================
 * Minimal freestanding C runtime helpers for FreeRTOS (-nostdlib builds)
 * ============================================================================ */

__attribute__((used))
void *memset(void *dst, int c, size_t n)
{
    uint8_t *p = (uint8_t *)dst;
    uint8_t val = (uint8_t)c;
    while (n--) {
        *p++ = val;
    }
    return dst;
}

__attribute__((used))
void *memcpy(void *dst, const void *src, size_t n)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    while (n--) {
        *d++ = *s++;
    }
    return dst;
}

__attribute__((used))
void *memmove(void *dst, const void *src, size_t n)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    if (d < s) {
        while (n--) {
            *d++ = *s++;
        }
    } else if (d > s) {
        d += n;
        s += n;
        while (n--) {
            *--d = *--s;
        }
    }
    return dst;
}

__attribute__((used))
size_t strlen(const char *s)
{
    size_t len = 0U;
    while (s && s[len] != '\0') {
        ++len;
    }
    return len;
}

/* ============================================================================
 * Board Initialization (GPIOA, GPIOD, USART6; FreeRTOS configures SysTick)
 * ============================================================================ */

static uint32_t led_pin_bit(int led_num)
{
    /* LED1=PD15, LED2=PD14, LED3=PD13, LED4=PD12, LED5=PD11, LED6=PD10 */
    return 1U << (16U - (uint32_t)led_num);
}

void board_init(void)
{
    /* Enable GPIOA (bit 0), GPIOD (bit 3), and USART6 (APB2 bit 5) clocks */
    RCC_AHB1ENR |= (1U << 0) | (1U << 3);
    RCC_APB2ENR |= (1U << 5);

    /* PA6 (Buzzer) -> Output, initially OFF */
    GPIOA_MODER = (GPIOA_MODER & ~(3U << (6 * 2))) | (1U << (6 * 2));
    GPIOA_BSRR  = (1U << (6 + 16));

    /* PA8 (User Switch SW2) -> Input with internal Pull-Up */
    GPIOA_MODER &= ~(3U << (8 * 2));
    GPIOA_PUPDR  = (GPIOA_PUPDR & ~(3U << (8 * 2))) | (1U << (8 * 2));

    /* PD7 (Relay) and PD10..PD15 (LED6..LED1) -> Outputs, initially OFF */
    uint32_t d_moder = GPIOD_MODER;
    d_moder = (d_moder & ~(3U << (7 * 2))) | (1U << (7 * 2));
    for (uint32_t pin = 10U; pin <= 15U; ++pin) {
        d_moder = (d_moder & ~(3U << (pin * 2))) | (1U << (pin * 2));
    }
    GPIOD_MODER = d_moder;
    GPIOD_BSRR  = ((1U << 7) | (0x3FU << 10)) << 16;

    /* USART6 @ 115200 baud (16 MHz HSI default) */
    USART6_BRR = 0x0000008BU;
    USART6_CR1 = USART_CR1_UE | USART_CR1_TE | USART_CR1_RE;
}

/* ============================================================================
 * LED1..LED6 (GPIOD PD15..PD10)
 * ============================================================================ */

void led_write(int led_num, bool on)
{
    if (led_num < 1 || led_num > BOARD_LED_COUNT) return;
    uint32_t bit = led_pin_bit(led_num);
    GPIOD_BSRR = on ? bit : (bit << 16);
}

void led_on(int led_num)  { led_write(led_num, true); }
void led_off(int led_num) { led_write(led_num, false); }

void led_toggle(int led_num)
{
    if (led_num < 1 || led_num > BOARD_LED_COUNT) return;
    led_write(led_num, !led_is_on(led_num));
}

bool led_is_on(int led_num)
{
    if (led_num < 1 || led_num > BOARD_LED_COUNT) return false;
    return (GPIOD_ODR & led_pin_bit(led_num)) != 0U;
}

void led_set_mask(uint32_t mask_bits_0_to_5)
{
    uint32_t set_bits   = 0U;
    uint32_t reset_bits = 0U;
    for (int i = 0; i < BOARD_LED_COUNT; ++i) {
        uint32_t bit = led_pin_bit(i + 1);
        if (mask_bits_0_to_5 & (1U << i)) {
            set_bits |= bit;
        } else {
            reset_bits |= bit;
        }
    }
    /* Atomic BSRR update: never clobbers Relay PD7 from another RTOS task */
    GPIOD_BSRR = set_bits | (reset_bits << 16);
}

uint32_t led_get_mask(void)
{
    uint32_t mask = 0U;
    for (int i = 0; i < BOARD_LED_COUNT; ++i) {
        if (led_is_on(i + 1)) mask |= (1U << i);
    }
    return mask;
}

void led_all_off(void)
{
    GPIOD_BSRR = (0x3FU << 10) << 16;
}

/* ============================================================================
 * Relay (GPIOD PD7) — atomic BSRR access safe across FreeRTOS tasks
 * ============================================================================ */

void relay_on(void)     { GPIOD_BSRR = (1U << 7); }
void relay_off(void)    { GPIOD_BSRR = (1U << (7 + 16)); }
bool relay_is_on(void)  { return (GPIOD_ODR & (1U << 7)) != 0U; }
void relay_toggle(void) { relay_is_on() ? relay_off() : relay_on(); }

/* ============================================================================
 * Buzzer (GPIOA PA6) — atomic BSRR access safe across FreeRTOS tasks
 * ============================================================================ */

void buzzer_on(void)     { GPIOA_BSRR = (1U << 6); }
void buzzer_off(void)    { GPIOA_BSRR = (1U << (6 + 16)); }
bool buzzer_is_on(void)  { return (GPIOA_ODR & (1U << 6)) != 0U; }
void buzzer_toggle(void) { buzzer_is_on() ? buzzer_off() : buzzer_on(); }

/* ============================================================================
 * User Switch SW2 (GPIOA PA8, active-low)
 * ============================================================================ */

bool switch_is_pressed(void)
{
    return (GPIOA_IDR & (1U << 8)) == 0U;
}

/* ============================================================================
 * Debug6 UART (USART6 @ 0x40011400)
 * ============================================================================ */

void uart6_putc(char c)
{
    while ((USART6_SR & USART_SR_TXE) == 0U) {
        /* wait */
    }
    USART6_DR = (uint32_t)(uint8_t)c;
}

void uart6_puts(const char *s)
{
    while (s && *s) {
        uart6_putc(*s++);
    }
}

void uart6_put_u32(uint32_t val)
{
    char buf[12];
    int n = 0;
    if (val == 0U) {
        uart6_putc('0');
        return;
    }
    while (val > 0U) {
        buf[n++] = (char)('0' + (val % 10U));
        val /= 10U;
    }
    while (n-- > 0) {
        uart6_putc(buf[n]);
    }
}

void uart6_put_i32(int32_t val)
{
    if (val < 0) {
        uart6_putc('-');
        uart6_put_u32((uint32_t)(-(val + 1)) + 1U);
    } else {
        uart6_put_u32((uint32_t)val);
    }
}

void uart6_put_hex(uint32_t val, int digits)
{
    static const char kHex[] = "0123456789ABCDEF";
    if (digits < 1) digits = 1;
    if (digits > 8) digits = 8;
    for (int i = digits - 1; i >= 0; --i) {
        uart6_putc(kHex[(val >> (i * 4)) & 0xFU]);
    }
}

void uart6_vprintf(const char *fmt, va_list ap)
{
    while (fmt && *fmt) {
        if (*fmt != '%') {
            uart6_putc(*fmt++);
            continue;
        }
        ++fmt;
        if (!*fmt) break;
        switch (*fmt) {
        case '%': uart6_putc('%'); break;
        case 'c': uart6_putc((char)va_arg(ap, int)); break;
        case 's': uart6_puts(va_arg(ap, const char *)); break;
        case 'u': uart6_put_u32(va_arg(ap, uint32_t)); break;
        case 'd': uart6_put_i32(va_arg(ap, int32_t)); break;
        case 'x':
        case 'X': uart6_put_hex(va_arg(ap, uint32_t), 8); break;
        default:  uart6_putc('%'); uart6_putc(*fmt); break;
        }
        ++fmt;
    }
}

void uart6_printf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    uart6_vprintf(fmt, ap);
    va_end(ap);
}

bool uart6_available(void)
{
    return (USART6_SR & USART_SR_RXNE) != 0U;
}

int uart6_getc(void)
{
    if (!uart6_available()) return -1;
    return (int)(USART6_DR & 0xFFU);
}
