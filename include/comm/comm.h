/**
 * @file comm.h
 * @brief Send and receive radio packets through the transponder (RFM98PW / SX1278).
 *
 * One FreeRTOS task ("comm") owns the radio. It listens all the time and
 * switches to transmit only while comm_send() is sending (half-duplex).
 *
 *   comm_send()    -> copies the packet, wakes the comm task, waits until it is on air
 *   DIO0 interrupt -> wakes the comm task, which reads the packet into a queue
 *   comm_receive() -> takes the next packet from that queue
 *
 * Packets are raw radio payloads (1..RADIO_MAX_PAYLOAD = 63 bytes). The
 * radio adds preamble, sync word, length and CRC itself (see radio_config.h).
 * Commands (step 4) are built on top of these functions.
 */
#ifndef COMM_H
#define COMM_H

#include <stddef.h>
#include <stdint.h>

#include "radio_config.h"

#ifdef __cplusplus
extern "C" {
#endif

#define COMM_MAX_PAYLOAD  RADIO_MAX_PAYLOAD  /**< 63 bytes */
#define COMM_RX_QUEUE_LEN 4u                 /**< Packets waiting for comm_receive() */

typedef enum {
    COMM_OK = 0,
    COMM_ERR_ARG,       /**< NULL pointer or zero length */
    COMM_ERR_TOO_LONG,  /**< More than COMM_MAX_PAYLOAD bytes */
    COMM_ERR_NOT_INIT,  /**< comm_init() not called or failed */
    COMM_ERR_TIMEOUT,   /**< Nothing received / radio busy until the timeout */
    COMM_ERR_RADIO      /**< RadioLib reported an error (see comm_stats_t) */
} comm_status_t;

/** Signal quality of a received packet. */
typedef struct {
    float rssi_dbm;          /**< Received signal strength */
    int32_t freq_error_hz;   /**< Frequency offset estimate */
    uint32_t rx_tick_ms;     /**< FreeRTOS tick when the packet was read */
} comm_rx_info_t;

/** Counters since start-up (read with comm_get_stats). */
typedef struct {
    uint32_t tx_ok;
    uint32_t tx_error;
    uint32_t rx_ok;
    uint32_t rx_crc_error;   /**< Packet arrived damaged: radio CRC failed */
    uint32_t rx_dropped;     /**< Receive queue full: nobody called comm_receive() */
    uint32_t rx_error;       /**< Other RadioLib errors while reading */
    int16_t last_radio_error;
    uint32_t last_tx_ms;     /**< Measured duration of the last transmission */
} comm_stats_t;

/**
 * Create the comm task and its queues, and put the radio into receive mode.
 * Call once, after radio_init() succeeded and BEFORE vTaskStartScheduler().
 */
comm_status_t comm_init(void);

/**
 * Transmit one packet and wait until it has left the antenna.
 * Thread-safe: callers are served one at a time.
 * @param timeout_ms how long to wait if another task is sending.
 */
comm_status_t comm_send(const uint8_t *data, size_t len, uint32_t timeout_ms);

/**
 * Wait for the next received packet (CRC already checked by the radio).
 * @param buf     receives the payload; cap should be >= COMM_MAX_PAYLOAD
 * @param len     number of payload bytes written to buf
 * @param info    signal quality, may be NULL
 */
comm_status_t comm_receive(uint8_t *buf, size_t cap, size_t *len,
                           comm_rx_info_t *info, uint32_t timeout_ms);

/**
 * DIAGNOSTIC: transmit an unmodulated carrier for duration_ms (max 5000 ms),
 * then return to receive. Blocks until done. Use it to find the signal on a
 * ground-station waterfall.
 */
comm_status_t comm_send_carrier(uint32_t duration_ms);

#define COMM_MAX_CARRIER_MS 5000u

/** Copy the statistics counters. */
void comm_get_stats(comm_stats_t *out);

/** Called from the DIO0 (PF2) EXTI interrupt. Do not call from tasks. */
void comm_on_dio0_from_isr(void);

#ifdef __cplusplus
}
#endif

#endif /* COMM_H */
