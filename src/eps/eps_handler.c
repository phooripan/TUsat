/* eps_handler.c - EPS polling task. See eps_handler.h. */
#include <stdio.h>
#include <string.h>

#include "eps_handler.h"
#include "eps_uart.h"
#include "debug_log.h"
#include "tusat/eps_proto.h"
#include "tusat/kiss.h"
#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"

#define EPS_TASK_STACK        768u   /* words */
#define EPS_TASK_PRIORITY     (tskIDLE_PRIORITY + 2)
#define EPS_CMD_QUEUE_LEN     4u
#define EPS_SET_SETTLE_MS     20u    /* let the EPS switch before reading back */
#define EPS_RX_FRAME_MAX      32u
#define EPS_RX_BYTES_MAX      64u    /* bound on bytes examined per request */
#define EPS_DATA_MAX          8u
#define EPS_TRACE_FIRST_CYCLE 0      /* 1: print raw request/reply pairs in cycle 0 */

/* Reply format, measured on the real EPS (2026-12-15):
 *   C0 00 89 <data> C0          reply to every GET command
 *   C0 00 88 <data> C0          reply to SET_OUTPUT
 *   GET_OUTPUT  ch : data = state(1) channel(1)               -> 2 bytes
 *   GET_ADM1177 ch : data = mV(u16 LE) mA(u16 LE) channel(1)  -> 5 bytes
 *   GET_INA226  ch : data = mV(u16 LE) mA(s16 LE) channel(1)  -> 5 bytes
 *   GET_TEMP_BAT ch: data = float32 LE                        -> 4 bytes
 *   SET_OUTPUT  ch : data = new state(1) channel(1)           -> 2 bytes
 * tusat-fsw's eps_parse_response() expects the request CMD echoed, so the
 * reply is checked here instead; its decoders are reused unchanged. */
#define EPS_REPLY_CMD         0x89u
#define EPS_SET_REPLY_CMD     0x88u

/* INA226 channels seen on 2026-12-15 (not in the EPS docs). ch6 is NOT the output
 * bus: it read 0 mA while CH0+CH1 drew 456 mA. */
#define EPS_INA_CH6           6u     /* ~3.3 V, purpose unknown */
#define EPS_INA_CH_BAT        7u     /* battery (~4 V, negative current = discharging) */
/* ADM1177 current with the output OFF is 3..6 mA (sensor offset). Above this an
 * OFF output is still conducting. */
#define EPS_OFF_MAX_MA        20u
#define EPS_NO_CHANNEL_ECHO   0xFFu

typedef struct {
    uint8_t cmd;           /* expected CMD byte of the reply */
    size_t data_len;       /* exact data length (after CMD) */
    uint8_t echo_channel;  /* channel expected in the last byte, or EPS_NO_CHANNEL_ECHO */
} eps_reply_spec_t;

typedef enum { EPS_REQ_SET = 0, EPS_REQ_RAW } eps_req_kind_t;

typedef struct {
    eps_req_kind_t kind;
    uint8_t channel;       /* SET: output channel  | RAW: command byte */
    bool on;               /* SET: new state       | RAW: param present */
    uint8_t param;         /* RAW only */
} eps_cmd_req_t;

static QueueHandle_t cmdQueue;
static TaskHandle_t epsTask;
static uint8_t rxFrame[EPS_RX_FRAME_MAX];
static kiss_decoder_t decoder;
static dp_eps_t tm;                  /* working copy, owned by the eps task */

static const char *const channelNames[DP_EPS_OUTPUTS] = {
    "OBC", "ADCS", "Payload", "CH3", "CH4", "CH5"
};

const char *eps_channel_name(uint8_t channel)
{
    return (channel < DP_EPS_OUTPUTS) ? channelNames[channel] : "?";
}

/* ---------------------------- one request/reply ------------------------ */

static uint32_t now_ms(void)
{
    return (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
}

static void note_latency(uint32_t ms)
{
    tm.last_latency_ms = (uint16_t)ms;
    if (ms > tm.max_latency_ms)
    {
        tm.max_latency_ms = (uint16_t)ms;
    }
}

/* Check a decoded KISS frame (type byte first) against the expected reply.
 * Returns 1 = match (data/len set, channel echo stripped), 0 = not for us, -1 = malformed. */
static int eps_match_reply(const uint8_t *frame, size_t len, const eps_reply_spec_t *spec,
                           const uint8_t **data, size_t *data_len)
{
    if (len < 2u || frame[0] != EPS_KISS_TYPE)
    {
        return -1;
    }
    if (frame[1] != spec->cmd)
    {
        return 0;
    }
    size_t dl = len - 2u;
    if (dl != spec->data_len)
    {
        return 0;
    }
    if (spec->echo_channel != EPS_NO_CHANNEL_ECHO)
    {
        if (frame[len - 1u] != spec->echo_channel)
        {
            return 0;
        }
        dl--;                                   /* strip the channel echo */
    }
    *data = &frame[2];
    *data_len = dl;
    return 1;
}

/* Feed received bytes to the KISS decoder until the expected reply arrives.
 * Returns true and copies the reply data on success. */
static bool eps_wait_reply(const eps_reply_spec_t *spec, uint32_t start,
                           uint8_t *data, size_t cap, size_t *data_len)
{
    for (uint32_t i = 0u; i < EPS_RX_BYTES_MAX; i++)
    {
        uint32_t elapsed = now_ms() - start;
        uint8_t b = 0u;
        bool ready = false;

        if (elapsed >= EPS_REPLY_TIMEOUT_MS ||
            !eps_uart_read(&b, EPS_REPLY_TIMEOUT_MS - elapsed))
        {
            break;
        }
        if (tm.raw_reply_len < sizeof tm.raw_reply)
        {
            tm.raw_reply[tm.raw_reply_len++] = b;     /* diagnostic copy */
        }
        if (kiss_decoder_push(&decoder, b, &ready) != KISS_OK)
        {
            tm.bad_frames++;
            continue;
        }
        if (!ready || decoder.len == 0u)
        {
            continue;                               /* frame not complete / empty */
        }

        const uint8_t *d = NULL;
        size_t dl = 0u;
        int m = eps_match_reply(decoder.buf, decoder.len, spec, &d, &dl);
        if (m == 0)
        {
            tm.mismatched++;
            continue;                               /* stale reply to an older request */
        }
        if (m < 0 || dl > cap)
        {
            tm.bad_frames++;
            return false;
        }
        memcpy(data, d, dl);
        *data_len = dl;
        tm.replies++;
        note_latency(now_ms() - start);
        return true;
    }
    tm.timeouts++;
    return false;
}

/* Send a prepared request frame and wait for its reply. */
static bool eps_request(const uint8_t *req, size_t req_len, const eps_reply_spec_t *spec,
                        uint8_t *data, size_t cap, size_t *data_len)
{
    eps_uart_flush();
    kiss_decoder_init(&decoder, rxFrame, sizeof rxFrame);
    tm.requests++;
    tm.raw_reply_len = 0u;

    const uint32_t start = now_ms();
    if (!eps_uart_send(req, req_len))
    {
        tm.timeouts++;
        return false;
    }
    bool ok = eps_wait_reply(spec, start, data, cap, data_len);
#if EPS_TRACE_FIRST_CYCLE
    if (tm.cycles == 0u)                    /* TEMPORARY: protocol investigation */
    {
        char line[96];
        size_t pos = 0u;
        for (size_t i = 0u; i < req_len; i++)
        {
            pos += (size_t)snprintf(&line[pos], sizeof line - pos, "%02X ", req[i]);
        }
        pos += (size_t)snprintf(&line[pos], sizeof line - pos, "-> ");
        for (uint8_t i = 0u; i < tm.raw_reply_len && pos < sizeof line - 4u; i++)
        {
            pos += (size_t)snprintf(&line[pos], sizeof line - pos, "%02X ", tm.raw_reply[i]);
        }
        dbg_printf("[eps-trace] %s\r\n", line);
    }
#endif
    return ok;
}

/* ---------------------------- telemetry ------------------------------- */

static void eps_read_output_vi(uint8_t ch)
{
    uint8_t req[EPS_MAX_FRAME], data[EPS_DATA_MAX];
    size_t req_len = 0u, len = 0u;
    eps_vi_t vi = {0u, 0u};
    const eps_reply_spec_t spec = { EPS_REPLY_CMD, 5u, ch };

    tm.out_vi[ch].valid =
        eps_build_get_adm1177(ch, req, sizeof req, &req_len) == EPS_OK &&
        eps_request(req, req_len, &spec, data, sizeof data, &len) &&
        eps_decode_vi(data, len, &vi) == EPS_OK;
    if (tm.out_vi[ch].valid)
    {
        tm.out_vi[ch].mv = vi.mv;
        tm.out_vi[ch].ma = vi.ma;
    }
}

static bool eps_read_output_state(uint8_t ch)
{
    uint8_t req[EPS_MAX_FRAME], data[EPS_DATA_MAX];
    size_t req_len = 0u, len = 0u;
    bool on = false;
    const eps_reply_spec_t spec = { EPS_REPLY_CMD, 2u, ch };

    tm.out_state[ch].valid =
        eps_build_get_output(ch, req, sizeof req, &req_len) == EPS_OK &&
        eps_request(req, req_len, &spec, data, sizeof data, &len) &&
        eps_decode_output_state(data, len, &on) == EPS_OK;
    if (tm.out_state[ch].valid)
    {
        tm.out_state[ch].on = on;
    }
    return tm.out_state[ch].valid;
}

static void eps_read_bat_temp(uint8_t ch)
{
    uint8_t req[EPS_MAX_FRAME], data[EPS_DATA_MAX];
    size_t req_len = 0u, len = 0u;
    float t = 0.0f;
    const eps_reply_spec_t spec = { EPS_REPLY_CMD, 4u, EPS_NO_CHANNEL_ECHO };

    tm.bat_temp[ch].valid =
        eps_build_get_temp_bat(ch, req, sizeof req, &req_len) == EPS_OK &&
        eps_request(req, req_len, &spec, data, sizeof data, &len) &&
        eps_decode_temperature(data, len, &t) == EPS_OK;
    if (tm.bat_temp[ch].valid)
    {
        tm.bat_temp[ch].deg_c = t;
    }
}

/* INA226 reply data: mV u16 LE, mA s16 LE, channel echo (5 bytes) */
static void eps_read_ina226(uint8_t ch, dp_vi_signed_t *out)
{
    uint8_t req[EPS_MAX_FRAME], data[EPS_DATA_MAX];
    size_t req_len = 0u, len = 0u;
    const eps_reply_spec_t spec = { EPS_REPLY_CMD, 5u, ch };

    out->valid =
        eps_build_get_ina226(ch, req, sizeof req, &req_len) == EPS_OK &&
        eps_request(req, req_len, &spec, data, sizeof data, &len) &&
        len >= 4u;
    if (out->valid)
    {
        out->mv = (uint16_t)((uint16_t)data[0] | ((uint16_t)data[1] << 8));
        out->ma = (int16_t)((uint16_t)data[2] | ((uint16_t)data[3] << 8));
    }
}

/* Read every output state; log changes that the OBC did not command.
 * Commanded changes were already read back by eps_execute_set() this cycle. */
static void eps_poll_states(void)
{
    for (uint8_t ch = 0u; ch < DP_EPS_OUTPUTS; ch++)
    {
        const dp_switch_t before = tm.out_state[ch];
        if (eps_read_output_state(ch) && before.valid && before.on != tm.out_state[ch].on)
        {
            tm.uncommanded_changes++;
            dbg_printf("[eps] WARNING: %s (CH%u) changed to %s without an OBC command\r\n",
                       eps_channel_name(ch), (unsigned)ch, tm.out_state[ch].on ? "ON" : "OFF");
        }
    }
}

/* EPS says an output is OFF, but current still flows through its switch.
 * (ON with ~0 mA proves nothing: the output may simply have no load.)
 * Logged when the condition starts or ends. */
static void eps_check_power(void)
{
    bool mismatch = false;
    uint8_t bad_ch = 0u;
    for (uint8_t ch = 0u; ch < DP_EPS_OUTPUTS; ch++)
    {
        const bool off = tm.out_state[ch].valid && !tm.out_state[ch].on;
        if (!mismatch && off && tm.out_vi[ch].valid && tm.out_vi[ch].ma > EPS_OFF_MAX_MA)
        {
            mismatch = true;
            bad_ch = ch;
        }
    }
    if (mismatch != tm.power_mismatch)
    {
        if (mismatch)
        {
            dbg_printf("[eps] WARNING: %s (CH%u) reports OFF but %u mA flows through it\r\n",
                       eps_channel_name(bad_ch), (unsigned)bad_ch, tm.out_vi[bad_ch].ma);
        }
        else
        {
            dbg_printf("[eps] power check ok again: no current through OFF outputs\r\n");
        }
    }
    tm.power_mismatch = mismatch;
}

static void eps_poll_all(void)
{
    eps_poll_states();
    for (uint8_t ch = 0u; ch < DP_EPS_OUTPUTS; ch++)
    {
        eps_read_output_vi(ch);
    }
    for (uint8_t ch = 0u; ch < DP_EPS_BAT_TEMPS; ch++)
    {
        eps_read_bat_temp(ch);
    }
    eps_read_ina226(EPS_INA_CH6, &tm.ina_ch6);
    eps_read_ina226(EPS_INA_CH_BAT, &tm.battery);
    eps_check_power();
}

/* ---------------------------- commands -------------------------------- */

/* DIAGNOSTIC (console "eps raw" / "eps init"): send a frame, then log it with every
 * byte that arrives until the line is quiet for EPS_SET_SETTLE_MS. */
static void eps_send_and_log(const char *label, const uint8_t *req, size_t req_len)
{
    char line[160];
    size_t pos = (size_t)snprintf(line, sizeof line, "[eps] %s req:", label);

    eps_uart_flush();
    if (!eps_uart_send(req, req_len))
    {
        dbg_printf("[eps] %s: UART send failed\r\n", label);
        return;
    }
    tm.requests++;
    for (size_t i = 0u; i < req_len && pos < sizeof line - 4u; i++)
    {
        pos += (size_t)snprintf(&line[pos], sizeof line - pos, " %02X", req[i]);
    }
    pos += (size_t)snprintf(&line[pos], sizeof line - pos, " | reply:");
    uint8_t b = 0u;
    for (uint32_t i = 0u; i < 40u && eps_uart_read(&b, EPS_SET_SETTLE_MS); i++)
    {
        if (pos < sizeof line - 4u)
        {
            pos += (size_t)snprintf(&line[pos], sizeof line - pos, " %02X", b);
        }
    }
    dbg_printf("%s\r\n", line);
}

static void eps_execute_set(const eps_cmd_req_t *c)
{
    uint8_t req[EPS_MAX_FRAME];
    size_t req_len = 0u;

    tm.last_cmd.channel      = c->channel;
    tm.last_cmd.requested_on = c->on;
    tm.last_cmd.done         = true;
    tm.last_cmd.confirmed    = false;
    tm.last_cmd.tick_ms      = now_ms();

    bool acked = false;
    if (eps_build_set_output(c->channel, c->on, req, sizeof req, &req_len) == EPS_OK)
    {
        uint8_t data[EPS_DATA_MAX];
        size_t len = 0u;
        const eps_reply_spec_t spec = { EPS_SET_REPLY_CMD, 2u, c->channel };
        acked = eps_request(req, req_len, &spec, data, sizeof data, &len) &&
                len >= 1u && data[0] == (c->on ? 1u : 0u);
        vTaskDelay(pdMS_TO_TICKS(EPS_SET_SETTLE_MS));
        /* The read-back decides: it is what the EPS reports afterwards */
        tm.last_cmd.confirmed = eps_read_output_state(c->channel) &&
                                (tm.out_state[c->channel].on == c->on);
    }
    dbg_printf("[eps] SET %s (CH%u) %s -> %s%s\r\n", eps_channel_name(c->channel),
               (unsigned)c->channel, c->on ? "ON" : "OFF",
               tm.last_cmd.confirmed ? "confirmed by read-back" : "NOT confirmed",
               acked ? "" : " (no valid SET reply)");
}

static void eps_execute_raw(const eps_cmd_req_t *c)
{
    uint8_t payload[2] = { c->channel, c->param };
    uint8_t req[EPS_MAX_FRAME];
    size_t req_len = 0u;

    if (kiss_encode(EPS_KISS_TYPE, payload, c->on ? 2u : 1u, req, sizeof req, &req_len) == KISS_OK)
    {
        eps_send_and_log("RAW", req, req_len);
    }
}

static void eps_execute(const eps_cmd_req_t *c)
{
    if (c->kind == EPS_REQ_RAW)
    {
        eps_execute_raw(c);
    }
    else
    {
        eps_execute_set(c);
    }
}

/* ---------------------------- task ------------------------------------ */

static void eps_update_link(uint32_t replies_before, uint32_t *failed_cycles)
{
    bool was_up = tm.link_up;

    *failed_cycles = (tm.replies == replies_before) ? (*failed_cycles + 1u) : 0u;
    tm.link_up = (*failed_cycles < EPS_LINK_DOWN_CYCLES);
    if (tm.link_up != was_up)
    {
        dbg_printf("[eps] link %s\r\n", tm.link_up ? "UP (EPS answering)"
                                                   : "DOWN (no reply for 3 cycles)");
    }
}

static void eps_task(void *arg)
{
    (void)arg;
    uint32_t failed_cycles = 0u;
    TickType_t last_wake = xTaskGetTickCount();

    tm.link_up = true;                       /* assume up until proven otherwise */
    for (;;)
    {
        const uint32_t start = now_ms();
        const uint32_t replies_before = tm.replies;
        eps_cmd_req_t c;

        for (uint32_t i = 0u; i < EPS_CMD_QUEUE_LEN && xQueueReceive(cmdQueue, &c, 0) == pdTRUE; i++)
        {
            eps_execute(&c);
        }
        if (tm.link_up)
        {
            eps_poll_all();
        }
        else
        {
            (void)eps_read_output_state(EPS_CH_OBC);   /* one probe while down */
        }
        eps_update_link(replies_before, &failed_cycles);

        tm.cycles++;
        tm.cycle_ms      = (uint16_t)(now_ms() - start);
        tm.uart_overruns = eps_uart_overruns();
        tm.uart_rx_bytes = eps_uart_rx_bytes();
        tm.updated_ms    = now_ms();
        datapool_write_eps(&tm);
        /* No periodic print: the console shows reports on request (menu 1..3). */
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(EPS_PERIOD_MS));
    }
}

bool eps_handler_init(void)
{
    cmdQueue = xQueueCreate(EPS_CMD_QUEUE_LEN, sizeof(eps_cmd_req_t));
    if (cmdQueue == NULL || !eps_uart_init())
    {
        return false;
    }
    return xTaskCreate(eps_task, "eps", EPS_TASK_STACK, NULL,
                       EPS_TASK_PRIORITY, &epsTask) == pdPASS;
}

epsh_status_t eps_set_output(uint8_t channel, bool on)
{
    if (cmdQueue == NULL)
    {
        return EPSH_ERR_NOT_INIT;
    }
    if (channel >= DP_EPS_OUTPUTS)
    {
        return EPSH_ERR_ARG;
    }
    if (channel == EPS_CH_OBC && !on)
    {
        return EPSH_ERR_PROTECTED;
    }
    eps_cmd_req_t c = { EPS_REQ_SET, channel, on, 0u };
    return (xQueueSend(cmdQueue, &c, 0) == pdTRUE) ? EPSH_OK : EPSH_ERR_BUSY;
}

epsh_status_t eps_raw_request(uint8_t cmd, bool has_param, uint8_t param)
{
    if (cmdQueue == NULL)
    {
        return EPSH_ERR_NOT_INIT;
    }
    /* Read-only commands only: SET_OUTPUT and SENSOR_INIT change the EPS. */
    const bool read_only = (cmd >= (uint8_t)EPS_GET_INA226 && cmd <= (uint8_t)EPS_GET_TEMP_BAT) ||
                           cmd == (uint8_t)EPS_GET_PARAM;
    if (!read_only)
    {
        return EPSH_ERR_PROTECTED;
    }
    eps_cmd_req_t c = { EPS_REQ_RAW, cmd, has_param, param };
    return (xQueueSend(cmdQueue, &c, 0) == pdTRUE) ? EPSH_OK : EPSH_ERR_BUSY;
}

epsh_status_t eps_sensor_init(void)
{
    if (cmdQueue == NULL)
    {
        return EPSH_ERR_NOT_INIT;
    }
    eps_cmd_req_t c = { EPS_REQ_RAW, (uint8_t)EPS_SENSOR_INIT, false, 0u };
    return (xQueueSend(cmdQueue, &c, 0) == pdTRUE) ? EPSH_OK : EPSH_ERR_BUSY;
}

/* ---------------------------- report ---------------------------------- */

/* newlib-nano printf has no %f: print tenths with integers */
static void print_temp(unsigned i, const dp_temp_t *t)
{
    if (!t->valid)
    {
        dbg_printf("  Battery temp %u : --\r\n", i);
        return;
    }
    int tenths = (int)(t->deg_c * 10.0f + ((t->deg_c >= 0.0f) ? 0.5f : -0.5f));
    dbg_printf("  Battery temp %u : %s%d.%d C\r\n", i, (tenths < 0) ? "-" : "",
               (tenths < 0 ? -tenths : tenths) / 10, (tenths < 0 ? -tenths : tenths) % 10);
}

void eps_print_status(const dp_eps_t *t)
{
    if (t == NULL)
    {
        return;
    }
    dbg_printf("[eps] cycle %lu | link %s | req %lu, replies %lu, timeouts %lu, bad %lu | "
               "rx bytes %lu, overruns %lu | latency %u ms (max %u) | cycle %u ms\r\n",
               (unsigned long)t->cycles, t->link_up ? "UP" : "DOWN",
               (unsigned long)t->requests, (unsigned long)t->replies,
               (unsigned long)t->timeouts, (unsigned long)t->bad_frames,
               (unsigned long)t->uart_rx_bytes, (unsigned long)t->uart_overruns,
               t->last_latency_ms, t->max_latency_ms, t->cycle_ms);
    char hex[3u * sizeof t->raw_reply + 1u];
    size_t pos = 0u;
    for (uint8_t i = 0u; i < t->raw_reply_len && i < sizeof t->raw_reply; i++)
    {
        pos += (size_t)snprintf(&hex[pos], sizeof hex - pos, "%02X ", t->raw_reply[i]);
    }
    hex[pos] = '\0';
    dbg_printf("  mismatched replies %lu | last raw reply (%u B): %s\r\n",
               (unsigned long)t->mismatched, (unsigned)t->raw_reply_len, hex);
    dbg_printf("  output       : state | Vin (bus side, not output) | current\r\n");
    for (uint8_t ch = 0u; ch < DP_EPS_OUTPUTS; ch++)
    {
        const dp_switch_t *s = &t->out_state[ch];
        const dp_vi_t *v = &t->out_vi[ch];
        dbg_printf("  CH%u %-8s : %-3s   | %5u mV                   | %5u mA%s\r\n", (unsigned)ch,
                   eps_channel_name(ch), !s->valid ? "--" : (s->on ? "ON" : "OFF"),
                   v->mv, v->ma, v->valid ? "" : "  (no data)");
    }
    for (unsigned i = 0u; i < DP_EPS_BAT_TEMPS; i++)
    {
        print_temp(i, &t->bat_temp[i]);
    }
    if (t->ina_ch6.valid)
    {
        dbg_printf("  INA ch6 (unknown): %5u mV %6d mA\r\n", t->ina_ch6.mv, (int)t->ina_ch6.ma);
    }
    else
    {
        dbg_printf("  INA ch6 (unknown): --\r\n");
    }
    if (t->battery.valid)
    {
        dbg_printf("  Battery (INA ch7): %5u mV %6d mA%s\r\n", t->battery.mv, (int)t->battery.ma,
                   t->battery.ma < 0 ? "  (discharging)" : "");
    }
    else
    {
        dbg_printf("  Battery (INA ch7): --\r\n");
    }
    dbg_printf("  checks: power %s | uncommanded state changes %lu\r\n",
               t->power_mismatch ? "MISMATCH (an OFF output still draws current)" : "ok",
               (unsigned long)t->uncommanded_changes);
}
