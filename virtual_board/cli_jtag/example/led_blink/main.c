/*
 * Minimal Bare-Metal LED Blink for OmniPy STM32F429 (No HAL / No Libraries)
 *
 * Directly controls hardware registers to alternate LED1 (PD15) and LED2 (PD14):
 *   - RCC_AHB1ENR : Enable GPIOD clock
 *   - GPIOD_MODER : Configure PD15 and PD14 as outputs
 *   - GPIOD_ODR   : Toggle LED pins on/off
 *   - SRAM vars   : Inspect `g_heartbeat_counter` & `g_app_banner` via `cli_jtag --read`
 */

#include <stdint.h>

#define RCC_AHB1ENR   (*(volatile uint32_t *)0x40023830U)
#define GPIOD_MODER   (*(volatile uint32_t *)0x40020C00U)
#define GPIOD_ODR     (*(volatile uint32_t *)0x40020C14U)

#define RCC_GPIOD_EN  (1U << 3)
#define LED1_PIN      (1U << 15)  /* PD15 (Red LED / L2)  */
#define LED2_PIN      (1U << 14)  /* PD14 (Blue LED / L3) */

/* Observable in SRAM at 0x20000000 via `cli_jtag --read 0x20000000 64` */
volatile uint32_t g_heartbeat_counter = 0;
volatile const char g_app_banner[] = "OmniPy STM32F429 JTAG Blink v1.0";

static void delay_cycles(volatile uint32_t count)
{
    while (count--) {
        __asm volatile("nop");
    }
}

int main(void)
{
    /* 1. Turn on clock for GPIO Port D */
    RCC_AHB1ENR |= RCC_GPIOD_EN;

    /* 2. Set PD15 (LED1) and PD14 (LED2) as General Purpose Output (MODER = 01) */
    GPIOD_MODER &= ~((3U << (15 * 2)) | (3U << (14 * 2)));
    GPIOD_MODER |=  ((1U << (15 * 2)) | (1U << (14 * 2)));

    /* 3. Alternate LED1 and LED2 forever */
    while (1) {
        g_heartbeat_counter++;

        GPIOD_ODR = (GPIOD_ODR | LED1_PIN) & ~LED2_PIN;  /* LED1 ON,  LED2 OFF */
        delay_cycles(200000);

        GPIOD_ODR = (GPIOD_ODR & ~LED1_PIN) | LED2_PIN;  /* LED1 OFF, LED2 ON  */
        delay_cycles(200000);
    }
}
