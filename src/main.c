/* main.c - STM32F429ZI OBC firmware (STM32Cube HAL + FreeRTOS)
 * Start-up: radio self-test and configuration check, then FreeRTOS with
 *   - "comm"    : owns the radio, listens (comm.c) - nothing is transmitted
 *   - "eps"     : EPS handler, every 1 s -> datapool (eps_handler.c)
 *   - "console" : commands on the debug UART (console.c), e.g. "eps on 2"
 * Debug output and console on the debug UART (see board.h) at 115200 8N1. */
#include <stdio.h>
#include "main.h"
#include "FreeRTOS.h"
#include "task.h"
#include "radio_hw.h"
#include "radio.h"
#include "comm.h"
#include "tc_handler.h"
#include "console.h"
#include "datapool.h"
#include "debug_log.h"
#include "eps_handler.h"

UART_HandleTypeDef huart_debug;

static void SystemClock_Config(void);
static void GPIO_Init(void);
static void DebugUART_Init(void);
static void RadioSelfTest(void);

static void LedTask(void *arg);

static TaskHandle_t ledTaskHandle;

/* Stack sizes are in words (4 bytes each) */
#define LED_TASK_STACK        128U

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
    /* ---- From here on: create FreeRTOS objects. ----------------------------
     * NOTE: creating the first queue/mutex/task masks interrupts until
     * vTaskStartScheduler() (FreeRTOS design). The HAL tick stops, so no
     * HAL_Delay() may be called below this line. Put hardware tests above it. */
    dbg_init();
    datapool_init();

    /* Radio service + ground command handler. The tc task transmits replies and
     * the HK_EPS beacon every 30 s: keep the antenna / dummy load connected. */
    if (radioState == 0)
    {
        const int cs = (int)comm_init();
        printf("[comm] comm_init() = %d\r\n", cs);
        if (cs == 0)
        {
            printf("[tc] tc_init() = %s\r\n", tc_init() ? "ok" : "FAILED");
        }
    }

    /* EPS handler (1 s cycle) and debug console */
    printf("[eps] eps_handler_init() = %s\r\n", eps_handler_init() ? "ok" : "FAILED");
    printf("[console] console_init() = %s\r\n", console_init() ? "ok" : "FAILED");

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
