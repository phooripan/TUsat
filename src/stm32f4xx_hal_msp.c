/* stm32f4xx_hal_msp.c - low-level (pins, clocks) setup called by HAL_xxx_Init() */
#include "main.h"

void HAL_MspInit(void)
{
    __HAL_RCC_SYSCFG_CLK_ENABLE();
    __HAL_RCC_PWR_CLK_ENABLE();
}

void HAL_UART_MspInit(UART_HandleTypeDef *huart)
{
    GPIO_InitTypeDef gpio = {0};

    if (huart->Instance == DEBUG_UART)
    {
        DEBUG_UART_CLK_ENABLE();
        DEBUG_UART_GPIO_CLK_ENABLE();

        gpio.Pin       = DEBUG_UART_TX_PIN | DEBUG_UART_RX_PIN;
        gpio.Mode      = GPIO_MODE_AF_PP;
        gpio.Pull      = GPIO_PULLUP;
        gpio.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
        gpio.Alternate = DEBUG_UART_AF;
        HAL_GPIO_Init(DEBUG_UART_GPIO_PORT, &gpio);
    }
}

void HAL_UART_MspDeInit(UART_HandleTypeDef *huart)
{
    if (huart->Instance == DEBUG_UART)
    {
        DEBUG_UART_CLK_DISABLE();
        HAL_GPIO_DeInit(DEBUG_UART_GPIO_PORT, DEBUG_UART_TX_PIN | DEBUG_UART_RX_PIN);
    }
}
