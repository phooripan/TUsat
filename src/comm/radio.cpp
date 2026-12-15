/* radio.cpp - RadioLib SX1278 set-up with the TUSat link parameters. See radio.h. */
#include <RadioLib.h>

#include "radio.h"
#include "radio_config.h"
#include "radio_hal.hpp"
#include "radio_hw.h"

/* Static objects: no dynamic memory (RADIOLIB_STATIC_ONLY is set in platformio.ini).
 * DIO1 is not passed to RadioLib: it is only needed for packets > 64 bytes. */
static Stm32RadioHal radioHal;
static Module radioModule(&radioHal, RADIO_PIN_NSS, RADIO_PIN_DIO0, RADIO_PIN_RST, RADIOLIB_NC);
static SX1278 radio(&radioModule);

extern "C" int16_t radio_init(void)
{
    ConfigFSK_t cfg;
    cfg.frequency          = RADIO_FREQ_HZ;
    cfg.bitRate            = RADIO_BITRATE_BPS;
    cfg.frequencyDeviation = RADIO_FREQ_DEV_HZ;
    cfg.receiverBandwidth  = RADIO_RX_BW_HZ;
    cfg.power              = RADIO_TX_POWER_DBM;
    cfg.preambleLength     = RADIO_PREAMBLE_BITS;

    /* Resets the chip, checks its version, sets FSK packet mode + CRC on */
    int16_t state = radio.beginFSK(cfg);
    if (state != RADIOLIB_ERR_NONE)
    {
        return state;
    }

    /* Plain FSK: the team's ground station has no GFSK */
    state = radio.setDataShaping(RADIOLIB_SHAPING_NONE);
    if (state != RADIOLIB_ERR_NONE)
    {
        return state;
    }

    uint8_t syncWord[RADIO_SYNC_WORD_LEN] = RADIO_SYNC_WORD;
    state = radio.setSyncWord(syncWord, sizeof syncWord);
    if (state != RADIOLIB_ERR_NONE)
    {
        return state;
    }

    return radio.standby();
}

extern "C" int16_t radio_start_receive(void)
{
    return radio.startReceive();
}

extern "C" int16_t radio_read_packet(uint8_t *buf, size_t cap, size_t *len,
                                     float *rssi_dbm, int32_t *freq_error_hz)
{
    if (buf == nullptr || len == nullptr || rssi_dbm == nullptr ||
        freq_error_hz == nullptr || cap == 0u)
    {
        return RADIOLIB_ERR_UNKNOWN;   /* bad argument */
    }
    /* Read signal quality first, while the receiver still holds the values */
    *rssi_dbm      = radio.getRSSI();
    *freq_error_hz = radio.getFrequencyError();

    size_t n = radio.getPacketLength();   /* first FIFO byte = length */
    if (n > cap)
    {
        n = cap;                          /* readData() drops the rest */
    }
    int16_t state = radio.readData(buf, n);
    *len = (state == RADIOLIB_ERR_NONE || state == RADIOLIB_ERR_CRC_MISMATCH) ? n : 0u;
    return state;
}

extern "C" int16_t radio_start_transmit(const uint8_t *data, size_t len)
{
    if (data == nullptr || len == 0u || len > RADIO_MAX_PAYLOAD)
    {
        return RADIOLIB_ERR_PACKET_TOO_LONG;
    }
    return radio.startTransmit(data, len);
}

extern "C" int16_t radio_finish_transmit(void)
{
    return radio.finishTransmit();
}

extern "C" int16_t radio_start_carrier(void)
{
    radio_hw_drive_dio2_low(true);          /* constant data bit -> no modulation */
    int16_t state = radio.transmitDirect(); /* continuous mode, transmit */
    if (state != RADIOLIB_ERR_NONE)
    {
        (void)radio_stop_carrier();
    }
    return state;
}

extern "C" int16_t radio_stop_carrier(void)
{
    int16_t state = radio.standby();
    radio_hw_drive_dio2_low(false);
    /* Undo what transmitDirect() changed: data mode and receiver trigger */
    if (state == RADIOLIB_ERR_NONE)
    {
        state = radio.packetMode();
    }
    if (state == RADIOLIB_ERR_NONE)
    {
        state = radio.setAFCAGCTrigger(RADIOLIB_SX127X_RX_TRIGGER_RSSI_INTERRUPT);
    }
    return state;
}

extern "C" uint32_t radio_time_on_air_us(size_t len)
{
    return (uint32_t)radio.getTimeOnAir(len);
}
