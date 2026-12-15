/**
 * @file eps_uart.h
 * @brief Byte-level UART8 link to the EPS (PE0 RX, PE1 TX, 115200 8N1).
 *
 * TX is blocking (EPS frames are at most 16 bytes, about 1.4 ms).
 * RX runs in the background: the UART8 interrupt puts each received byte
 * into a FreeRTOS stream buffer, and eps_uart_read() takes them out.
 * Only the EPS handler task may use these functions.
 */
#ifndef EPS_UART_H
#define EPS_UART_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define EPS_UART_RX_BUFFER 128u   /**< Bytes buffered between interrupt and task */

/** Configure UART8 and start receiving. Call before the scheduler starts. */
bool eps_uart_init(void);

/** Send len bytes. Returns false on a HAL error. */
bool eps_uart_send(const uint8_t *data, size_t len);

/** Wait up to timeout_ms for one received byte. Returns false on timeout. */
bool eps_uart_read(uint8_t *byte, uint32_t timeout_ms);

/** Discard everything received so far (stale replies, noise). */
void eps_uart_flush(void);

/** Raw bytes received on UART8 since start-up (any content, framed or not). */
uint32_t eps_uart_rx_bytes(void);

/** Number of receive overruns (bytes lost) since start-up. */
uint32_t eps_uart_overruns(void);

/** UART8 interrupt body. Called from UART8_IRQHandler only. */
void eps_uart_irq(void);

#ifdef __cplusplus
}
#endif

#endif /* EPS_UART_H */
