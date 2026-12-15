/* stm32f4xx_it.c - interrupt handlers
 * SVC_Handler and PendSV_Handler are provided by the FreeRTOS port
 * (mapped in FreeRTOSConfig.h). */
#include "main.h"
#include "FreeRTOS.h"
#include "task.h"
#include "comm.h"
#include "console.h"
#include "eps_uart.h"

extern void xPortSysTickHandler(void);

void NMI_Handler(void)        { while (1) {} }
void HardFault_Handler(void)  { while (1) {} }
void MemManage_Handler(void)  { while (1) {} }
void BusFault_Handler(void)   { while (1) {} }
void UsageFault_Handler(void) { while (1) {} }
void DebugMon_Handler(void)   {}

/* Radio DIO0 (PF2): packet sent / packet received */
void EXTI2_IRQHandler(void)
{
    HAL_GPIO_EXTI_IRQHandler(RADIO_DIO0_PIN);
}

/* Debug UART (USART3) receive: console characters */
void USART3_IRQHandler(void)
{
    console_irq();
}

/* EPS link (UART8) receive */
void UART8_IRQHandler(void)
{
    eps_uart_irq();
}

/* Called by the HAL for every EXTI line that fired */
void HAL_GPIO_EXTI_Callback(uint16_t pin)
{
    if (pin == RADIO_DIO0_PIN)
    {
        comm_on_dio0_from_isr();
    }
}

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
