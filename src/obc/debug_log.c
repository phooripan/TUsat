/* debug_log.c - thread-safe dbg_printf(). See debug_log.h. */
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>

#include "debug_log.h"
#include "main.h"
#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"

#define DBG_TX_TIMEOUT_MS 100u

static SemaphoreHandle_t dbgMutex;

void dbg_init(void)
{
    if (dbgMutex == NULL)
    {
        dbgMutex = xSemaphoreCreateMutex();
    }
}

void dbg_printf(const char *fmt, ...)
{
    char line[DBG_LINE_MAX];
    va_list ap;

    va_start(ap, fmt);
    int n = vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    if (n <= 0)
    {
        return;
    }
    size_t len = ((size_t)n < sizeof line) ? (size_t)n : sizeof line - 1u;

    const bool locked = (dbgMutex != NULL) &&
                        (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING);
    if (locked)
    {
        (void)xSemaphoreTake(dbgMutex, portMAX_DELAY);
    }
    (void)HAL_UART_Transmit(&huart_debug, (uint8_t *)line, (uint16_t)len, DBG_TX_TIMEOUT_MS);
    if (locked)
    {
        (void)xSemaphoreGive(dbgMutex);
    }
}
