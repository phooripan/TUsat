/* FreeRTOSConfig.h - FreeRTOS kernel configuration for STM32F429ZI (Cortex-M4F, 168 MHz).
 * Reference: https://www.freertos.org/a00110.html */
#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

/* SystemCoreClock is only visible to C code, not to the port's assembler */
#if defined(__GNUC__) || defined(__ICCARM__) || defined(__CC_ARM)
#include <stdint.h>
extern uint32_t SystemCoreClock;
#endif

/* ---------------------------- Scheduler ----------------------------- */
#define configUSE_PREEMPTION                     1
#define configUSE_PORT_OPTIMISED_TASK_SELECTION  1
#define configUSE_TICKLESS_IDLE                  0
#define configCPU_CLOCK_HZ                       (SystemCoreClock)
#define configTICK_RATE_HZ                       ((TickType_t)1000)   /* 1 ms tick */
#define configMAX_PRIORITIES                     (8)
#define configMINIMAL_STACK_SIZE                 ((uint16_t)128)      /* words = 512 bytes */
#define configMAX_TASK_NAME_LEN                  (16)
#define configUSE_16_BIT_TICKS                   0
#define configIDLE_SHOULD_YIELD                  1
#define configUSE_TASK_NOTIFICATIONS             1
#define configUSE_MUTEXES                        1
#define configUSE_RECURSIVE_MUTEXES              1
#define configUSE_COUNTING_SEMAPHORES            1
#define configQUEUE_REGISTRY_SIZE                8
#define configUSE_QUEUE_SETS                     0
#define configUSE_TIME_SLICING                   1
#define configUSE_NEWLIB_REENTRANT               0
#define configENABLE_BACKWARD_COMPATIBILITY      0

/* ---------------------------- Memory -------------------------------- */
#define configSUPPORT_STATIC_ALLOCATION          0
#define configSUPPORT_DYNAMIC_ALLOCATION         1
/* heap_4 heap in main SRAM. Total SRAM is 192 KB (+64 KB CCM). */
#define configTOTAL_HEAP_SIZE                    ((size_t)(64 * 1024))
#define configAPPLICATION_ALLOCATED_HEAP         0

/* ---------------------------- Hooks / debugging --------------------- */
#define configUSE_IDLE_HOOK                      0
#define configUSE_TICK_HOOK                      0
#define configCHECK_FOR_STACK_OVERFLOW           2   /* calls vApplicationStackOverflowHook() */
#define configUSE_MALLOC_FAILED_HOOK             1   /* calls vApplicationMallocFailedHook()  */
#define configUSE_TRACE_FACILITY                 1
#define configUSE_STATS_FORMATTING_FUNCTIONS     0
#define configGENERATE_RUN_TIME_STATS            0

/* ---------------------------- Co-routines / timers ------------------ */
#define configUSE_CO_ROUTINES                    0
#define configMAX_CO_ROUTINE_PRIORITIES          (2)
#define configUSE_TIMERS                         1
#define configTIMER_TASK_PRIORITY                (configMAX_PRIORITIES - 1)
#define configTIMER_QUEUE_LENGTH                 10
#define configTIMER_TASK_STACK_DEPTH             (configMINIMAL_STACK_SIZE * 2)

/* ---------------------------- Optional API functions ---------------- */
#define INCLUDE_vTaskPrioritySet                 1
#define INCLUDE_uxTaskPriorityGet                1
#define INCLUDE_vTaskDelete                      1
#define INCLUDE_vTaskSuspend                     1
#define INCLUDE_vTaskDelayUntil                  1
#define INCLUDE_vTaskDelay                       1
#define INCLUDE_xTaskGetSchedulerState           1
#define INCLUDE_xTaskGetCurrentTaskHandle        1
#define INCLUDE_uxTaskGetStackHighWaterMark      1
#define INCLUDE_xTaskGetIdleTaskHandle           1
#define INCLUDE_eTaskGetState                    1
#define INCLUDE_xTimerPendFunctionCall           1

/* ---------------------------- Interrupt priorities ------------------ */
/* STM32F4 implements 4 priority bits (0 = highest, 15 = lowest). */
#ifdef __NVIC_PRIO_BITS
#define configPRIO_BITS                          __NVIC_PRIO_BITS
#else
#define configPRIO_BITS                          4
#endif

/* Lowest priority, used for the kernel's own interrupts (SysTick, PendSV). */
#define configLIBRARY_LOWEST_INTERRUPT_PRIORITY       15
/* ISRs that call FreeRTOS "...FromISR()" functions must have a priority
 * number >= 5 (i.e. logically lower or equal). Priorities 0..4 are never
 * masked by the kernel and must NOT call FreeRTOS functions. */
#define configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY  5

#define configKERNEL_INTERRUPT_PRIORITY \
    (configLIBRARY_LOWEST_INTERRUPT_PRIORITY << (8 - configPRIO_BITS))
#define configMAX_SYSCALL_INTERRUPT_PRIORITY \
    (configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY << (8 - configPRIO_BITS))

/* Halt with interrupts off if an assertion fails, so a debugger shows where. */
#define configASSERT(x) if ((x) == 0) { taskDISABLE_INTERRUPTS(); for (;;) {} }

/* ---------------------------- Handler mapping ----------------------- */
/* The kernel provides the SVC and PendSV handlers directly.
 * SysTick is NOT mapped here: SysTick_Handler in stm32f4xx_it.c drives both
 * the HAL tick and the FreeRTOS tick (xPortSysTickHandler). */
#define vPortSVCHandler     SVC_Handler
#define xPortPendSVHandler  PendSV_Handler

#endif /* FREERTOS_CONFIG_H */
