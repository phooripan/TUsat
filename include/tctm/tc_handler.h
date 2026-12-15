/**
 * @file tc_handler.h
 * @brief Ground command handler: executes telecommands received by radio and
 *        sends the EPS housekeeping beacon.
 *
 * The "tc" task
 *   - takes every packet from comm_receive(), checks it (tc_parse) and, if it
 *     is addressed to this OBC, executes it and transmits the reply,
 *   - transmits an HK_EPS beacon every TC_HK_PERIOD_MS (can be switched off).
 *
 * Packet format, commands and telemetry layout: tc_frame.h and
 * docs/GROUND_EPS_ICD.md.
 *
 * ⚠ With the beacon enabled the OBC transmits on its own: keep the antenna or
 *   a 50 ohm dummy load connected whenever the board is powered.
 */
#ifndef TC_HANDLER_H
#define TC_HANDLER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TC_HK_PERIOD_MS        30000u  /**< HK_EPS beacon period */
#define TC_HK_DEFAULT_ON       true    /**< beacon state after reset */
#define TC_SET_WAIT_MS         2500u   /**< max wait for the EPS to execute a switch command */

/** Counters since start-up. */
typedef struct {
    uint32_t rx_frames;    /**< packets taken from the radio */
    uint32_t rx_bad;       /**< failed tc_parse (length / CRC) */
    uint32_t rx_not_ours;  /**< valid, but dst != this OBC */
    uint32_t executed;     /**< commands answered with an ACK */
    uint32_t nacked;       /**< commands answered with a NACK */
    uint32_t tx_errors;    /**< replies / beacons the radio failed to send */
    uint32_t hk_sent;      /**< HK_EPS beacons sent */
} tc_stats_t;

/** Create the "tc" task. Call after comm_init() succeeded, before the scheduler. */
bool tc_init(void);

/**
 * Process one received frame and build the reply (no radio involved).
 * Used by the tc task and by the console "tc <hex>" bench test.
 * May block up to TC_SET_WAIT_MS (EPS switch command). Thread-safe.
 * @return reply length in bytes, 0 = no reply (frame invalid or not for us)
 */
size_t tc_process(const uint8_t *rx, size_t n, uint8_t *reply, size_t cap);

/** Build the HK_EPS beacon frame. Returns its length, 0 on error. */
size_t tc_build_hk(uint8_t *out, size_t cap);

void tc_set_hk_enabled(bool on);
bool tc_hk_enabled(void);
void tc_get_stats(tc_stats_t *out);

#ifdef __cplusplus
}
#endif

#endif /* TC_HANDLER_H */
