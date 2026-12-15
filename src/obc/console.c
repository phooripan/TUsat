/* console.c - debug UART command line. See console.h. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "comm.h"
#include "console.h"
#include "datapool.h"
#include "debug_log.h"
#include "eps_handler.h"
#include "tc_frame.h"
#include "tc_handler.h"
#include "main.h"
#include "FreeRTOS.h"
#include "stream_buffer.h"
#include "task.h"

#define CONSOLE_TASK_STACK    1024u  /* words: tc_process() copies dp_eps_t + printf */
#define CONSOLE_TASK_PRIORITY (tskIDLE_PRIORITY + 1)
#define CONSOLE_RX_BUFFER     64u
#define CONSOLE_LINE_MAX      200u   /* "tc" takes a 63-byte frame as hex */
#define CONSOLE_BEACON_MAX    60u    /* packets per "beacon" command */
#define CONSOLE_BEACON_GAP_MS 2000u
/* Bench diagnostics (eps raw / eps init). Set to 0 for flight builds. */
#define CONSOLE_DIAG_COMMANDS 1
#define CONSOLE_BOOT_REPORT_MS 1500u   /* wait for the first EPS cycles before the boot report */
#define CONSOLE_WATCH_COUNT    10u     /* menu 3: samples */
#define CONSOLE_WATCH_GAP_MS   1000u   /* menu 3: one sample per second */

/* Menu items 4/5 ask for a channel on the next line */
typedef enum { PENDING_NONE = 0, PENDING_SWITCH_ON, PENDING_SWITCH_OFF } pending_t;
static pending_t pending = PENDING_NONE;

static StreamBufferHandle_t rxStream;

static void cmd_menu(void)
{
    dbg_printf("\r\n========== TUSat OBC menu ==========\r\n");
    dbg_printf("  1  EPS report (once)\r\n");
    dbg_printf("  2  Output switches: ON/OFF state\r\n");
    dbg_printf("  3  Watch EPS: every 1 s, 10 times (any key stops)\r\n");
    dbg_printf("  4  Switch an output ON\r\n");
    dbg_printf("  5  Switch an output OFF\r\n");
    dbg_printf("  6  Radio + ground link counters\r\n");
    dbg_printf("  0  Show this menu    |  help = all typed commands\r\n");
    dbg_printf("Choose a number and press Enter:\r\n");
}

static void cmd_help(void)
{
    /* One call per line: dbg_printf() cuts output at DBG_LINE_MAX characters */
    dbg_printf("Commands:\r\n");
    dbg_printf("  help           this list\r\n");
    dbg_printf("  menu (or 0)    numbered menu\r\n");
    dbg_printf("  status         EPS telemetry from the datapool\r\n");
    dbg_printf("  eps on  <ch>   switch EPS output <ch> on  (0 OBC, 1 ADCS, 2 Payload, 3..5)\r\n");
    dbg_printf("  eps off <ch>   switch EPS output <ch> off (CH0 OBC is protected)\r\n");
#if CONSOLE_DIAG_COMMANDS
    dbg_printf("  eps init       send SENSOR_INIT (0xFE): EPS re-initializes its sensors\r\n");
    dbg_printf("  eps raw <cmd> [p]  read-only raw request, hex (01..04, FF), e.g. eps raw 01 03\r\n");
#endif
    dbg_printf("  tc <hex>       process a ground frame locally, print the reply (no TX)\r\n");
    dbg_printf("  hk on|off      HK_EPS beacon every 30 s on/off | hk now: send one now\r\n");
    dbg_printf("  tx <text>      RF: send one packet with <text> (max 63 chars)\r\n");
    dbg_printf("  beacon <n>     RF: send n numbered packets, 2 s apart (n <= 60)\r\n");
    dbg_printf("  carrier <ms>   RF: unmodulated carrier for <ms> (<= 5000)\r\n");
    dbg_printf("  rx             RF + ground link counters\r\n");
}

static void cmd_status(void)
{
    dp_eps_t tm;
    if (!datapool_read_eps(&tm))
    {
        dbg_printf("datapool not available\r\n");
        return;
    }
    eps_print_status(&tm);
    if (tm.last_cmd.done)
    {
        dbg_printf("  last command: CH%u %s, %s\r\n", (unsigned)tm.last_cmd.channel,
                   tm.last_cmd.requested_on ? "ON" : "OFF",
                   tm.last_cmd.confirmed ? "confirmed" : "NOT confirmed");
    }
}

/* "eps on 2" / "eps off 2": arg points at "on 2" or "off 2" */
static void cmd_eps(const char *arg)
{
    bool on;
    const char *num;

#if CONSOLE_DIAG_COMMANDS
    if (strcmp(arg, "init") == 0)
    {
        epsh_status_t r = eps_sensor_init();
        dbg_printf(r == EPSH_OK ? "queued: SENSOR_INIT (0xFE)\r\n" : "EPS busy or not running\r\n");
        return;
    }
    if (strncmp(arg, "raw ", 4) == 0)
    {
        char *end = NULL;
        unsigned long cmd = strtoul(arg + 4, &end, 16);
        unsigned long param = 0u;
        bool has_param = false;
        if (end != NULL && *end == ' ')
        {
            param = strtoul(end + 1, &end, 16);
            has_param = true;
        }
        if (end == NULL || *end != '\0' || cmd > 0xFFu || param > 0xFFu)
        {
            dbg_printf("usage: eps raw <cmd hex> [param hex]\r\n");
            return;
        }
        epsh_status_t r = eps_raw_request((uint8_t)cmd, has_param, (uint8_t)param);
        if (r != EPSH_OK)
        {
            dbg_printf("refused (%d): only read-only commands 01..04 and FF\r\n", (int)r);
        }
        return;
    }
#endif
    if (strncmp(arg, "on ", 3) == 0)        { on = true;  num = arg + 3; }
    else if (strncmp(arg, "off ", 4) == 0)  { on = false; num = arg + 4; }
    else                                    { dbg_printf("usage: eps on|off <0..5>\r\n"); return; }

    if (num[0] < '0' || num[0] > '9' || num[1] != '\0')
    {
        dbg_printf("usage: eps on|off <0..5>\r\n");
        return;
    }
    uint8_t ch = (uint8_t)(num[0] - '0');
    epsh_status_t r = eps_set_output(ch, on);
    switch (r)
    {
    case EPSH_OK:
        dbg_printf("queued: %s (CH%u) %s, result within 1 s\r\n",
                   eps_channel_name(ch), (unsigned)ch, on ? "ON" : "OFF");
        break;
    case EPSH_ERR_PROTECTED:
        dbg_printf("refused: CH0 powers the OBC itself\r\n");
        break;
    case EPSH_ERR_ARG:
        dbg_printf("channel must be 0..5\r\n");
        break;
    default:
        dbg_printf("EPS busy or not running (%d)\r\n", (int)r);
        break;
    }
}

/* ---------------------------- radio ----------------------------------- */

static bool parse_uint(const char *s, uint32_t max, uint32_t *out)
{
    char *end = NULL;
    unsigned long v = strtoul(s, &end, 10);
    if (s[0] < '0' || s[0] > '9' || end == NULL || *end != '\0' || v > max)
    {
        return false;
    }
    *out = (uint32_t)v;
    return true;
}

static void rf_send(const char *text)
{
    size_t len = strlen(text);
    comm_status_t r = comm_send((const uint8_t *)text, len, 1000u);
    comm_stats_t st;
    comm_get_stats(&st);
    if (r == COMM_OK)
    {
        dbg_printf("[rf] sent %u B \"%s\" (%lu ms on air)\r\n", (unsigned)len, text,
                   (unsigned long)st.last_tx_ms);
    }
    else
    {
        dbg_printf("[rf] send failed: status %d, radio error %d\r\n", (int)r,
                   (int)st.last_radio_error);
    }
}

static void cmd_tx(const char *text)
{
    if (text[0] == '\0' || strlen(text) > COMM_MAX_PAYLOAD)
    {
        dbg_printf("usage: tx <text, 1..63 chars>\r\n");
        return;
    }
    rf_send(text);
}

static void cmd_beacon(const char *arg)
{
    uint32_t n = 0u;
    if (!parse_uint(arg, CONSOLE_BEACON_MAX, &n) || n == 0u)
    {
        dbg_printf("usage: beacon <1..60>\r\n");
        return;
    }
    for (uint32_t i = 1u; i <= n; i++)
    {
        char text[32];
        (void)snprintf(text, sizeof text, "TUSAT BEACON %lu/%lu", (unsigned long)i,
                       (unsigned long)n);
        rf_send(text);
        if (i < n)
        {
            vTaskDelay(pdMS_TO_TICKS(CONSOLE_BEACON_GAP_MS));
        }
    }
}

static void cmd_carrier(const char *arg)
{
    uint32_t ms = 0u;
    if (!parse_uint(arg, COMM_MAX_CARRIER_MS, &ms) || ms == 0u)
    {
        dbg_printf("usage: carrier <1..5000 ms>\r\n");
        return;
    }
    comm_status_t r = comm_send_carrier(ms);
    dbg_printf("[rf] carrier %lu ms: %s\r\n", (unsigned long)ms, r == COMM_OK ? "done" : "FAILED");
}

/* Packets are consumed by the tc task: show counters only */
static void cmd_rx(void)
{
    comm_stats_t st;
    tc_stats_t tc;
    comm_get_stats(&st);
    tc_get_stats(&tc);
    dbg_printf("[rf] tx ok %lu err %lu | rx ok %lu crc %lu dropped %lu err %lu | last err %d\r\n",
               (unsigned long)st.tx_ok, (unsigned long)st.tx_error, (unsigned long)st.rx_ok,
               (unsigned long)st.rx_crc_error, (unsigned long)st.rx_dropped,
               (unsigned long)st.rx_error, (int)st.last_radio_error);
    dbg_printf("[tc] frames %lu, bad %lu, not ours %lu | ACK %lu, NACK %lu | "
               "hk sent %lu (%s), tx errors %lu\r\n",
               (unsigned long)tc.rx_frames, (unsigned long)tc.rx_bad,
               (unsigned long)tc.rx_not_ours, (unsigned long)tc.executed,
               (unsigned long)tc.nacked, (unsigned long)tc.hk_sent,
               tc_hk_enabled() ? "on" : "off", (unsigned long)tc.tx_errors);
}

/* ---------------------------- ground frames --------------------------- */

static int hex_nibble(char c)
{
    if (c >= '0' && c <= '9') { return c - '0'; }
    if (c >= 'a' && c <= 'f') { return c - 'a' + 10; }
    if (c >= 'A' && c <= 'F') { return c - 'A' + 10; }
    return -1;
}

/* "01 10 10 00 01 00 ab cd" or "0110100001..." -> bytes. Returns count, 0 on error. */
static size_t parse_hex(const char *s, uint8_t *out, size_t cap)
{
    size_t n = 0u;
    int hi = -1;
    for (size_t i = 0u; s[i] != '\0' && i < CONSOLE_LINE_MAX; i++)
    {
        if (s[i] == ' ')
        {
            continue;
        }
        const int v = hex_nibble(s[i]);
        if (v < 0)
        {
            return 0u;
        }
        if (hi < 0)
        {
            hi = v;
        }
        else
        {
            if (n >= cap)
            {
                return 0u;
            }
            out[n++] = (uint8_t)((hi << 4) | v);
            hi = -1;
        }
    }
    return (hi < 0) ? n : 0u;
}

/* 16 bytes per line keeps every line under the dbg_printf limit */
static void print_hex(const char *label, const uint8_t *b, size_t n)
{
    for (size_t off = 0u; off < n; off += 16u)
    {
        char line[64];
        size_t pos = 0u;
        for (size_t i = off; i < n && i < off + 16u; i++)
        {
            pos += (size_t)snprintf(&line[pos], sizeof line - pos, "%02X ", b[i]);
        }
        dbg_printf("%s%s\r\n", (off == 0u) ? label : "        ", line);
    }
}

static void cmd_tc(const char *arg)
{
    uint8_t rx[TC_MAX_FRAME];
    uint8_t reply[TC_MAX_FRAME];
    const size_t n = parse_hex(arg, rx, sizeof rx);
    if (n == 0u)
    {
        dbg_printf("usage: tc <frame as hex, max 63 bytes>\r\n");
        return;
    }
    tc_frame_t f;
    tc_status_t ps = tc_parse(rx, n, &f);
    if (ps != TC_OK)
    {
        dbg_printf("[tc] frame rejected: %s\r\n", ps == TC_ERR_CRC ? "CRC wrong" :
                   ps == TC_ERR_LEN ? "len field does not match" : "too short");
        return;
    }
    const size_t r = tc_process(rx, n, reply, sizeof reply);
    if (r == 0u)
    {
        dbg_printf("[tc] no reply (dst 0x%02X is not this OBC 0x%02X)\r\n", f.dst, TC_ADDR_SELF);
        return;
    }
    print_hex("reply : ", reply, r);
}

static void cmd_hk(const char *arg)
{
    if (strcmp(arg, "on") == 0)
    {
        tc_set_hk_enabled(true);
        dbg_printf("HK_EPS beacon ON (every %lu s)\r\n", (unsigned long)(TC_HK_PERIOD_MS / 1000u));
    }
    else if (strcmp(arg, "off") == 0)
    {
        tc_set_hk_enabled(false);
        dbg_printf("HK_EPS beacon OFF\r\n");
    }
    else if (strcmp(arg, "now") == 0)
    {
        uint8_t f[TC_MAX_FRAME];
        const size_t n = tc_build_hk(f, sizeof f);
        if (n == 0u)
        {
            dbg_printf("HK frame build failed\r\n");
            return;
        }
        print_hex("hk    : ", f, n);
        comm_status_t r = comm_send(f, n, 1000u);
        dbg_printf("[rf] HK_EPS %u B sent: %s\r\n", (unsigned)n, r == COMM_OK ? "ok" : "FAILED");
    }
    else
    {
        dbg_printf("usage: hk on|off|now\r\n");
    }
}

/* ---------------------------- menu ------------------------------------ */

static bool read_eps(dp_eps_t *tm)
{
    if (!datapool_read_eps(tm))
    {
        dbg_printf("datapool not available\r\n");
        return false;
    }
    return true;
}

/* newlib-nano printf has no %f: temperature as "27.4" or "--" */
static void fmt_temp(char *out, size_t cap, const dp_temp_t *t)
{
    if (!t->valid)
    {
        (void)snprintf(out, cap, "--");
        return;
    }
    int tenths = (int)(t->deg_c * 10.0f + ((t->deg_c >= 0.0f) ? 0.5f : -0.5f));
    int a = (tenths < 0) ? -tenths : tenths;
    (void)snprintf(out, cap, "%s%d.%d", (tenths < 0) ? "-" : "", a / 10, a % 10);
}

static const char *state_text(const dp_switch_t *s)
{
    return !s->valid ? "--" : (s->on ? "ON" : "OFF");
}

/* Menu 2 */
static void cmd_switches(void)
{
    dp_eps_t tm;
    if (!read_eps(&tm))
    {
        return;
    }
    dbg_printf("Output switches (state reported by the EPS, link %s):\r\n",
               tm.link_up ? "UP" : "DOWN");
    for (uint8_t ch = 0u; ch < DP_EPS_OUTPUTS; ch++)
    {
        dbg_printf("  CH%u %-8s : %s\r\n", (unsigned)ch, eps_channel_name(ch),
                   state_text(&tm.out_state[ch]));
    }
    if (tm.last_cmd.done)
    {
        dbg_printf("  last command: CH%u %s, %s\r\n", (unsigned)tm.last_cmd.channel,
                   tm.last_cmd.requested_on ? "ON" : "OFF",
                   tm.last_cmd.confirmed ? "confirmed" : "NOT confirmed");
    }
    dbg_printf("  uncommanded changes: %lu | power check: %s\r\n",
               (unsigned long)tm.uncommanded_changes,
               tm.power_mismatch ? "MISMATCH (an OFF output draws current)" : "ok");
}

/* One sample of menu 3: four lines, columns CH0..CH5 */
static void print_watch_sample(uint32_t n, const dp_eps_t *tm)
{
    char st[64], mv[64], ma[64];
    size_t ps = 0u, pv = 0u, pa = 0u;

    for (uint8_t ch = 0u; ch < DP_EPS_OUTPUTS; ch++)
    {
        const dp_vi_t *v = &tm->out_vi[ch];
        ps += (size_t)snprintf(&st[ps], sizeof st - ps, " %5s", state_text(&tm->out_state[ch]));
        if (v->valid)
        {
            pv += (size_t)snprintf(&mv[pv], sizeof mv - pv, " %5u", v->mv);
            pa += (size_t)snprintf(&ma[pa], sizeof ma - pa, " %5u", v->ma);
        }
        else
        {
            pv += (size_t)snprintf(&mv[pv], sizeof mv - pv, "    --");
            pa += (size_t)snprintf(&ma[pa], sizeof ma - pa, "    --");
        }
    }
    char t0[16], t1[16];
    fmt_temp(t0, sizeof t0, &tm->bat_temp[0]);
    fmt_temp(t1, sizeof t1, &tm->bat_temp[1]);

    dbg_printf("[%2lu/%lu] state  :%s   (link %s)\r\n", (unsigned long)n,
               (unsigned long)CONSOLE_WATCH_COUNT, st, tm->link_up ? "UP" : "DOWN");
    dbg_printf("        mA     :%s\r\n", ma);
    dbg_printf("        Vin mV :%s   (bus side, not the output)\r\n", mv);
    dbg_printf("        battery %u mV %d mA | temp %s / %s C%s\r\n",
               tm->battery.mv, (int)tm->battery.ma, t0, t1,
               tm->power_mismatch ? " | MISMATCH: an OFF output draws current" : "");
}

/* Menu 3: 10 samples, 1 s apart; a key press stops early */
static void cmd_watch(void)
{
    dbg_printf("Watching EPS every 1 s, %lu times. Press any key to stop.\r\n",
               (unsigned long)CONSOLE_WATCH_COUNT);
    dbg_printf("                  CH0   CH1   CH2   CH3   CH4   CH5\r\n");
    for (uint32_t n = 1u; n <= CONSOLE_WATCH_COUNT; n++)
    {
        dp_eps_t tm;
        if (!read_eps(&tm))
        {
            return;
        }
        print_watch_sample(n, &tm);
        if (n < CONSOLE_WATCH_COUNT)
        {
            uint8_t c = 0u;
            if (xStreamBufferReceive(rxStream, &c, 1u, pdMS_TO_TICKS(CONSOLE_WATCH_GAP_MS)) == 1u)
            {
                dbg_printf("stopped\r\n");
                return;
            }
        }
    }
    dbg_printf("done. Type 0 for the menu.\r\n");
}

/* Answer to "which channel?" after menu 4/5 */
static void menu_switch_answer(const char *line, bool on)
{
    char cmd[16];
    (void)snprintf(cmd, sizeof cmd, "%s %s", on ? "on" : "off", line);
    cmd_eps(cmd);
}

static void console_execute(const char *line)
{
    if (line[0] == '\0')
    {
        return;
    }
    if (pending != PENDING_NONE)
    {
        const bool on = (pending == PENDING_SWITCH_ON);
        pending = PENDING_NONE;
        menu_switch_answer(line, on);
        return;
    }
    if (strcmp(line, "1") == 0)               { cmd_status(); }
    else if (strcmp(line, "2") == 0)          { cmd_switches(); }
    else if (strcmp(line, "3") == 0)          { cmd_watch(); }
    else if (strcmp(line, "4") == 0)
    {
        pending = PENDING_SWITCH_ON;
        dbg_printf("Switch ON which channel? (0 OBC, 1 ADCS, 2 Payload, 3..5):\r\n");
    }
    else if (strcmp(line, "5") == 0)
    {
        pending = PENDING_SWITCH_OFF;
        dbg_printf("Switch OFF which channel? (1 ADCS, 2 Payload, 3..5; CH0 OBC is protected):\r\n");
    }
    else if (strcmp(line, "6") == 0)          { cmd_rx(); }
    else if (strncmp(line, "tc ", 3) == 0)    { cmd_tc(line + 3); }
    else if (strncmp(line, "hk ", 3) == 0)    { cmd_hk(line + 3); }
    else if (strcmp(line, "0") == 0 || strcmp(line, "menu") == 0) { cmd_menu(); }
    else if (strcmp(line, "help") == 0)       { cmd_help(); }
    else if (strcmp(line, "status") == 0)     { cmd_status(); }
    else if (strncmp(line, "eps ", 4) == 0)   { cmd_eps(line + 4); }
    else if (strncmp(line, "tx ", 3) == 0)    { cmd_tx(line + 3); }
    else if (strncmp(line, "beacon ", 7) == 0){ cmd_beacon(line + 7); }
    else if (strncmp(line, "carrier ", 8) == 0){ cmd_carrier(line + 8); }
    else if (strcmp(line, "rx") == 0)         { cmd_rx(); }
    else                                      { dbg_printf("unknown command, type: help\r\n"); }
}

/* Collect characters into a line; echo them; run the line on Enter. */
static void console_task(void *arg)
{
    (void)arg;
    char line[CONSOLE_LINE_MAX];
    size_t len = 0u;

    /* One report after start-up, then quiet until the operator asks */
    vTaskDelay(pdMS_TO_TICKS(CONSOLE_BOOT_REPORT_MS));
    dbg_printf("\r\n--- EPS report at start-up ---\r\n");
    cmd_status();
    cmd_menu();
    for (;;)
    {
        uint8_t c = 0u;
        if (xStreamBufferReceive(rxStream, &c, 1u, portMAX_DELAY) != 1u)
        {
            continue;
        }
        if (c == '\r' || c == '\n')
        {
            if (len > 0u)
            {
                line[len] = '\0';
                dbg_printf("\r\n");
                console_execute(line);
                len = 0u;
            }
        }
        else if ((c == 0x08u || c == 0x7Fu) && len > 0u)     /* backspace */
        {
            len--;
            dbg_printf("\b \b");
        }
        else if (c >= 0x20u && c < 0x7Fu && len < CONSOLE_LINE_MAX - 1u)
        {
            line[len++] = (char)c;
            dbg_printf("%c", (char)c);                      /* echo */
        }
    }
}

bool console_init(void)
{
    rxStream = xStreamBufferCreate(CONSOLE_RX_BUFFER, 1u);
    if (rxStream == NULL)
    {
        return false;
    }
    __HAL_UART_ENABLE_IT(&huart_debug, UART_IT_RXNE);
    HAL_NVIC_SetPriority(DEBUG_UART_IRQn, UART_RX_IRQ_PRIORITY, 0u);
    HAL_NVIC_EnableIRQ(DEBUG_UART_IRQn);
    return xTaskCreate(console_task, "console", CONSOLE_TASK_STACK, NULL,
                       CONSOLE_TASK_PRIORITY, NULL) == pdPASS;
}

void console_irq(void)
{
    BaseType_t woken = pdFALSE;
    uint32_t sr = DEBUG_UART->SR;

    if ((sr & (USART_SR_RXNE | USART_SR_ORE | USART_SR_NE | USART_SR_FE)) != 0u)
    {
        uint8_t b = (uint8_t)(DEBUG_UART->DR & 0xFFu);   /* SR then DR clears the flags */
        if ((sr & USART_SR_RXNE) != 0u)
        {
            (void)xStreamBufferSendFromISR(rxStream, &b, 1u, &woken);
        }
    }
    portYIELD_FROM_ISR(woken);
}
