/**
 * @file eps_handler.h
 * @brief EPS hardware handler: a FreeRTOS task that talks to the EPS every 1 s.
 *
 * Each cycle the "eps" task
 *   1. executes queued output commands (eps_set_output) and confirms them by read-back,
 *   2. polls telemetry: ON/OFF state and ADM1177 V/I of outputs CH0..CH5
 *      (V = switch input side, not the output), battery temperatures 0..1,
 *      INA226 ch6 (unidentified) and ch7 (battery),
 *   3. writes everything to the datapool (datapool_read_eps() to read it).
 * After EPS_LINK_DOWN_CYCLES cycles without any reply the link is marked down;
 * the task then sends one probe request per cycle until the EPS answers again.
 *
 * Protocol: tusat-fsw libs/common (kiss.c + eps_proto.c), KISS over UART8.
 * INA226 ch0..5 (solar inputs) are not polled yet.
 */
#ifndef EPS_HANDLER_H
#define EPS_HANDLER_H

#include <stdbool.h>
#include <stdint.h>

#include "datapool.h"

#ifdef __cplusplus
extern "C" {
#endif

#define EPS_PERIOD_MS          1000u
#define EPS_REPLY_TIMEOUT_MS   60u   /**< Per request; the example sketch allows 100 ms in total */
#define EPS_LINK_DOWN_CYCLES   3u

#define EPS_CH_OBC      0u
#define EPS_CH_ADCS     1u
#define EPS_CH_PAYLOAD  2u

typedef enum {
    EPSH_OK = 0,
    EPSH_ERR_ARG,        /**< Channel out of range */
    EPSH_ERR_PROTECTED,  /**< Refused: switching CH0 (OBC) off would cut the OBC's own power */
    EPSH_ERR_BUSY,       /**< Command queue full, try again */
    EPSH_ERR_NOT_INIT
} epsh_status_t;

/** Start UART8 and create the "eps" task. Call before vTaskStartScheduler(). */
bool eps_handler_init(void);

/**
 * Queue an output switch command. Returns immediately; the eps task executes
 * it at the start of its next cycle (within 1 s) and confirms it by read-back.
 * Result: datapool_read_eps() -> last_cmd, and a line on the debug UART.
 */
epsh_status_t eps_set_output(uint8_t channel, bool on);

/**
 * DIAGNOSTIC: queue one read-only request (CMD 0x01..0x04 or 0xFF) and print the
 * raw request and reply bytes on the debug UART. Other commands are refused.
 */
epsh_status_t eps_raw_request(uint8_t cmd, bool has_param, uint8_t param);

/**
 * Send EPS_SENSOR_INIT (0xFE, "re-initialize all sensors") once and print the raw
 * reply. Effect on the EPS beyond the sensors is undocumented: operator command only.
 */
epsh_status_t eps_sensor_init(void);

/** "OBC", "ADCS", "Payload", "CH3" ... */
const char *eps_channel_name(uint8_t channel);

/** Print a full EPS report from a datapool record to the debug UART. */
void eps_print_status(const dp_eps_t *tm);

#ifdef __cplusplus
}
#endif

#endif /* EPS_HANDLER_H */
