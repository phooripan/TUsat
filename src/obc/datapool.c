/* datapool.c - mutex-protected telemetry records. See datapool.h. */
#include <string.h>

#include "datapool.h"
#include "FreeRTOS.h"
#include "semphr.h"

#define DP_LOCK_TIMEOUT_MS 50u

static SemaphoreHandle_t dpMutex;
static dp_eps_t dpEps;

void datapool_init(void)
{
    memset(&dpEps, 0, sizeof dpEps);
    if (dpMutex == NULL)
    {
        dpMutex = xSemaphoreCreateMutex();
    }
}

void datapool_write_eps(const dp_eps_t *in)
{
    if (in == NULL || dpMutex == NULL)
    {
        return;
    }
    if (xSemaphoreTake(dpMutex, pdMS_TO_TICKS(DP_LOCK_TIMEOUT_MS)) == pdTRUE)
    {
        dpEps = *in;
        (void)xSemaphoreGive(dpMutex);
    }
}

bool datapool_read_eps(dp_eps_t *out)
{
    if (out == NULL || dpMutex == NULL)
    {
        return false;
    }
    if (xSemaphoreTake(dpMutex, pdMS_TO_TICKS(DP_LOCK_TIMEOUT_MS)) != pdTRUE)
    {
        return false;
    }
    *out = dpEps;
    (void)xSemaphoreGive(dpMutex);
    return true;
}
