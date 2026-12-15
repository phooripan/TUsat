/**
 * @file console.h
 * @brief Command line on the debug UART (USART3, 115200 8N1).
 *
 * Type a command and press Enter (any serial terminal, e.g. `make monitor`):
 *   help            list commands
 *   status          full EPS report from the datapool
 *   eps on  <ch>    switch EPS output channel <ch> (0..5) on
 *   eps off <ch>    switch it off (CH0 = OBC is protected)
 */
#ifndef CONSOLE_H
#define CONSOLE_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Enable the USART3 receive interrupt and create the "console" task. */
bool console_init(void);

/** USART3 interrupt body. Called from USART3_IRQHandler only. */
void console_irq(void);

#ifdef __cplusplus
}
#endif

#endif /* CONSOLE_H */
