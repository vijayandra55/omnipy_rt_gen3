#include <stdint.h>

extern uint32_t _estack;
extern uint32_t _sidata;
extern uint32_t _sdata;
extern uint32_t _edata;
extern uint32_t _sbss;
extern uint32_t _ebss;

extern int main(void);

/* FreeRTOS Cortex-M exception handlers (mapped via FreeRTOSConfig.h) */
extern void SVC_Handler(void);
extern void PendSV_Handler(void);
extern void SysTick_Handler(void);

void Reset_Handler(void);
void Default_Handler(void);
void HardFault_Handler(void);

/* SCB Vector Table Offset Register */
#define SCB_VTOR (*(volatile uint32_t *)0xE000ED08U)

void Reset_Handler(void)
{
    /* Ensure Vector Table Offset points to internal Flash base 0x08000000 */
    SCB_VTOR = 0x08000000U;

    /* Copy initialized .data section from Flash into SRAM */
    uint32_t *src = &_sidata;
    uint32_t *dst = &_sdata;
    while (dst < &_edata) {
        *dst++ = *src++;
    }

    /* Zero-initialize .bss section in SRAM */
    dst = &_sbss;
    while (dst < &_ebss) {
        *dst++ = 0U;
    }

    (void)main();

    /* Should never return once vTaskStartScheduler() is running */
    for (;;) {
        __asm volatile("nop");
    }
}

void HardFault_Handler(void)
{
    for (;;) {
        __asm volatile("bkpt #0");
    }
}

void Default_Handler(void)
{
    for (;;) {
        __asm volatile("nop");
    }
}

/* Cortex-M4 Vector Table mapped at 0x08000000 */
__attribute__((section(".isr_vector"), used))
const uint32_t g_isr_vector[16] = {
    (uint32_t)&_estack,          /*  0: Initial MSP (0x20040000) */
    (uint32_t)Reset_Handler,     /*  1: Reset                    */
    (uint32_t)Default_Handler,   /*  2: NMI                      */
    (uint32_t)HardFault_Handler, /*  3: HardFault                */
    (uint32_t)Default_Handler,   /*  4: MemManage                */
    (uint32_t)Default_Handler,   /*  5: BusFault                 */
    (uint32_t)Default_Handler,   /*  6: UsageFault               */
    0U, 0U, 0U, 0U,              /*  7..10: Reserved             */
    (uint32_t)SVC_Handler,       /* 11: SVCall   (FreeRTOS)      */
    (uint32_t)Default_Handler,   /* 12: DebugMonitor             */
    0U,                          /* 13: Reserved                 */
    (uint32_t)PendSV_Handler,    /* 14: PendSV   (FreeRTOS)      */
    (uint32_t)SysTick_Handler,   /* 15: SysTick  (FreeRTOS)      */
};
