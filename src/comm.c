/* comm.c - radio send/receive service. See comm.h for the design. */
#include <stdbool.h>
#include <string.h>

#include "comm.h"
#include "radio.h"
#include "radio_hw.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "semphr.h"

#define COMM_TASK_STACK      512u   /* words */
#define COMM_TASK_PRIORITY   (tskIDLE_PRIORITY + 3)
#define COMM_POLL_MS         100u   /* also check DIO0 this often, in case an edge was missed */
#define COMM_TX_MARGIN_MS    50u
#define COMM_TX_DONE_WAIT_MS 2000u  /* upper bound for comm_send() to get its result */

typedef struct {
    uint8_t len;
    uint8_t data[COMM_MAX_PAYLOAD];
    comm_rx_info_t info;
} comm_packet_t;

static TaskHandle_t commTask;
static QueueHandle_t rxQueue;
static SemaphoreHandle_t txMutex;    /* one comm_send() at a time */
static SemaphoreHandle_t txDone;     /* comm task -> waiting comm_send() */

/* Transmit request: written by comm_send() while holding txMutex */
static uint8_t txBuf[COMM_MAX_PAYLOAD];
static size_t txLen;
static uint32_t txCarrierMs;          /* > 0: carrier request instead of a packet */
static volatile bool txPending;
static comm_status_t txResult;

static comm_stats_t stats;

/* ---------------------------- comm task ---------------------------- */

static void comm_restart_rx(void)
{
    int16_t st = radio_start_receive();
    if (st != 0)
    {
        stats.last_radio_error = st;
    }
}

/* DIO0 is high in receive mode: a packet (good or bad CRC) is in the FIFO. */
static void comm_handle_rx(void)
{
    comm_packet_t pkt;
    size_t n = 0u;

    int16_t st = radio_read_packet(pkt.data, sizeof pkt.data, &n,
                                   &pkt.info.rssi_dbm, &pkt.info.freq_error_hz);
    pkt.len = (uint8_t)n;
    pkt.info.rx_tick_ms = (uint32_t)xTaskGetTickCount();

    if (st == 0 && n > 0u)
    {
        stats.rx_ok++;
        if (xQueueSend(rxQueue, &pkt, 0) != pdPASS)
        {
            stats.rx_dropped++;
        }
    }
    else if (st == -7) /* RADIOLIB_ERR_CRC_MISMATCH */
    {
        stats.rx_crc_error++;
    }
    else
    {
        stats.rx_error++;
        stats.last_radio_error = st;
    }
    comm_restart_rx();
}

/* Transmit txBuf, wait for PacketSent on DIO0, then go back to receive. */
static comm_status_t comm_handle_tx(void)
{
    const uint32_t toa_ms = radio_time_on_air_us(txLen) / 1000u;
    const TickType_t start = xTaskGetTickCount();

    (void)ulTaskNotifyTake(pdTRUE, 0);               /* forget old wake-ups */
    int16_t st = radio_start_transmit(txBuf, txLen);
    if (st == 0)
    {
        /* 5 x time on air + margin, like RadioLib's own blocking transmit */
        uint32_t limit = 5u * toa_ms + COMM_TX_MARGIN_MS;
        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(limit));
        st = radio_hw_dio0() ? radio_finish_transmit() : -5; /* -5 = RADIOLIB_ERR_TX_TIMEOUT */
    }
    stats.last_tx_ms = (uint32_t)((xTaskGetTickCount() - start) * portTICK_PERIOD_MS);

    if (st != 0)
    {
        (void)radio_finish_transmit();               /* back to standby */
        stats.tx_error++;
        stats.last_radio_error = st;
    }
    else
    {
        stats.tx_ok++;
    }
    comm_restart_rx();
    return (st == 0) ? COMM_OK : COMM_ERR_RADIO;
}

/* DIAGNOSTIC: steady carrier for txCarrierMs, then back to receive. */
static comm_status_t comm_handle_carrier(void)
{
    int16_t st = radio_start_carrier();
    if (st == 0)
    {
        vTaskDelay(pdMS_TO_TICKS(txCarrierMs));
        st = radio_stop_carrier();
    }
    if (st != 0)
    {
        stats.tx_error++;
        stats.last_radio_error = st;
    }
    comm_restart_rx();
    return (st == 0) ? COMM_OK : COMM_ERR_RADIO;
}

static void comm_task(void *arg)
{
    (void)arg;
    comm_restart_rx();

    for (;;)
    {
        /* Woken by the DIO0 interrupt, by comm_send(), or every COMM_POLL_MS */
        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(COMM_POLL_MS));

        if (radio_hw_dio0())
        {
            comm_handle_rx();                        /* receive first: never lose a packet */
        }
        if (txPending)
        {
            txResult  = (txCarrierMs > 0u) ? comm_handle_carrier() : comm_handle_tx();
            txPending = false;
            (void)xSemaphoreGive(txDone);
        }
    }
}

/* ---------------------------- public API --------------------------- */

comm_status_t comm_init(void)
{
    rxQueue = xQueueCreate(COMM_RX_QUEUE_LEN, sizeof(comm_packet_t));
    txMutex = xSemaphoreCreateMutex();
    txDone  = xSemaphoreCreateBinary();
    if (rxQueue == NULL || txMutex == NULL || txDone == NULL)
    {
        return COMM_ERR_NOT_INIT;
    }
    if (xTaskCreate(comm_task, "comm", COMM_TASK_STACK, NULL,
                    COMM_TASK_PRIORITY, &commTask) != pdPASS)
    {
        return COMM_ERR_NOT_INIT;
    }
    radio_hw_enable_dio0_irq();
    return COMM_OK;
}

/* Caller holds txMutex and has filled the request. Wakes the comm task,
 * waits for the result, releases txMutex. */
static comm_status_t comm_submit_and_wait(uint32_t wait_ms)
{
    txPending = true;
    xTaskNotifyGive(commTask);

    /* The comm task always answers within its own time limit */
    comm_status_t result = COMM_ERR_TIMEOUT;
    if (xSemaphoreTake(txDone, pdMS_TO_TICKS(wait_ms)) == pdTRUE)
    {
        result = txResult;
    }
    (void)xSemaphoreGive(txMutex);
    return result;
}

comm_status_t comm_send(const uint8_t *data, size_t len, uint32_t timeout_ms)
{
    if (commTask == NULL)
    {
        return COMM_ERR_NOT_INIT;
    }
    if (data == NULL || len == 0u)
    {
        return COMM_ERR_ARG;
    }
    if (len > COMM_MAX_PAYLOAD)
    {
        return COMM_ERR_TOO_LONG;
    }
    if (xSemaphoreTake(txMutex, pdMS_TO_TICKS(timeout_ms)) != pdTRUE)
    {
        return COMM_ERR_TIMEOUT;
    }

    memcpy(txBuf, data, len);
    txLen       = len;
    txCarrierMs = 0u;
    return comm_submit_and_wait(COMM_TX_DONE_WAIT_MS);
}

comm_status_t comm_send_carrier(uint32_t duration_ms)
{
    if (commTask == NULL)
    {
        return COMM_ERR_NOT_INIT;
    }
    if (duration_ms == 0u || duration_ms > COMM_MAX_CARRIER_MS)
    {
        return COMM_ERR_ARG;
    }
    if (xSemaphoreTake(txMutex, portMAX_DELAY) != pdTRUE)
    {
        return COMM_ERR_TIMEOUT;
    }
    txCarrierMs = duration_ms;
    return comm_submit_and_wait(duration_ms + COMM_TX_DONE_WAIT_MS);
}

comm_status_t comm_receive(uint8_t *buf, size_t cap, size_t *len,
                           comm_rx_info_t *info, uint32_t timeout_ms)
{
    if (rxQueue == NULL)
    {
        return COMM_ERR_NOT_INIT;
    }
    if (buf == NULL || len == NULL || cap == 0u)
    {
        return COMM_ERR_ARG;
    }

    comm_packet_t pkt;
    if (xQueueReceive(rxQueue, &pkt, pdMS_TO_TICKS(timeout_ms)) != pdTRUE)
    {
        return COMM_ERR_TIMEOUT;
    }
    size_t n = (pkt.len < cap) ? pkt.len : cap;
    memcpy(buf, pkt.data, n);
    *len = n;
    if (info != NULL)
    {
        *info = pkt.info;
    }
    return COMM_OK;
}

void comm_get_stats(comm_stats_t *out)
{
    if (out != NULL)
    {
        taskENTER_CRITICAL();
        *out = stats;
        taskEXIT_CRITICAL();
    }
}

void comm_on_dio0_from_isr(void)
{
    BaseType_t woken = pdFALSE;
    if (commTask != NULL)
    {
        vTaskNotifyGiveFromISR(commTask, &woken);
    }
    portYIELD_FROM_ISR(woken);
}
