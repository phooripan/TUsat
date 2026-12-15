/* board.h - pin and clock settings for the custom STM32F429ZI board.
 * Edit this file to match your schematic. */
#ifndef BOARD_H
#define BOARD_H

#include "stm32f4xx_hal.h"

/* ---- Clock source -------------------------------------------------
 * 0 = internal 16 MHz HSI (works on any board, no crystal needed)
 * 1 = external crystal; set HSE_VALUE in stm32f4xx_hal_conf.h        */
#define BOARD_USE_HSE        0

/* ---- Status LED ---------------------------------------------------- */
#define LED_GPIO_PORT        GPIOG
#define LED_PIN              GPIO_PIN_13
#define LED_GPIO_CLK_ENABLE() __HAL_RCC_GPIOG_CLK_ENABLE()

/* ---- Debug UART (USART3: TX = PD8, RX = PD9, 115200 8N1) ---------- */
#define DEBUG_UART           USART3
#define DEBUG_UART_BAUD      115200U
#define DEBUG_UART_CLK_ENABLE()  __HAL_RCC_USART3_CLK_ENABLE()
#define DEBUG_UART_CLK_DISABLE() __HAL_RCC_USART3_CLK_DISABLE()
#define DEBUG_UART_GPIO_PORT GPIOD
#define DEBUG_UART_TX_PIN    GPIO_PIN_8
#define DEBUG_UART_RX_PIN    GPIO_PIN_9
#define DEBUG_UART_AF        GPIO_AF7_USART3
#define DEBUG_UART_GPIO_CLK_ENABLE() __HAL_RCC_GPIOD_CLK_ENABLE()

#endif /* BOARD_H */
