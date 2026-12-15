/**
 * @file radio.h
 * @brief C interface to the RFM98PW (SX1278) radio, implemented with RadioLib.
 *
 * RadioLib is C++; this header keeps the rest of the firmware in C.
 * Link parameters are in radio_config.h.
 */
#ifndef RADIO_H
#define RADIO_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Reset the radio and configure it with the TUSat link parameters
 * (FSK, 433.5 MHz, 9600 bps, +/-4.8 kHz, 8-byte sync word, CRC on).
 * Leaves the radio in standby: nothing is transmitted.
 * radio_hw_init() must have succeeded first.
 * @return 0 (RADIOLIB_ERR_NONE) or a negative RadioLib error code.
 */
int16_t radio_init(void);

/**
 * Read the configuration registers back from the SX1278, print each one
 * against its expected value, and return the number of mismatches (0 = all good).
 */
int radio_verify_config(void);

/* ---- Packet primitives, used ONLY by the comm task (comm.c) ----------------
 * They return immediately; completion is signalled by DIO0 going high:
 *   receive : DIO0 = PayloadReady (a packet is in the FIFO)
 *   transmit: DIO0 = PacketSent                                              */

/** Enter continuous receive mode. */
int16_t radio_start_receive(void);

/**
 * Read the packet that raised DIO0 in receive mode.
 * @param len           bytes copied to buf (<= cap)
 * @param rssi_dbm      signal strength measured at the end of the packet
 * @param freq_error_hz frequency offset estimate (FEI register)
 * @return 0, RADIOLIB_ERR_CRC_MISMATCH (-7) or another RadioLib error.
 */
int16_t radio_read_packet(uint8_t *buf, size_t cap, size_t *len,
                          float *rssi_dbm, int32_t *freq_error_hz);

/** Load a packet (1..RADIO_MAX_PAYLOAD bytes) and start transmitting it. */
int16_t radio_start_transmit(const uint8_t *data, size_t len);

/** Call after DIO0 signals PacketSent: clears flags, returns to standby. */
int16_t radio_finish_transmit(void);

/**
 * DIAGNOSTIC: transmit a steady, unmodulated carrier (easy to see on a waterfall).
 * It sits about 4.8 kHz below or above 433.500 MHz (one of the two FSK tones).
 * Always call radio_stop_carrier() afterwards.
 */
int16_t radio_start_carrier(void);

/** Stop the carrier and restore packet mode (then call radio_start_receive()). */
int16_t radio_stop_carrier(void);

/** Expected time on air of a payload of len bytes, in microseconds. */
uint32_t radio_time_on_air_us(size_t len);

#ifdef __cplusplus
}
#endif

#endif /* RADIO_H */
