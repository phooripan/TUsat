/**
 * @file datapool.h
 * @brief Central store of the latest telemetry from every subsystem.
 *
 * Each subsystem has one record (struct). Its handler task writes the whole
 * record once per cycle; any task can read a consistent copy at any time.
 * Reads and writes copy the record under a mutex, so a reader never sees a
 * half-updated record. No dynamic memory.
 *
 * Every value has a `valid` flag: false means "never received" or "the last
 * request for it failed". `updated_ms` is the FreeRTOS tick of the last write.
 *
 * Records so far: EPS. ADCS / Payload follow the same pattern.
 */
#ifndef DATAPOOL_H
#define DATAPOOL_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DP_EPS_OUTPUTS   6u   /**< Output channels CH0..CH5 (CH0 OBC, CH1 ADCS, CH2 Payload) */
#define DP_EPS_BAT_TEMPS 2u   /**< Battery temperature sensors */

/** Voltage / current pair as reported by the EPS (ADM1177 per output).
 *  mv is the ADM1177 VCC pin = INPUT side of the switch (bus voltage). It stays
 *  ~5 V when the output is OFF; it is NOT the output voltage. ma is the current
 *  through the switch: the only telemetry that shows whether the output delivers power. */
typedef struct {
    uint16_t mv;
    uint16_t ma;
    bool valid;
} dp_vi_t;

/** INA226 input sensor: current is signed (negative = battery discharging). */
typedef struct {
    uint16_t mv;
    int16_t ma;
    bool valid;
} dp_vi_signed_t;

typedef struct {
    bool valid;
    bool on;
} dp_switch_t;

typedef struct {
    bool valid;
    float deg_c;
} dp_temp_t;

/** Result of the last output switch command (eps_set_output). */
typedef struct {
    uint8_t channel;
    bool requested_on;
    bool done;        /**< Command has been executed */
    bool confirmed;   /**< Read-back state equals the requested state */
    uint32_t tick_ms;
} dp_eps_cmd_t;

typedef struct {
    /* Telemetry */
    dp_vi_t     out_vi[DP_EPS_OUTPUTS];     /**< ADM1177: voltage / current per output */
    dp_switch_t out_state[DP_EPS_OUTPUTS];  /**< Output ON/OFF */
    dp_temp_t   bat_temp[DP_EPS_BAT_TEMPS]; /**< Battery temperatures */
    dp_vi_signed_t ina_ch6;                 /**< INA226 ch6: ~3.3 V, purpose not identified yet */
    dp_vi_signed_t battery;                 /**< INA226 ch7: battery */

    /* Plausibility checks (EPS reports vs. what the sensors show) */
    bool power_mismatch;          /**< An output reports OFF but current still flows through it */
    uint32_t uncommanded_changes; /**< Output state changes the OBC did not command */

    /* Link health */
    bool link_up;            /**< false after EPS_LINK_DOWN_CYCLES failed cycles */
    uint32_t updated_ms;     /**< Tick of the last write */
    uint32_t cycles;         /**< Handler cycles run */
    uint32_t requests;       /**< Request frames sent */
    uint32_t replies;        /**< Valid replies received */
    uint32_t timeouts;       /**< Requests with no reply */
    uint32_t bad_frames;     /**< Replies that did not decode */
    uint32_t uart_rx_bytes;  /**< Raw bytes received on UART8 (diagnostic) */
    uint32_t mismatched;     /**< Replies that did not match the request (length / channel echo) */
    uint8_t  raw_reply[16];  /**< Raw bytes seen after the last request (diagnostic) */
    uint8_t  raw_reply_len;
    uint32_t uart_overruns;  /**< Bytes lost by UART8 */
    uint16_t last_latency_ms;/**< Request -> reply time of the last good reply */
    uint16_t max_latency_ms;
    uint16_t cycle_ms;       /**< Time the last poll cycle took */

    dp_eps_cmd_t last_cmd;
} dp_eps_t;

/** Create the mutex and clear all records. Call once before the scheduler starts. */
void datapool_init(void);

/** Replace the EPS record (EPS handler task only). */
void datapool_write_eps(const dp_eps_t *in);

/** Copy the EPS record. Returns false if datapool_init() was not called. */
bool datapool_read_eps(dp_eps_t *out);

#ifdef __cplusplus
}
#endif

#endif /* DATAPOOL_H */
