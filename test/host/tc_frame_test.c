/* Host unit test for src/tctm/tc_frame.c (runs on the PC, not the board).
 * Run: make test-host
 * The expected frames were produced by tools/tusat_gs.py, so this also checks
 * that the ground tool and the flight code agree byte for byte. */
#include <stdio.h>
#include <string.h>

#include "tc_frame.h"
#include "tusat/crc16.h"

static int failures;

#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

static void test_crc_check_value(void)
{
    CHECK(crc16_ccitt((const uint8_t *)"123456789", 9u) == 0x29B1u);
}

/* python3 tools/tusat_gs.py --seq 1 get-tm */
static void test_parse_ground_get_tm(void)
{
    const uint8_t f[] = { 0x01, 0x10, 0x10, 0x00, 0x01, 0x00, 0x67, 0x7C };
    tc_frame_t p;
    CHECK(tc_parse(f, sizeof f, &p) == TC_OK);
    CHECK(p.dst == TC_ADDR_SAT1 && p.src == TC_ADDR_GS && p.type == TC_TYPE_EPS_GET_TM);
    CHECK(p.seq == 1u && p.len == 0u);
}

/* python3 tools/tusat_gs.py --seq 7 set-output 2 1 */
static void test_parse_ground_set_output(void)
{
    const uint8_t f[] = { 0x01, 0x10, 0x11, 0x00, 0x07, 0x02, 0x02, 0x01, 0x57, 0xBC };
    tc_frame_t p;
    CHECK(tc_parse(f, sizeof f, &p) == TC_OK);
    CHECK(p.type == TC_TYPE_EPS_SET_OUTPUT && p.seq == 7u && p.len == 2u);
    CHECK(p.payload[0] == 2u && p.payload[1] == 1u);
}

static void test_reject_bad_frames(void)
{
    uint8_t f[] = { 0x01, 0x10, 0x10, 0x00, 0x01, 0x00, 0x67, 0x7C };
    tc_frame_t p;
    f[7] ^= 0x01u;                                   /* corrupt CRC */
    CHECK(tc_parse(f, sizeof f, &p) == TC_ERR_CRC);
    f[7] ^= 0x01u;
    CHECK(tc_parse(f, sizeof f - 1u, &p) == TC_ERR_SHORT);
    f[5] = 3u;                                       /* len field too big */
    CHECK(tc_parse(f, sizeof f, &p) == TC_ERR_LEN);
}

static void test_build_roundtrip(void)
{
    uint8_t out[TC_MAX_FRAME];
    size_t n = 0u;
    const uint8_t pl[] = { 'h', 'i' };
    CHECK(tc_build(TC_ADDR_GS, TC_ADDR_SAT1, TC_TYPE_PING | TC_ACK_FLAG, 0x1234u, pl, 2u,
                   out, sizeof out, &n) == TC_OK);
    CHECK(n == TC_OVERHEAD + 2u);
    tc_frame_t p;
    CHECK(tc_parse(out, n, &p) == TC_OK);
    CHECK(p.seq == 0x1234u && p.len == 2u && memcmp(p.payload, pl, 2u) == 0);

    uint8_t big[TC_MAX_PAYLOAD + 1u] = { 0 };
    CHECK(tc_build(1u, 2u, 3u, 0u, big, sizeof big, out, sizeof out, &n) == TC_ERR_TOO_LONG);
}

static void test_eps_tm_layout(void)
{
    dp_eps_t tm;
    memset(&tm, 0, sizeof tm);
    tm.link_up = true;
    tm.out_state[0] = (dp_switch_t){ true, true };
    tm.out_state[2] = (dp_switch_t){ true, false };
    tm.out_vi[1] = (dp_vi_t){ 4968u, 338u, true };
    tm.bat_temp[0] = (dp_temp_t){ true, 27.44f };
    tm.bat_temp[1] = (dp_temp_t){ true, -5.06f };
    tm.battery = (dp_vi_signed_t){ 3913u, -273, true };
    tm.uncommanded_changes = 70000u;                 /* saturates to 65535 */

    uint8_t b[TC_EPS_TM_LEN];
    CHECK(tc_encode_eps_tm(&tm, 120u, 3600u, b, sizeof b) == TC_OK);
    CHECK(b[0] == TC_EPS_TM_VERSION);
    CHECK(b[1] == 0x01u);                            /* link up, no mismatch */
    CHECK(b[2] == 0x01u);                            /* CH0 ON */
    CHECK(b[3] == 0x05u);                            /* state valid CH0, CH2 */
    CHECK(b[4] == 0x02u);                            /* V/I valid CH1 */
    CHECK(b[5] == 0x0Bu);                            /* temp0, temp1, battery */
    CHECK(b[6] == 0x00u && b[7] == 120u);            /* age */
    CHECK(b[12] == 0x13u && b[13] == 0x68u);         /* CH1 Vin 4968 */
    CHECK(b[14] == 0x01u && b[15] == 0x52u);         /* CH1 338 mA */
    CHECK(b[32] == 0x01u && b[33] == 0x12u);         /* 274 = 27.4 C */
    CHECK(b[34] == 0xFFu && b[35] == 0xCDu);         /* -51 = -5.1 C */
    CHECK(b[38] == 0xFEu && b[39] == 0xEFu);         /* -273 mA */
    CHECK(b[44] == 0xFFu && b[45] == 0xFFu);         /* saturated counter */
    CHECK(b[48] == 0u && b[49] == 0u && b[50] == 0x0Eu && b[51] == 0x10u);  /* 3600 s */
}

int main(void)
{
    test_crc_check_value();
    test_parse_ground_get_tm();
    test_parse_ground_set_output();
    test_reject_bad_frames();
    test_build_roundtrip();
    test_eps_tm_layout();
    printf(failures == 0 ? "tc_frame_test: all tests passed\n" : "tc_frame_test: %d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
}
