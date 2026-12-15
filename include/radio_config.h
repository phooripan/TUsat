/**
 * @file radio_config.h
 * @brief TUSat radio link parameters. The ground station must use the SAME values.
 *
 * Source: GS_TX_RX.ino / OBC_Radio_Transmit_Receive.ino from
 * https://northbangkokspace.github.io/tusat-docs/example-codes/
 * Change (2026-12-15): plain FSK (no Gaussian shaping), because the team's
 * ground station supports FSK only.
 *
 * On-air packet (SX1278 packet engine, variable length):
 *   preamble (8 x AA) | sync word (8 B) | length N (1 B) | payload (N <= 63 B) | CRC16 (2 B)
 *   CRC: poly 0x1021, init 0x1D0F, result inverted, over length + payload, MSB first.
 */
#ifndef RADIO_CONFIG_H
#define RADIO_CONFIG_H

#define RADIO_FREQ_HZ          433500000UL  /**< Uplink = downlink, half-duplex */
#define RADIO_BITRATE_BPS      9600UL
#define RADIO_FREQ_DEV_HZ      4800UL       /**< +/- deviation, modulation index 1.0.
                                                 The chip's step is 61 Hz: actual 4760 Hz */
/** Receiver filter, TOTAL (double-sided) width, as RadioLib 8 counts it
 *  (register shows half: 62.5 kHz single-sided). Receive-only: does not
 *  change what is transmitted. Tolerates about +/-50 kHz frequency error. */
#define RADIO_RX_BW_HZ         125000UL
#define RADIO_TX_POWER_DBM     12           /**< As in the TUSat example sketches */
/** 8 bytes of 0xAA. Was 16 bits (RadioLib default); raised 2026-12-15 so
 *  non-SX127x ground stations have time to lock on. The OBC receiver needs >= 2. */
#define RADIO_PREAMBLE_BITS    64U
#define RADIO_SYNC_WORD_LEN    8U
#define RADIO_SYNC_WORD        { 0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF }
#define RADIO_MAX_PAYLOAD      63U          /**< 64-byte FIFO minus the length byte */

#endif /* RADIO_CONFIG_H */
