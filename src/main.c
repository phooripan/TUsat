/* main.c - STM32F429ZI OBC firmware (STM32Cube HAL + FreeRTOS)
 * Start-up: radio self-test and configuration check, then FreeRTOS with
 *   - "comm"      : owns the radio (comm.c)
 *   - "radiodemo" : step 3 test - every 4 s a 2 s carrier + beacon, echo every packet received
 * Debug output on the debug UART (see board.h) at 115200 8N1. */
#include <stdio.h>
#include <string.h>
#include "main.h"
#include "FreeRTOS.h"
#include "task.h"
#include "radio_hw.h"
#include "radio.h"
#include "comm.h"

UART_HandleTypeDef huart_debug;

static void SystemClock_Config(void);
static void GPIO_Init(void);
static void DebugUART_Init(void);
static void RadioSelfTest(void);

static void LedTask(void *arg);
static void RadioDemoTask(void *arg);

static TaskHandle_t ledTaskHandle;
static TaskHandle_t radioDemoTaskHandle;

/* Stack sizes are in words (4 bytes each) */
#define LED_TASK_STACK        128U
#define RADIO_DEMO_TASK_STACK 512U
/* DIAGNOSTIC pattern (to find the signal on the GS waterfall):
 * every BEACON_PERIOD_MS: carrier for DIAG_CARRIER_MS, then one beacon packet.
 * Set DIAG_CARRIER_MS to 0 to send beacons only. */
#define BEACON_PERIOD_MS      4000U
#define DIAG_CARRIER_MS       2000U

int main(void)
{
    HAL_Init();
    SystemClock_Config();
    GPIO_Init();
    DebugUART_Init();

    setvbuf(stdout, NULL, _IONBF, 0);   /* unbuffered printf */

    printf("\r\nHello, World from STM32F429ZI!\r\n");
    printf("SYSCLK = %lu MHz (%s), FreeRTOS %s\r\n",
           HAL_RCC_GetSysClockFreq() / 1000000UL,
           BOARD_USE_HSE ? "16 MHz HSE crystal" : "internal HSI",
           tskKERNEL_VERSION_NUMBER);

    RadioSelfTest();

    /* Step 2: configure the radio with RadioLib and check the registers. Transmits nothing. */
    int16_t radioState = radio_init();
    printf("[radio] radio_init() = %d (%s)\r\n", radioState,
           (radioState == 0) ? "RADIOLIB_ERR_NONE" : "RadioLib error, see TypeDef.h");
    if (radioState == 0)
    {
        (void)radio_verify_config();
    }

    // if (xTaskCreate(LedTask, "led", LED_TASK_STACK, NULL,
    //                 tskIDLE_PRIORITY + 1, &ledTaskHandle) != pdPASS)
    //     Error_Handler();
    /* Step 3: radio send/receive service + test task. THIS TRANSMITS. */
    if (radioState == 0)
    {
        comm_status_t cs = comm_init();
        printf("[comm] comm_init() = %d\r\n", (int)cs);
        if (cs == COMM_OK &&
            xTaskCreate(RadioDemoTask, "radiodemo", RADIO_DEMO_TASK_STACK, NULL,
                        tskIDLE_PRIORITY + 2, &radioDemoTaskHandle) != pdPASS)
            Error_Handler();
    }

    vTaskStartScheduler();   /* does not return unless the heap is too small */
    Error_Handler();
}

/* Step 1: check SPI + wiring to the RFM98PW (SX1278). Transmits nothing. */
static void RadioSelfTest(void)
{
    radio_hw_test_t t = {0};
    radio_hw_status_t st = radio_hw_init();

    if (st == RADIO_HW_OK)
    {
        st = radio_hw_self_test(&t);
    }
    printf("[radio] version 0x%02X (expect 0x12) | OpMode 0x%02X (expect 0x09) | "
           "Frf 0x%06lX = %lu Hz (expect 434000000)\r\n",
           t.version, t.op_mode, (unsigned long)t.frf,
           (unsigned long)(((uint64_t)t.frf * 32000000ULL) >> 19));
    printf("[radio] write/read test: wrote 0xA5, read 0x%02X | DIO0 = %d\r\n",
           t.readback, radio_hw_dio0() ? 1 : 0);
    printf("[radio] SELF-TEST %s (code %d)\r\n",
           (st == RADIO_HW_OK) ? "PASSED" : "FAILED", (int)st);
}

static void LedTask(void *arg)
{
    (void)arg;
    for (;;)
    {
        HAL_GPIO_TogglePin(LED_GPIO_PORT, LED_PIN);
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

/* Print a packet as hex and as text (dots for non-printable bytes). */
static void PrintPacket(const char *tag, const uint8_t *data, size_t len)
{
    printf("%s %u B: ", tag, (unsigned)len);
    for (size_t i = 0; i < len; i++)
    {
        printf("%02X ", data[i]);
    }
    printf("| \"");
    for (size_t i = 0; i < len; i++)
    {
        putchar((data[i] >= 0x20u && data[i] < 0x7Fu) ? data[i] : '.');
    }
    printf("\"\r\n");
}

static void SendAndReport(const uint8_t *data, size_t len)
{
    comm_stats_t st;
    comm_status_t r = comm_send(data, len, 1000u);
    comm_get_stats(&st);
    PrintPacket("[comm] TX", data, len);
    printf("[comm]    result %d, on air %lu ms (expected %lu ms), tx ok %lu / err %lu\r\n",
           (int)r, (unsigned long)st.last_tx_ms,
           (unsigned long)(radio_time_on_air_us(len) / 1000u),
           (unsigned long)st.tx_ok, (unsigned long)st.tx_error);
}

/* Step 3 test: beacon every 10 s; echo back every packet received. */
static void RadioDemoTask(void *arg)
{
    (void)arg;
    uint8_t rx[COMM_MAX_PAYLOAD];
    uint8_t tx[COMM_MAX_PAYLOAD];
    uint32_t beaconCount = 0;
    TickType_t nextBeacon = xTaskGetTickCount();

    for (;;)
    {
        TickType_t now = xTaskGetTickCount();
        if ((int32_t)(now - nextBeacon) >= 0)
        {
            if (DIAG_CARRIER_MS > 0U)
            {
                comm_status_t c = comm_send_carrier(DIAG_CARRIER_MS);
                printf("[comm] CARRIER %u ms at ~433.5 MHz: result %d\r\n",
                       (unsigned)DIAG_CARRIER_MS, (int)c);
                vTaskDelay(pdMS_TO_TICKS(300));     /* short gap before the packet */
            }
            int n = snprintf((char *)tx, sizeof tx, "TUSAT OBC beacon #%lu",
                             (unsigned long)beaconCount++);
            SendAndReport(tx, (size_t)n);
            nextBeacon += pdMS_TO_TICKS(BEACON_PERIOD_MS);
            continue;
        }

        size_t len = 0;
        comm_rx_info_t info;
        uint32_t wait = (uint32_t)(nextBeacon - now) * portTICK_PERIOD_MS;
        if (comm_receive(rx, sizeof rx, &len, &info, wait) != COMM_OK)
        {
            continue;                       /* timeout: time for the next beacon */
        }

        comm_stats_t st;
        comm_get_stats(&st);
        PrintPacket("[comm] RX", rx, len);
        printf("[comm]    RSSI %d dBm, freq error %ld Hz | rx ok %lu, crc err %lu, dropped %lu\r\n",
               (int)info.rssi_dbm, (long)info.freq_error_hz, (unsigned long)st.rx_ok,
               (unsigned long)st.rx_crc_error, (unsigned long)st.rx_dropped);

        /* Echo: "ECHO:" + the received bytes (cut to fit 63 bytes) */
        static const char prefix[] = "ECHO:";
        size_t n = sizeof prefix - 1u;
        memcpy(tx, prefix, n);
        size_t copy = (len < sizeof tx - n) ? len : sizeof tx - n;
        memcpy(tx + n, rx, copy);
        SendAndReport(tx, n + copy);
    }
}

/* ---------------------------- FreeRTOS hooks ------------------------ */
void vApplicationStackOverflowHook(TaskHandle_t task, char *name)
{
    (void)task;
    (void)name;   /* inspect 'name' in the debugger */
    Error_Handler();
}

void vApplicationMallocFailedHook(void)
{
    Error_Handler();
}

/* SYSCLK = 168 MHz from PLL (HSI 16 MHz or HSE crystal), APB1 = 42 MHz, APB2 = 84 MHz */
static void SystemClock_Config(void)
{
    RCC_OscInitTypeDef osc = {0};
    RCC_ClkInitTypeDef clk = {0};

    __HAL_RCC_PWR_CLK_ENABLE();
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

#if BOARD_USE_HSE
    osc.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    osc.HSEState       = RCC_HSE_ON;
    osc.PLL.PLLSource  = RCC_PLLSOURCE_HSE;
    osc.PLL.PLLM       = HSE_VALUE / 1000000U;   /* PLL input = 1 MHz */
#else
    osc.OscillatorType      = RCC_OSCILLATORTYPE_HSI;
    osc.HSIState            = RCC_HSI_ON;
    osc.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
    osc.PLL.PLLSource       = RCC_PLLSOURCE_HSI;
    osc.PLL.PLLM            = 16U;               /* PLL input = 1 MHz */
#endif
    osc.PLL.PLLState = RCC_PLL_ON;
    osc.PLL.PLLN     = 336U;                     /* VCO = 336 MHz      */
    osc.PLL.PLLP     = RCC_PLLP_DIV2;            /* SYSCLK = 168 MHz   */
    osc.PLL.PLLQ     = 7U;                       /* USB/SDIO = 48 MHz  */
    if (HAL_RCC_OscConfig(&osc) != HAL_OK)
        Error_Handler();

    clk.ClockType      = RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_HCLK |
                         RCC_CLOCKTYPE_PCLK1  | RCC_CLOCKTYPE_PCLK2;
    clk.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
    clk.AHBCLKDivider  = RCC_SYSCLK_DIV1;
    clk.APB1CLKDivider = RCC_HCLK_DIV4;
    clk.APB2CLKDivider = RCC_HCLK_DIV2;
    if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_5) != HAL_OK)
        Error_Handler();
}

static void GPIO_Init(void)
{
    GPIO_InitTypeDef gpio = {0};

    LED_GPIO_CLK_ENABLE();
    HAL_GPIO_WritePin(LED_GPIO_PORT, LED_PIN, GPIO_PIN_RESET);

    gpio.Pin   = LED_PIN;
    gpio.Mode  = GPIO_MODE_OUTPUT_PP;
    gpio.Pull  = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(LED_GPIO_PORT, &gpio);
}

static void DebugUART_Init(void)
{
    huart_debug.Instance          = DEBUG_UART;
    huart_debug.Init.BaudRate     = DEBUG_UART_BAUD;
    huart_debug.Init.WordLength   = UART_WORDLENGTH_8B;
    huart_debug.Init.StopBits     = UART_STOPBITS_1;
    huart_debug.Init.Parity       = UART_PARITY_NONE;
    huart_debug.Init.Mode         = UART_MODE_TX_RX;
    huart_debug.Init.HwFlowCtl    = UART_HWCONTROL_NONE;
    huart_debug.Init.OverSampling = UART_OVERSAMPLING_16;
    if (HAL_UART_Init(&huart_debug) != HAL_OK)
        Error_Handler();
}

/* Route printf() to the debug UART */
int _write(int file, char *ptr, int len)
{
    (void)file;
    HAL_UART_Transmit(&huart_debug, (uint8_t *)ptr, (uint16_t)len, HAL_MAX_DELAY);
    return len;
}

void Error_Handler(void)
{
    __disable_irq();
    while (1)
    {
        /* Stay here so a debugger can inspect the fault */
    }
}

#ifdef USE_FULL_ASSERT
void assert_failed(uint8_t *file, uint32_t line)
{
    (void)file;
    (void)line;
    Error_Handler();
}
#endif
