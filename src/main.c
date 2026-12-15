/* main.c - STM32F429ZI + FreeRTOS hello world (STM32Cube HAL)
 * Two tasks: one blinks the status LED, one prints "Hello World" every second
 * over the debug UART (see board.h) at 115200 8N1. */
#include <stdio.h>
#include "main.h"
#include "FreeRTOS.h"
#include "task.h"

UART_HandleTypeDef huart_debug;

static void SystemClock_Config(void);
static void GPIO_Init(void);
static void DebugUART_Init(void);

static void LedTask(void *arg);
static void HelloTask(void *arg);

static TaskHandle_t ledTaskHandle;
static TaskHandle_t helloTaskHandle;

/* Stack sizes are in words (4 bytes each) */
#define LED_TASK_STACK        128U
#define HELLO_TASK_STACK      512U

int main(void)
{
    HAL_Init();
    SystemClock_Config();
    GPIO_Init();
    DebugUART_Init();

    setvbuf(stdout, NULL, _IONBF, 0);   /* unbuffered printf */

    printf("\r\nHello, World from STM32F429ZI!\r\n");
    printf("SYSCLK = %lu MHz, FreeRTOS %s\r\n",
           HAL_RCC_GetSysClockFreq() / 1000000UL, tskKERNEL_VERSION_NUMBER);

    // if (xTaskCreate(LedTask, "led", LED_TASK_STACK, NULL,
    //                 tskIDLE_PRIORITY + 1, &ledTaskHandle) != pdPASS)
    //     Error_Handler();
    if (xTaskCreate(HelloTask, "hello", HELLO_TASK_STACK, NULL,
                    tskIDLE_PRIORITY + 2, &helloTaskHandle) != pdPASS)
        Error_Handler();

    vTaskStartScheduler();   /* does not return unless the heap is too small */
    Error_Handler();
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

static void HelloTask(void *arg)
{
    (void)arg;
    uint32_t counter = 0;
    TickType_t lastWake = xTaskGetTickCount();

    for (;;)
    {
        printf("Hello World from FreeRTOS task '%s' #%lu (tick %lu ms)\r\n",
               pcTaskGetName(NULL),
               (unsigned long)counter++,
               (unsigned long)xTaskGetTickCount());
        vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(1000));   /* exactly every 1 s */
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
