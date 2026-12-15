/* stm32f4xx_it.c - interrupt handlers
 * SVC_Handler and PendSV_Handler are provided by the FreeRTOS port
 * (mapped in FreeRTOSConfig.h). */
#include "main.h"
#include "FreeRTOS.h"
#include "task.h"

extern void xPortSysTickHandler(void);

void NMI_Handler(void)        { while (1) {} }
void HardFault_Handler(void)  { while (1) {} }
void MemManage_Handler(void)  { while (1) {} }
void BusFault_Handler(void)   { while (1) {} }
void UsageFault_Handler(void) { while (1) {} }
void DebugMon_Handler(void)   {}

/* 1 ms tick: drives the HAL (HAL_Delay/HAL_GetTick) and, once the scheduler
 * is running, the FreeRTOS kernel tick. */
void SysTick_Handler(void)
{
    HAL_IncTick();
    if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED)
    {
        xPortSysTickHandler();
    }
}
