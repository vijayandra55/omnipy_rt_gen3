/*
 * ==============================================================================
 * FreeRTOSConfig.h — OmniPy STM32F429 FreeRTOS Learning Starter Configuration
 * ==============================================================================
 * Adjust heap size, tick rate, task priorities, or optional features here and
 * rebuild with `make` / `make jtag_program`.
 */

#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

#include <stdint.h>

/* ----------------------------------------------------------------------------
 * Core Scheduler Settings
 * ---------------------------------------------------------------------------- */
#define configUSE_PREEMPTION                    1
#define configUSE_PORT_OPTIMISED_TASK_SELECTION 1
#define configUSE_TICKLESS_IDLE                 0
#define configCPU_CLOCK_HZ                      ( 16000000UL ) /* 16 MHz HSI default */
#define configTICK_RATE_HZ                      ( ( TickType_t ) 1000 ) /* 1 ms RTOS tick */
#define configMAX_PRIORITIES                    ( 6 )
#define configMINIMAL_STACK_SIZE                ( ( uint16_t ) 128 ) /* 512 bytes */
#define configMAX_TASK_NAME_LEN                 ( 16 )
#define configUSE_16_BIT_TICKS                  0
#define configIDLE_SHOULD_YIELD                 1
#define configUSE_TASK_NOTIFICATIONS            1
#define configUSE_TIME_SLICING                  1

/* ----------------------------------------------------------------------------
 * Memory Allocation (heap_4.c — coalescing dynamic allocator)
 * ---------------------------------------------------------------------------- */
#define configSUPPORT_STATIC_ALLOCATION         0
#define configSUPPORT_DYNAMIC_ALLOCATION        1
#define configTOTAL_HEAP_SIZE                   ( ( size_t ) ( 32 * 1024 ) ) /* 32 KB */
#define configAPPLICATION_ALLOCATED_HEAP        0

/* ----------------------------------------------------------------------------
 * Synchronization Primitives (Mutexes, Semaphores, Queues, Event Groups)
 * ---------------------------------------------------------------------------- */
#define configUSE_MUTEXES                       1
#define configUSE_RECURSIVE_MUTEXES             1
#define configUSE_COUNTING_SEMAPHORES           1
#define configQUEUE_REGISTRY_SIZE               8

/* ----------------------------------------------------------------------------
 * Software Timers (enables xTimerCreate / xTimerStart)
 * ---------------------------------------------------------------------------- */
#define configUSE_TIMERS                        1
#define configTIMER_TASK_PRIORITY               ( configMAX_PRIORITIES - 1 )
#define configTIMER_QUEUE_LENGTH                8
#define configTIMER_TASK_STACK_DEPTH            ( 256 )

/* ----------------------------------------------------------------------------
 * Safety & Learning Hooks
 * ---------------------------------------------------------------------------- */
#define configUSE_IDLE_HOOK                     0
#define configUSE_TICK_HOOK                     0
#define configCHECK_FOR_STACK_OVERFLOW          2
#define configUSE_MALLOC_FAILED_HOOK            1
#define configUSE_TRACE_FACILITY                1
#define configUSE_STATS_FORMATTING_FUNCTIONS    0
#define configGENERATE_RUN_TIME_STATS           0

/* Co-routines (legacy — disabled) */
#define configUSE_CO_ROUTINES                   0
#define configMAX_CO_ROUTINE_PRIORITIES         ( 2 )

/* ----------------------------------------------------------------------------
 * Optional FreeRTOS API Functions Included
 * ---------------------------------------------------------------------------- */
#define INCLUDE_vTaskPrioritySet                1
#define INCLUDE_uxTaskPriorityGet               1
#define INCLUDE_vTaskDelete                     1
#define INCLUDE_vTaskSuspend                    1
#define INCLUDE_vTaskDelayUntil                 1
#define INCLUDE_vTaskDelay                      1
#define INCLUDE_xTaskGetSchedulerState          1
#define INCLUDE_xTaskGetCurrentTaskHandle       1
#define INCLUDE_uxTaskGetStackHighWaterMark     1
#define INCLUDE_xTimerPendFunctionCall          1

/* ----------------------------------------------------------------------------
 * STM32F429 Cortex-M4 NVIC Interrupt Priority Configuration (4 priority bits)
 * ---------------------------------------------------------------------------- */
#define configPRIO_BITS                         4
#define configLIBRARY_LOWEST_INTERRUPT_PRIORITY      15
#define configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY 5

#define configKERNEL_INTERRUPT_PRIORITY \
    ( configLIBRARY_LOWEST_INTERRUPT_PRIORITY << ( 8 - configPRIO_BITS ) )
#define configMAX_SYSCALL_INTERRUPT_PRIORITY \
    ( configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY << ( 8 - configPRIO_BITS ) )

/* ----------------------------------------------------------------------------
 * Runtime Assert Hook (prints file & line to Debug6 UART and halts debugger)
 * ---------------------------------------------------------------------------- */
extern void app_assert_failed(const char *file, int line);
#define configASSERT( x ) \
    do { if ( ( x ) == 0 ) { app_assert_failed( __FILE__, __LINE__ ); } } while ( 0 )

/* ----------------------------------------------------------------------------
 * Map FreeRTOS Port Handlers to Standard Cortex-M4 Vector Table Names
 * ---------------------------------------------------------------------------- */
#define vPortSVCHandler     SVC_Handler
#define xPortPendSVHandler  PendSV_Handler
#define xPortSysTickHandler SysTick_Handler

#endif /* FREERTOS_CONFIG_H */
