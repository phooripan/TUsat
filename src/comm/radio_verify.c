/* radio_verify.c - read the SX1278 configuration back and compare it with radio_config.h.
 * Register map: SX1276/77/78 datasheet, FSK/OOK mode registers. */
#include <stdio.h>

#include "radio.h"
#include "radio_config.h"
#include "radio_hw.h"

#define FXOSC_HZ             32000000ULL /* RFM98PW crystal */
#define FSTEP_SHIFT          19u         /* Fstep = FXOSC / 2^19 = 61.035 Hz */

#define REG_OP_MODE          0x01u
#define REG_BITRATE_MSB      0x02u
#define REG_FDEV_MSB         0x04u
#define REG_FRF_MSB          0x06u
#define REG_PA_CONFIG        0x09u
#define REG_PA_RAMP          0x0Au
#define REG_RX_BW            0x12u
#define REG_PREAMBLE_MSB     0x25u
#define REG_SYNC_CONFIG      0x27u
#define REG_SYNC_VALUE_1     0x28u
#define REG_PACKET_CONFIG_1  0x30u
#define REG_PACKET_CONFIG_2  0x31u
#define REG_BIT_RATE_FRAC    0x5Du

static uint32_t read_be(uint8_t first_reg, unsigned count)
{
    uint32_t v = 0u;
    for (unsigned i = 0u; i < count; i++)
    {
        uint8_t b = 0u;
        (void)radio_hw_read_reg((uint8_t)(first_reg + i), &b);
        v = (v << 8) | b;
    }
    return v;
}

/* Check selected bits of one register. Returns 1 on mismatch. */
static int expect_bits(const char *name, uint8_t reg, uint8_t mask, uint8_t expected)
{
    uint8_t v = 0u;
    (void)radio_hw_read_reg(reg, &v);
    int bad = ((v & mask) != expected);
    printf("  %-22s reg 0x%02X = 0x%02X (bits 0x%02X expect 0x%02X)  %s\r\n",
           name, reg, v, mask, expected, bad ? "MISMATCH" : "ok");
    return bad;
}

/* Check a value within +/- tol. Returns 1 on mismatch. */
static int expect_near(const char *name, uint32_t actual, uint32_t expected, uint32_t tol)
{
    uint32_t diff = (actual > expected) ? (actual - expected) : (expected - actual);
    int bad = (diff > tol);
    printf("  %-22s %10lu (expect %lu +/- %lu)  %s\r\n", name, (unsigned long)actual,
           (unsigned long)expected, (unsigned long)tol, bad ? "MISMATCH" : "ok");
    return bad;
}

static int verify_rf(void)
{
    int bad = 0;
    uint32_t frf  = read_be(REG_FRF_MSB, 3u);
    uint32_t fdev = read_be(REG_FDEV_MSB, 2u) & 0x3FFFu;
    uint32_t br   = read_be(REG_BITRATE_MSB, 2u);
    uint32_t frac = read_be(REG_BIT_RATE_FRAC, 1u) & 0x0Fu;
    uint32_t rxbw = read_be(REG_RX_BW, 1u);
    uint32_t mant = 16u + 4u * ((rxbw >> 3) & 0x03u);   /* 16, 20 or 24 */
    uint32_t exp  = rxbw & 0x07u;

    bad += expect_near("Frequency [Hz]", (uint32_t)((frf * FXOSC_HZ) >> FSTEP_SHIFT),
                       RADIO_FREQ_HZ, 62u);                            /* 1 step */
    bad += expect_near("Deviation [Hz]", (uint32_t)((fdev * FXOSC_HZ) >> FSTEP_SHIFT),
                       RADIO_FREQ_DEV_HZ, RADIO_FREQ_DEV_HZ / 50u);    /* 2 % */
    bad += expect_near("Bit rate [bps]",
                       (uint32_t)((FXOSC_HZ * 16u) / (br * 16u + frac)),
                       RADIO_BITRATE_BPS, RADIO_BITRATE_BPS / 200u);   /* 0.5 % */
    /* The register gives the single-sided (SSB) width; RadioLib 8 and
     * radio_config.h use the total (double-sided, DSB) width = 2 x SSB. */
    bad += expect_near("Rx bandwidth DSB [Hz]",
                       (uint32_t)((2u * FXOSC_HZ) / ((uint64_t)mant << (exp + 2u))),
                       RADIO_RX_BW_HZ, RADIO_RX_BW_HZ / 10u);          /* 10 % */
    bad += expect_near("Preamble [bytes]", read_be(REG_PREAMBLE_MSB, 2u),
                       RADIO_PREAMBLE_BITS / 8u, 0u);
    return bad;
}

static int verify_packet(void)
{
    int bad = 0;
    /* FSK modem (bit 7 = 0, bits 6:5 = 00), standby (bits 2:0 = 001) */
    bad += expect_bits("OpMode FSK+standby", REG_OP_MODE, 0xE7u, 0x01u);
    /* Bits 6:5 = data shaping: 00 = none (plain FSK) */
    bad += expect_bits("PaRamp shaping=none", REG_PA_RAMP, 0x60u, 0x00u);
    /* Variable length, NRZ, CRC on, CRC auto-clear off, no address, CCITT CRC */
    bad += expect_bits("PacketConfig1", REG_PACKET_CONFIG_1, 0xFFu, 0x98u);
    /* Packet mode (bit 6) */
    bad += expect_bits("PacketConfig2 packet", REG_PACKET_CONFIG_2, 0x40u, 0x40u);
    /* Sync on (bit 4), sync size = 8 bytes (bits 2:0 = size - 1) */
    bad += expect_bits("SyncConfig on, 8 B", REG_SYNC_CONFIG, 0x17u,
                       (uint8_t)(0x10u | (RADIO_SYNC_WORD_LEN - 1u)));

    const uint8_t sync[RADIO_SYNC_WORD_LEN] = RADIO_SYNC_WORD;
    for (uint8_t i = 0u; i < RADIO_SYNC_WORD_LEN; i++)
    {
        char name[24];
        (void)snprintf(name, sizeof name, "SyncValue%u", (unsigned)(i + 1u));
        bad += expect_bits(name, (uint8_t)(REG_SYNC_VALUE_1 + i), 0xFFu, sync[i]);
    }

    uint8_t pa = 0u;
    (void)radio_hw_read_reg(REG_PA_CONFIG, &pa);
    printf("  %-22s reg 0x%02X = 0x%02X (%s, info only)\r\n", "PaConfig", REG_PA_CONFIG,
           pa, (pa & 0x80u) ? "PA_BOOST pin" : "RFO pin");
    return bad;
}

int radio_verify_config(void)
{
    printf("[radio] configuration read back from the SX1278:\r\n");
    int bad = verify_rf() + verify_packet();
    printf("[radio] CONFIG CHECK %s (%d mismatch%s)\r\n", bad ? "FAILED" : "PASSED",
           bad, (bad == 1) ? "" : "es");
    return bad;
}
