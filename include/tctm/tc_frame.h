/**
 * @file tc_frame.h
 * @brief Ground <-> satellite packet format (telecommand / telemetry frames).
 *
 * One frame = one radio payload (the radio adds preamble, sync, length and its
 * own CRC; see radio_config.h). All multi-byte fields are BIG-endian.
 *
 *   offset  size  field
 *   0       1     dst      destination address
 *   1       1     src      source address
 *   2       1     type     command / reply type (TC_TYPE_*)
 *   3       2     seq      sequence number, chosen by the sender, echoed in the reply
 *   5       1     len      payload length N (0..TC_MAX_PAYLOAD)
 *   6       N     payload
 *   6+N     2     crc      CRC-16/CCITT-FALSE over bytes 0 .. 5+N
 *
 * Pure C, no FreeRTOS: also compiled by the host unit test (test/host/tc_frame_test.c).
 * Ground documentation: docs/GROUND_EPS_ICD.md (keep both in step).
 */
#ifndef TC_FRAME_H
#define TC_FRAME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "datapool.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- sizes ---- */
#define TC_HEADER_LEN     6u
#define TC_CRC_LEN        2u
#define TC_OVERHEAD       (TC_HEADER_LEN + TC_CRC_LEN)
#define TC_MAX_FRAME      63u                       /**< = radio payload limit */
#define TC_MAX_PAYLOAD    (TC_MAX_FRAME - TC_OVERHEAD) /**< 55 */

/* ---- addresses ---- */
#define TC_ADDR_SAT1      0x01u
#define TC_ADDR_SAT2      0x02u
#define TC_ADDR_GS        0x10u
#define TC_ADDR_SELF      TC_ADDR_SAT1              /**< this OBC */

/* ---- types: ground -> satellite ---- */
#define TC_TYPE_PING           0x01u  /**< payload: anything (0..55 B), echoed back */
#define TC_TYPE_EPS_GET_TM     0x10u  /**< payload: none */
#define TC_TYPE_EPS_SET_OUTPUT 0x11u  /**< payload: channel u8, state u8 (0 OFF, 1 ON) */

/* ---- types: satellite -> ground ---- */
#define TC_ACK_FLAG            0x80u  /**< reply type = request type | 0x80 */
#define TC_TYPE_NACK           0x7Fu  /**< payload: request type u8, error code u8 */
#define TC_TYPE_HK_EPS         0x20u  /**< unsolicited housekeeping beacon, payload = EPS TM */

/* ---- NACK error codes ---- */
#define TC_ERR_UNKNOWN_TYPE    0x01u
#define TC_ERR_BAD_LENGTH      0x02u
#define TC_ERR_BAD_ARG         0x03u  /**< channel out of range, state not 0/1 */
#define TC_ERR_PROTECTED       0x04u  /**< CH0 (OBC) OFF refused */
#define TC_ERR_BUSY            0x05u  /**< EPS command queue full */
#define TC_ERR_TIMEOUT         0x06u  /**< EPS did not execute the command in time */
#define TC_ERR_EPS_DOWN        0x07u  /**< EPS link is down */

/* ---- EPS telemetry block (payload of EPS_GET_TM reply and HK_EPS beacon) ---- */
#define TC_EPS_TM_VERSION      1u
#define TC_EPS_TM_LEN          52u

/** Decoded frame. payload points into the caller's buffer. */
typedef struct {
    uint8_t dst;
    uint8_t src;
    uint8_t type;
    uint16_t seq;
    uint8_t len;
    const uint8_t *payload;
} tc_frame_t;

typedef enum {
    TC_OK = 0,
    TC_ERR_ARG,        /**< NULL pointer */
    TC_ERR_SHORT,      /**< fewer than TC_OVERHEAD bytes */
    TC_ERR_LEN,        /**< len field does not match the frame size */
    TC_ERR_CRC,        /**< CRC mismatch */
    TC_ERR_TOO_LONG    /**< payload > TC_MAX_PAYLOAD or output buffer too small */
} tc_status_t;

/** Check and split a received frame. */
tc_status_t tc_parse(const uint8_t *buf, size_t n, tc_frame_t *out);

/** Build a frame into out (cap >= TC_OVERHEAD + len). */
tc_status_t tc_build(uint8_t dst, uint8_t src, uint8_t type, uint16_t seq,
                     const uint8_t *payload, uint8_t len,
                     uint8_t *out, size_t cap, size_t *out_len);

/**
 * Encode the EPS telemetry block (TC_EPS_TM_LEN bytes, layout in the ICD).
 * @param age_ms    time since the EPS record was written
 * @param uptime_s  OBC uptime
 */
tc_status_t tc_encode_eps_tm(const dp_eps_t *tm, uint32_t age_ms, uint32_t uptime_s,
                             uint8_t *out, size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* TC_FRAME_H */
