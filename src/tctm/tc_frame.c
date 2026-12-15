/* tc_frame.c - ground <-> satellite frame format. See tc_frame.h. */
#include <string.h>

#include "tc_frame.h"
#include "tusat/bytes.h"
#include "tusat/crc16.h"

tc_status_t tc_parse(const uint8_t *buf, size_t n, tc_frame_t *out)
{
    if (buf == NULL || out == NULL)
    {
        return TC_ERR_ARG;
    }
    if (n < TC_OVERHEAD)
    {
        return TC_ERR_SHORT;
    }
    const uint8_t len = buf[5];
    if (len > TC_MAX_PAYLOAD || n != (size_t)TC_OVERHEAD + len)
    {
        return TC_ERR_LEN;
    }
    const size_t crc_at = TC_HEADER_LEN + len;
    if (crc16_ccitt(buf, crc_at) != get_u16_be(&buf[crc_at]))
    {
        return TC_ERR_CRC;
    }
    out->dst     = buf[0];
    out->src     = buf[1];
    out->type    = buf[2];
    out->seq     = get_u16_be(&buf[3]);
    out->len     = len;
    out->payload = &buf[TC_HEADER_LEN];
    return TC_OK;
}

tc_status_t tc_build(uint8_t dst, uint8_t src, uint8_t type, uint16_t seq,
                     const uint8_t *payload, uint8_t len,
                     uint8_t *out, size_t cap, size_t *out_len)
{
    if (out == NULL || out_len == NULL || (payload == NULL && len > 0u))
    {
        return TC_ERR_ARG;
    }
    if (len > TC_MAX_PAYLOAD || cap < (size_t)TC_OVERHEAD + len)
    {
        return TC_ERR_TOO_LONG;
    }
    out[0] = dst;
    out[1] = src;
    out[2] = type;
    put_u16_be(&out[3], seq);
    out[5] = len;
    if (len > 0u)
    {
        memcpy(&out[TC_HEADER_LEN], payload, len);
    }
    const size_t crc_at = TC_HEADER_LEN + len;
    put_u16_be(&out[crc_at], crc16_ccitt(out, crc_at));
    *out_len = crc_at + TC_CRC_LEN;
    return TC_OK;
}

/* Saturate to the field size instead of wrapping */
static uint16_t sat_u16(uint32_t v)
{
    return (v > 0xFFFFu) ? 0xFFFFu : (uint16_t)v;
}

/* deg C -> signed 0.1 deg C, rounded */
static int16_t temp_tenths(const dp_temp_t *t)
{
    if (!t->valid)
    {
        return 0;
    }
    const float x = t->deg_c * 10.0f;
    return (int16_t)(x + ((x >= 0.0f) ? 0.5f : -0.5f));
}

tc_status_t tc_encode_eps_tm(const dp_eps_t *tm, uint32_t age_ms, uint32_t uptime_s,
                             uint8_t *out, size_t cap)
{
    if (tm == NULL || out == NULL)
    {
        return TC_ERR_ARG;
    }
    if (cap < TC_EPS_TM_LEN)
    {
        return TC_ERR_TOO_LONG;
    }
    uint8_t on = 0u, state_valid = 0u, vi_valid = 0u;
    for (uint8_t ch = 0u; ch < DP_EPS_OUTPUTS; ch++)
    {
        const uint8_t bit = (uint8_t)(1u << ch);
        if (tm->out_state[ch].valid)
        {
            state_valid |= bit;
            if (tm->out_state[ch].on)
            {
                on |= bit;
            }
        }
        if (tm->out_vi[ch].valid)
        {
            vi_valid |= bit;
        }
    }
    uint8_t sens_valid = 0u;
    sens_valid |= tm->bat_temp[0].valid ? 0x01u : 0u;
    sens_valid |= tm->bat_temp[1].valid ? 0x02u : 0u;
    sens_valid |= tm->ina_ch6.valid     ? 0x04u : 0u;
    sens_valid |= tm->battery.valid     ? 0x08u : 0u;

    uint8_t flags = 0u;
    flags |= tm->link_up        ? 0x01u : 0u;
    flags |= tm->power_mismatch ? 0x02u : 0u;

    out[0] = TC_EPS_TM_VERSION;
    out[1] = flags;
    out[2] = on;
    out[3] = state_valid;
    out[4] = vi_valid;
    out[5] = sens_valid;
    put_u16_be(&out[6], sat_u16(age_ms));
    for (uint8_t ch = 0u; ch < DP_EPS_OUTPUTS; ch++)            /* bytes 8..31 */
    {
        put_u16_be(&out[8u + 4u * ch], tm->out_vi[ch].valid ? tm->out_vi[ch].mv : 0u);
        put_u16_be(&out[10u + 4u * ch], tm->out_vi[ch].valid ? tm->out_vi[ch].ma : 0u);
    }
    put_u16_be(&out[32], (uint16_t)temp_tenths(&tm->bat_temp[0]));
    put_u16_be(&out[34], (uint16_t)temp_tenths(&tm->bat_temp[1]));
    put_u16_be(&out[36], tm->battery.valid ? tm->battery.mv : 0u);
    put_u16_be(&out[38], tm->battery.valid ? (uint16_t)tm->battery.ma : 0u);
    put_u16_be(&out[40], tm->ina_ch6.valid ? tm->ina_ch6.mv : 0u);
    put_u16_be(&out[42], tm->ina_ch6.valid ? (uint16_t)tm->ina_ch6.ma : 0u);
    put_u16_be(&out[44], sat_u16(tm->uncommanded_changes));
    put_u16_be(&out[46], sat_u16(tm->timeouts));
    put_u32_be(&out[48], uptime_s);
    return TC_OK;
}
