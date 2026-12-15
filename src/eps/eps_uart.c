/* eps_uart.c - UART8 byte link to the EPS. See eps_uart.h. */
#include "eps_uart.h"
#include "main.h"
#include "FreeRTOS.h"
#include "stream_buffer.h"

#define EPS_UART_TX_TIMEOUT_MS 20u

static UART_HandleTypeDef huart_eps;
static StreamBufferHandle_t rxStream;
static volatile uint32_t overruns;
static volatile uint32_t rxBytes;

bool eps_uart_init(void)
{
    rxStream = xStreamBufferCreate(EPS_UART_RX_BUFFER, 1u);
    if (rxStream == NULL)
    {
        return false;
    }

    huart_eps.Instance          = EPS_UART;
    huart_eps.Init.BaudRate     = EPS_UART_BAUD;
    huart_eps.Init.WordLength   = UART_WORDLENGTH_8B;
    huart_eps.Init.StopBits     = UART_STOPBITS_1;
    huart_eps.Init.Parity       = UART_PARITY_NONE;
    huart_eps.Init.Mode         = UART_MODE_TX_RX;
    huart_eps.Init.HwFlowCtl    = UART_HWCONTROL_NONE;
    huart_eps.Init.OverSampling = UART_OVERSAMPLING_16;
    if (HAL_UART_Init(&huart_eps) != HAL_OK)
    {
        return false;
    }

    /* Receive-not-empty interrupt: one interrupt per byte (~11.5k/s max) */
    __HAL_UART_ENABLE_IT(&huart_eps, UART_IT_RXNE);
    HAL_NVIC_SetPriority(EPS_UART_IRQn, UART_RX_IRQ_PRIORITY, 0u);
    HAL_NVIC_EnableIRQ(EPS_UART_IRQn);
    return true;
}

bool eps_uart_send(const uint8_t *data, size_t len)
{
    if (data == NULL || len == 0u || len > UINT16_MAX)
    {
        return false;
    }
    return HAL_UART_Transmit(&huart_eps, (uint8_t *)data, (uint16_t)len,
                             EPS_UART_TX_TIMEOUT_MS) == HAL_OK;
}

bool eps_uart_read(uint8_t *byte, uint32_t timeout_ms)
{
    if (byte == NULL || rxStream == NULL)
    {
        return false;
    }
    return xStreamBufferReceive(rxStream, byte, 1u, pdMS_TO_TICKS(timeout_ms)) == 1u;
}

void eps_uart_flush(void)
{
    if (rxStream != NULL)
    {
        (void)xStreamBufferReset(rxStream);
    }
}

uint32_t eps_uart_rx_bytes(void)
{
    return rxBytes;
}

uint32_t eps_uart_overruns(void)
{
    return overruns;
}

void eps_uart_irq(void)
{
    BaseType_t woken = pdFALSE;
    uint32_t sr = EPS_UART->SR;

    /* Reading SR then DR clears RXNE and the error flags (ORE, NE, FE) */
    if ((sr & (USART_SR_RXNE | USART_SR_ORE | USART_SR_NE | USART_SR_FE)) != 0u)
    {
        uint8_t b = (uint8_t)(EPS_UART->DR & 0xFFu);
        if ((sr & USART_SR_ORE) != 0u)
        {
            overruns++;
        }
        if ((sr & USART_SR_RXNE) != 0u)
        {
            rxBytes++;
        }
        if ((sr & USART_SR_RXNE) != 0u &&
            xStreamBufferSendFromISR(rxStream, &b, 1u, &woken) != 1u)
        {
            overruns++;                 /* stream buffer full: task too slow */
        }
    }
    portYIELD_FROM_ISR(woken);
}
