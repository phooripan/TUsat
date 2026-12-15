/**
 * @file debug_log.h
 * @brief Thread-safe printing to the debug UART (USART3, PD8/PD9, 115200 8N1).
 *
 * Use dbg_printf() from FreeRTOS tasks: each call is formatted into a local
 * buffer and sent in one piece under a mutex, so lines from different tasks
 * never mix. Plain printf() is fine in main() before the scheduler starts.
 */
#ifndef DEBUG_LOG_H
#define DEBUG_LOG_H

#ifdef __cplusplus
extern "C" {
#endif

#define DBG_LINE_MAX 200u   /**< Longer output is cut */

/** Create the mutex. Call once in main(), before vTaskStartScheduler(). */
void dbg_init(void);

/** printf-style output to the debug UART. Not for interrupts. */
void dbg_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

#ifdef __cplusplus
}
#endif

#endif /* DEBUG_LOG_H */
