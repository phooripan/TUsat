/* board.h - pin and clock settings for the custom STM32F429ZI board.
 * Edit this file to match your schematic. */
#ifndef BOARD_H
#define BOARD_H

#include "stm32f4xx_hal.h"

/* ---- Clock source -------------------------------------------------
 * 0 = internal 16 MHz HSI (no crystal needed, ~1% accuracy)
 * 1 = external crystal (the board has a 16 MHz HSE crystal on PH0/PH1);
 *     its frequency is HSE_VALUE in stm32f4xx_hal_conf.h               */
#define BOARD_USE_HSE        1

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
#define DEBUG_UART_IRQn      USART3_IRQn      /* RX interrupt for the debug console */

/* ---- EPS link (UART8 on the PC104 bus: RX = PE0, TX = PE1, 115200 8N1) ----
 * Source: https://northbangkokspace.github.io/tusat-docs/subsystems/eps/
 * and OBC_Poll_EPS.ino (HardwareSerial epsSerial(PE0, PE1)).            */
#define EPS_UART             UART8
#define EPS_UART_BAUD        115200U
#define EPS_UART_CLK_ENABLE()  __HAL_RCC_UART8_CLK_ENABLE()
#define EPS_UART_CLK_DISABLE() __HAL_RCC_UART8_CLK_DISABLE()
#define EPS_UART_GPIO_PORT   GPIOE
#define EPS_UART_RX_PIN      GPIO_PIN_0
#define EPS_UART_TX_PIN      GPIO_PIN_1
#define EPS_UART_AF          GPIO_AF8_UART8
#define EPS_UART_GPIO_CLK_ENABLE() __HAL_RCC_GPIOE_CLK_ENABLE()
#define EPS_UART_IRQn        UART8_IRQn

/* UART RX interrupts call FreeRTOS ...FromISR(): priority must be 5..15 */
#define UART_RX_IRQ_PRIORITY 6u

/* ---- Radio transponder: RFM98PW (Semtech SX1278) on SPI1 ----------
 * Source: https://northbangkokspace.github.io/tusat-docs/subsystems/obc-commu/
 * (pinout diagram) and OBC_Radio_Transmit_Receive.ino                  */
#define RADIO_SPI                SPI1
#define RADIO_SPI_CLK_ENABLE()   __HAL_RCC_SPI1_CLK_ENABLE()
#define RADIO_SPI_CLK_DISABLE()  __HAL_RCC_SPI1_CLK_DISABLE()
#define RADIO_SPI_AF             GPIO_AF5_SPI1
#define RADIO_SPI_GPIO_PORT      GPIOA            /* SCK PA5, MISO PA6, MOSI PA7 */
#define RADIO_SPI_SCK_PIN        GPIO_PIN_5
#define RADIO_SPI_MISO_PIN       GPIO_PIN_6
#define RADIO_SPI_MOSI_PIN       GPIO_PIN_7
/* SPI1 runs from APB2 (84 MHz). SX1278 max SPI clock is 10 MHz:
 * 84 MHz / 16 = 5.25 MHz.                                              */
#define RADIO_SPI_PRESCALER      SPI_BAUDRATEPRESCALER_16

#define RADIO_NSS_PORT           GPIOA            /* chip select, active low */
#define RADIO_NSS_PIN            GPIO_PIN_4
#define RADIO_RST_PORT           GPIOE            /* NRESET, active low */
#define RADIO_RST_PIN            GPIO_PIN_2
#define RADIO_DIO0_PORT          GPIOF            /* packet sent / payload ready */
#define RADIO_DIO0_PIN           GPIO_PIN_2
#define RADIO_DIO1_PORT          GPIOF            /* not used yet */
#define RADIO_DIO1_PIN           GPIO_PIN_3
#define RADIO_DIO0_EXTI_IRQn     EXTI2_IRQn       /* PF2 -> EXTI line 2 */
/* Must be 5..15 (logically at or below configMAX_SYSCALL_INTERRUPT_PRIORITY)
 * because the handler calls a FreeRTOS ...FromISR() function. */
#define RADIO_DIO0_IRQ_PRIORITY  6u
#define RADIO_DIO2_PORT          GPIOF            /* data input in continuous mode (carrier test) */
#define RADIO_DIO2_PIN           GPIO_PIN_4
/* DIO3 = PE3, DIO4 = PE4 (not used yet) */
#define RADIO_GPIO_CLK_ENABLE()  do { __HAL_RCC_GPIOA_CLK_ENABLE(); \
                                      __HAL_RCC_GPIOE_CLK_ENABLE(); \
                                      __HAL_RCC_GPIOF_CLK_ENABLE(); } while (0)

#endif /* BOARD_H */
