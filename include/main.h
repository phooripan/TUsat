#ifndef MAIN_H
#define MAIN_H

#include "stm32f4xx_hal.h"
#include "board.h"

extern UART_HandleTypeDef huart_debug;

void Error_Handler(void);

#endif /* MAIN_H */
