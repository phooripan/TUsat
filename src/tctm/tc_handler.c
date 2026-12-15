/* tc_handler.c - ground command handler + HK beacon. See tc_handler.h. */
#include <string.h>

#include "tc_handler.h"
#include "tc_frame.h"
#include "comm.h"
#include "datapool.h"
#include "debug_log.h"
#include "eps_handler.h"
#include "FreeRTOS.h"
#include "task.h"

#define TC_TASK_STACK      1024u  /* words */
#define TC_TASK_PRIORITY   (tskIDLE_PRIORITY + 2)
#define TC_TX_TIMEOUT_MS   1000u
#define TC_POLL_MS         50u    /* datapool poll while waiting for a switch command */
#define TC_IDLE_WAIT_MS    1000u  /* receive timeout when the beacon is off */

static volatile bool hkEnabled = TC_HK_DEFAULT_ON;
static uint16_t hkSeq;
static tc_stats_t stats;          /* written by tc_process callers; read as a copy */

static uint32_t now_ms(void)
{
    return (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
}

/* ---------------------------- replies --------------------------------- */

static size_t reply_ack(const tc_frame_t *rq, const uint8_t *data, uint8_t len,
                        uint8_t *out, size_t cap)
{
    size_t n = 0u;
    if (tc_build(rq->src, TC_ADDR_SELF, (uint8_t)(rq->type | TC_ACK_FLAG), rq->seq,
                 data, len, out, cap, &n) != TC_OK)
    {
        return 0u;
    }
    stats.executed++;
    return n;
}

static size_t reply_nack(const tc_frame_t *rq, uint8_t err, uint8_t *out, size_t cap)
{
    const uint8_t data[2] = { rq->type, err };
    size_t n = 0u;
    if (tc_build(rq->src, TC_ADDR_SELF, TC_TYPE_NACK, rq->seq, data, 2u, out, cap, &n) != TC_OK)
    {
        return 0u;
    }
    stats.nacked++;
    dbg_printf("[tc] NACK type 0x%02X seq %u: error %u\r\n", rq->type, rq->seq, err);
    return n;
}

/* ---------------------------- commands -------------------------------- */

static bool eps_tm_block(uint8_t *block)
{
    dp_eps_t tm;
    if (!datapool_read_eps(&tm))
    {
        return false;
    }
    const uint32_t now = now_ms();
    const uint32_t age = (tm.updated_ms == 0u) ? 0xFFFFFFFFu : now - tm.updated_ms;
    return tc_encode_eps_tm(&tm, age, now / 1000u, block, TC_EPS_TM_LEN) == TC_OK;
}

static size_t cmd_eps_get_tm(const tc_frame_t *rq, uint8_t *out, size_t cap)
{
    uint8_t block[TC_EPS_TM_LEN];
    if (rq->len != 0u)
    {
        return reply_nack(rq, TC_ERR_BAD_LENGTH, out, cap);
    }
    if (!eps_tm_block(block))
    {
        return reply_nack(rq, TC_ERR_BUSY, out, cap);
    }
    return reply_ack(rq, block, TC_EPS_TM_LEN, out, cap);
}

/* Queue the switch command, then wait until the EPS task has executed it and
 * read the state back (dp_eps_t.last_cmd, written once per EPS cycle). */
static size_t cmd_eps_set_output(const tc_frame_t *rq, uint8_t *out, size_t cap)
{
    if (rq->len != 2u)
    {
        return reply_nack(rq, TC_ERR_BAD_LENGTH, out, cap);
    }
    const uint8_t ch = rq->payload[0];
    const uint8_t state = rq->payload[1];
    if (ch >= DP_EPS_OUTPUTS || state > 1u)
    {
        return reply_nack(rq, TC_ERR_BAD_ARG, out, cap);
    }
    dp_eps_t tm;
    if (!datapool_read_eps(&tm) || !tm.link_up)
    {
        return reply_nack(rq, TC_ERR_EPS_DOWN, out, cap);
    }

    const uint32_t t0 = now_ms();
    switch (eps_set_output(ch, state == 1u))
    {
    case EPSH_OK:            break;
    case EPSH_ERR_PROTECTED: return reply_nack(rq, TC_ERR_PROTECTED, out, cap);
    case EPSH_ERR_ARG:       return reply_nack(rq, TC_ERR_BAD_ARG, out, cap);
    default:                 return reply_nack(rq, TC_ERR_BUSY, out, cap);
    }
    dbg_printf("[tc] EPS SET CH%u %s (seq %u)\r\n", ch, state ? "ON" : "OFF", rq->seq);

    for (uint32_t waited = 0u; waited < TC_SET_WAIT_MS; waited += TC_POLL_MS)
    {
        vTaskDelay(pdMS_TO_TICKS(TC_POLL_MS));
        if (datapool_read_eps(&tm) && tm.last_cmd.done &&
            (int32_t)(tm.last_cmd.tick_ms - t0) >= 0 &&
            tm.last_cmd.channel == ch && tm.last_cmd.requested_on == (state == 1u))
        {
            const uint8_t data[3] = { ch, state, tm.last_cmd.confirmed ? 1u : 0u };
            return reply_ack(rq, data, 3u, out, cap);
        }
    }
    return reply_nack(rq, TC_ERR_TIMEOUT, out, cap);
}

size_t tc_process(const uint8_t *rx, size_t n, uint8_t *reply, size_t cap)
{
    tc_frame_t rq;

    stats.rx_frames++;
    if (rx == NULL || reply == NULL || tc_parse(rx, n, &rq) != TC_OK)
    {
        stats.rx_bad++;                       /* cannot trust src: no reply */
        return 0u;
    }
    if (rq.dst != TC_ADDR_SELF)
    {
        stats.rx_not_ours++;
        return 0u;
    }
    switch (rq.type)
    {
    case TC_TYPE_PING:           return reply_ack(&rq, rq.payload, rq.len, reply, cap);
    case TC_TYPE_EPS_GET_TM:     return cmd_eps_get_tm(&rq, reply, cap);
    case TC_TYPE_EPS_SET_OUTPUT: return cmd_eps_set_output(&rq, reply, cap);
    default:                     return reply_nack(&rq, TC_ERR_UNKNOWN_TYPE, reply, cap);
    }
}

size_t tc_build_hk(uint8_t *out, size_t cap)
{
    uint8_t block[TC_EPS_TM_LEN];
    size_t n = 0u;
    if (!eps_tm_block(block) ||
        tc_build(TC_ADDR_GS, TC_ADDR_SELF, TC_TYPE_HK_EPS, hkSeq, block, TC_EPS_TM_LEN,
                 out, cap, &n) != TC_OK)
    {
        return 0u;
    }
    hkSeq++;
    return n;
}

/* ---------------------------- task ------------------------------------ */

static void transmit(const uint8_t *buf, size_t n)
{
    if (comm_send(buf, n, TC_TX_TIMEOUT_MS) != COMM_OK)
    {
        stats.tx_errors++;
    }
}

static void tc_task(void *arg)
{
    (void)arg;
    uint8_t rx[COMM_MAX_PAYLOAD];
    uint8_t tx[TC_MAX_FRAME];
    uint32_t next_hk = now_ms() + TC_HK_PERIOD_MS;

    for (;;)
    {
        const uint32_t now = now_ms();
        uint32_t wait = TC_IDLE_WAIT_MS;
        if (hkEnabled)
        {
            const int32_t left = (int32_t)(next_hk - now);
            wait = (left > 0) ? (uint32_t)left : 0u;
        }

        size_t n = 0u;
        if (comm_receive(rx, sizeof rx, &n, NULL, wait) == COMM_OK)
        {
            const size_t r = tc_process(rx, n, tx, sizeof tx);
            if (r > 0u)
            {
                transmit(tx, r);
            }
        }

        if (hkEnabled && (int32_t)(now_ms() - next_hk) >= 0)
        {
            const size_t h = tc_build_hk(tx, sizeof tx);
            if (h > 0u)
            {
                transmit(tx, h);
                stats.hk_sent++;
            }
            next_hk += TC_HK_PERIOD_MS;
            if ((int32_t)(now_ms() - next_hk) >= 0)
            {
                next_hk = now_ms() + TC_HK_PERIOD_MS;   /* fell behind: restart the period */
            }
        }
        else if (!hkEnabled)
        {
            next_hk = now_ms() + TC_HK_PERIOD_MS;       /* first beacon one period after enabling */
        }
    }
}

bool tc_init(void)
{
    return xTaskCreate(tc_task, "tc", TC_TASK_STACK, NULL, TC_TASK_PRIORITY, NULL) == pdPASS;
}

void tc_set_hk_enabled(bool on)
{
    hkEnabled = on;
}

bool tc_hk_enabled(void)
{
    return hkEnabled;
}

void tc_get_stats(tc_stats_t *out)
{
    if (out != NULL)
    {
        taskENTER_CRITICAL();
        *out = stats;
        taskEXIT_CRITICAL();
    }
}
