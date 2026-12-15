/*
 * Bare-Metal Startup Code for STM32F429 (Cortex-M4)
 *
 * Designed for educational use:
 * Demonstrates vector table layout, stack pointer initialization,
 * data section copying from Flash to SRAM, and BSS section zeroing.
 */

#include <stdint.h>

#define SRAM_START  0x20000000U
#define SRAM_SIZE   (192 * 1024U)
#define SRAM_END    ((SRAM_START) + (SRAM_SIZE))
#define STACK_TOP   SRAM_END

/* Symbols exported by linker script */
extern uint32_t _sidata; /* Start of .data in Flash */
extern uint32_t _sdata;  /* Start of .data in SRAM */
extern uint32_t _edata;  /* End of .data in SRAM */
extern uint32_t _sbss;   /* Start of .bss in SRAM */
extern uint32_t _ebss;   /* End of .bss in SRAM */

extern int main(void);

void Reset_Handler(void);
void Default_Handler(void);

/* Weak alias for default exception handlers */
void NMI_Handler(void)        __attribute__((weak, alias("Default_Handler")));
void HardFault_Handler(void)  __attribute__((weak, alias("Default_Handler")));
void MemManage_Handler(void)  __attribute__((weak, alias("Default_Handler")));
void BusFault_Handler(void)   __attribute__((weak, alias("Default_Handler")));
void UsageFault_Handler(void) __attribute__((weak, alias("Default_Handler")));
void SVC_Handler(void)        __attribute__((weak, alias("Default_Handler")));
void DebugMon_Handler(void)   __attribute__((weak, alias("Default_Handler")));
void PendSV_Handler(void)     __attribute__((weak, alias("Default_Handler")));
void SysTick_Handler(void)    __attribute__((weak, alias("Default_Handler")));

/* Vector Table placed at beginning of Flash (0x08000000) */
__attribute__((section(".isr_vector"), used))
const uint32_t g_pfnVectors[] = {
    STACK_TOP,                       /* Initial Stack Pointer (MSP) */
    (uint32_t)&Reset_Handler,        /* Reset Handler */
    (uint32_t)&NMI_Handler,          /* NMI Handler */
    (uint32_t)&HardFault_Handler,    /* Hard Fault Handler */
    (uint32_t)&MemManage_Handler,    /* MPU Fault Handler */
    (uint32_t)&BusFault_Handler,     /* Bus Fault Handler */
    (uint32_t)&UsageFault_Handler,   /* Usage Fault Handler */
    0, 0, 0, 0,                      /* Reserved */
    (uint32_t)&SVC_Handler,          /* SVCall Handler */
    (uint32_t)&DebugMon_Handler,     /* Debug Monitor Handler */
    0,                               /* Reserved */
    (uint32_t)&PendSV_Handler,       /* PendSV Handler */
    (uint32_t)&SysTick_Handler,      /* SysTick Handler */
};

#define SCB_VTOR    (*(volatile uint32_t *)0xE000ED08U)

void Reset_Handler(void)
{
    SCB_VTOR = 0x08000000U;

    /* 1. Copy initialized data from Flash (.sidata) to SRAM (.sdata .. .edata) */
    uint32_t *pSrc = &_sidata;
    uint32_t *pDst = &_sdata;
    while (pDst < &_edata) {
        *pDst++ = *pSrc++;
    }

    /* 2. Zero-fill the uninitialized BSS section (.sbss .. .ebss) */
    pDst = &_sbss;
    while (pDst < &_ebss) {
        *pDst++ = 0U;
    }

    /* 3. Call application main() */
    main();

    /* 4. Hang if main() exits */
    while (1) {
        __asm volatile("wfi");
    }
}

void Default_Handler(void)
{
    while (1) {
    }
}
