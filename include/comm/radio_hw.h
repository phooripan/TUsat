/**
 * @file radio_hw.h
 * @brief Low-level access to the RFM98PW (SX1278) radio: SPI1, reset, DIO pins.
 *
 * This layer only moves bytes over SPI and toggles pins. It knows nothing
 * about modulation or packets; RadioLib (step 2) sits on top of it.
 *
 * SX1278 SPI register access (datasheet section 4.3):
 *   write: NSS low, [0x80 | addr], value, NSS high
 *   read : NSS low, [0x7F & addr], dummy -> value, NSS high
 */
#ifndef RADIO_HW_H
#define RADIO_HW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* SX1278 registers used by the self-test (datasheet table 41) */
#define SX1278_REG_OP_MODE      0x01u
#define SX1278_REG_FRF_MSB      0x06u
#define SX1278_REG_FRF_MID      0x07u
#define SX1278_REG_FRF_LSB      0x08u
#define SX1278_REG_SYNC_VALUE1  0x28u
#define SX1278_REG_VERSION      0x42u

#define SX1278_VERSION_EXPECTED 0x12u   /**< Silicon version of every SX1276/77/78 */

#define RADIO_HW_SPI_TIMEOUT_MS 10u

typedef enum {
    RADIO_HW_OK = 0,
    RADIO_HW_ERR_ARG,      /**< NULL pointer, zero length or bad address */
    RADIO_HW_ERR_SPI,      /**< HAL_SPI_* returned an error or timed out */
    RADIO_HW_ERR_NOT_INIT, /**< radio_hw_init() has not succeeded yet */
    RADIO_HW_ERR_VERSION,  /**< Version register is not 0x12: wiring/SPI problem */
    RADIO_HW_ERR_READBACK  /**< A written register did not read back the same value */
} radio_hw_status_t;

/** Result of radio_hw_self_test(), for printing. */
typedef struct {
    uint8_t version;    /**< RegVersion, expect 0x12 */
    uint8_t op_mode;    /**< RegOpMode after reset, expect 0x09 (FSK, standby) */
    uint32_t frf;       /**< RegFrf after reset, expect 0x6C8000 (434 MHz) */
    uint8_t readback;   /**< Value read back in the write/read test */
} radio_hw_test_t;

/** Configure SPI1 and the NSS / RST / DIO pins. Call once, after the clocks are set. */
radio_hw_status_t radio_hw_init(void);

/** Hardware reset: NRESET low for 1 ms, then wait 10 ms (datasheet needs >100 us and 5 ms). */
void radio_hw_reset(void);

/** Read / write one 7-bit register address. */
radio_hw_status_t radio_hw_read_reg(uint8_t addr, uint8_t *value);
radio_hw_status_t radio_hw_write_reg(uint8_t addr, uint8_t value);

/**
 * Raw full-duplex SPI transfer, used by the RadioLib adapter.
 * Does NOT touch NSS: the caller selects the chip with radio_hw_select().
 * tx may be NULL (sends 0x00); rx may be NULL (received bytes discarded).
 */
radio_hw_status_t radio_hw_transfer(const uint8_t *tx, uint8_t *rx, size_t len);

/** Drive NSS: true = chip selected (NSS low). */
void radio_hw_select(bool selected);

/** Drive NRESET: true = radio held in reset (pin low). */
void radio_hw_set_reset(bool asserted);

/**
 * Turn DIO0 (PF2) into a rising-edge interrupt (EXTI2). The handler in
 * stm32f4xx_it.c calls comm_on_dio0_from_isr().
 */
void radio_hw_enable_dio0_irq(void);

/**
 * DIO2 (PF4) is the radio's data INPUT in continuous transmit mode.
 * true : MCU drives it low  -> steady unmodulated carrier (diagnostic only)
 * false: MCU releases it (input), the normal state in packet mode.
 */
void radio_hw_drive_dio2_low(bool drive);

/** Current level of DIO0 (PF2) / DIO1 (PF3). */
bool radio_hw_dio0(void);
bool radio_hw_dio1(void);

/**
 * Reset the radio, check its version register, read the power-on defaults,
 * and do a write/read test on RegSyncValue1 (restored afterwards).
 * Transmits nothing.
 */
radio_hw_status_t radio_hw_self_test(radio_hw_test_t *result);

#ifdef __cplusplus
}
#endif

#endif /* RADIO_HW_H */
