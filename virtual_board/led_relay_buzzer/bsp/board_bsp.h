#ifndef BOARD_BSP_H
#define BOARD_BSP_H

#include <stdint.h>
#include <stdbool.h>

/*
 * OmniPy STM32F429ZIT6 Board Pin Map:
 *   LED1..LED6  : GPIOD PD15, PD14, PD13, PD12, PD11, PD10 (active HIGH)
 *   RELAY       : GPIOD PD7  (active HIGH: 1 = closed/energized, 0 = open)
 *   BUZZER      : GPIOA PA6  (active HIGH: 1 = ON, 0 = OFF)
 *   USER_SW2    : GPIOA PA8  (active LOW with internal pull-up)
 *   DEBUG6 UART : USART6 @ 0x40011400 (115200 8N1)
 */

#define BOARD_LED_COUNT 6

/* Initialize GPIOA/GPIOD, SysTick (1 ms), and Debug6 UART (USART6) */
void board_init(void);

/* LEDs 1..6 (GPIOD PD15..PD10) */
void     led_write(int led_num, bool on);
void     led_on(int led_num);
void     led_off(int led_num);
void     led_toggle(int led_num);
bool     led_is_on(int led_num);
void     led_set_mask(uint32_t mask_bits_0_to_5);
uint32_t led_get_mask(void);
void     led_all_off(void);

/* Relay (GPIOD PD7) */
void relay_on(void);
void relay_off(void);
void relay_toggle(void);
bool relay_is_on(void);

/* Buzzer (GPIOA PA6) */
void buzzer_on(void);
void buzzer_off(void);
void buzzer_toggle(void);
bool buzzer_is_on(void);
void buzzer_beep(uint32_t duration_ms);

/* User Switch SW2 (GPIOA PA8, active-low) */
bool switch_is_pressed(void);

/* SysTick 1 ms timer helpers */
uint32_t millis(void);
void     delay_ms(uint32_t ms);

/* Debug6 UART (USART6 @ 0x40011400) */
void uart6_putc(char c);
void uart6_puts(const char *s);
void uart6_put_u32(uint32_t val);
void uart6_put_i32(int32_t val);
void uart6_put_hex(uint32_t val, int digits);
void uart6_printf(const char *fmt, ...);
bool uart6_available(void);
int  uart6_getc(void); /* Returns byte 0..255 or -1 if no RX data */

#endif /* BOARD_BSP_H */
