/* radio_hw.c - SPI1 + GPIO access to the RFM98PW (SX1278) radio. See radio_hw.h. */
#include "radio_hw.h"
#include "main.h"

#define SX1278_WRITE_BIT 0x80u
#define SX1278_ADDR_MASK 0x7Fu

static SPI_HandleTypeDef hspi_radio;
static bool initialised = false;

static void radio_gpio_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    RADIO_GPIO_CLK_ENABLE();

    /* NSS and NRESET idle high (chip deselected, not in reset) */
    HAL_GPIO_WritePin(RADIO_NSS_PORT, RADIO_NSS_PIN, GPIO_PIN_SET);
    HAL_GPIO_WritePin(RADIO_RST_PORT, RADIO_RST_PIN, GPIO_PIN_SET);

    gpio.Mode  = GPIO_MODE_OUTPUT_PP;
    gpio.Pull  = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    gpio.Pin   = RADIO_NSS_PIN;
    HAL_GPIO_Init(RADIO_NSS_PORT, &gpio);

    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    gpio.Pin   = RADIO_RST_PIN;
    HAL_GPIO_Init(RADIO_RST_PORT, &gpio);

    /* DIO0 / DIO1 are radio outputs. Plain inputs for now;
     * DIO0 becomes an interrupt in step 3. */
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_PULLDOWN;
    gpio.Pin  = RADIO_DIO0_PIN;
    HAL_GPIO_Init(RADIO_DIO0_PORT, &gpio);
    gpio.Pin  = RADIO_DIO1_PIN;
    HAL_GPIO_Init(RADIO_DIO1_PORT, &gpio);
}

radio_hw_status_t radio_hw_init(void)
{
    radio_gpio_init();

    /* SX1278: SPI mode 0 (CPOL 0, CPHA 0), MSB first, 8-bit */
    hspi_radio.Instance               = RADIO_SPI;
    hspi_radio.Init.Mode              = SPI_MODE_MASTER;
    hspi_radio.Init.Direction         = SPI_DIRECTION_2LINES;
    hspi_radio.Init.DataSize          = SPI_DATASIZE_8BIT;
    hspi_radio.Init.CLKPolarity       = SPI_POLARITY_LOW;
    hspi_radio.Init.CLKPhase          = SPI_PHASE_1EDGE;
    hspi_radio.Init.NSS               = SPI_NSS_SOFT;
    hspi_radio.Init.BaudRatePrescaler = RADIO_SPI_PRESCALER;
    hspi_radio.Init.FirstBit          = SPI_FIRSTBIT_MSB;
    hspi_radio.Init.TIMode            = SPI_TIMODE_DISABLE;
    hspi_radio.Init.CRCCalculation    = SPI_CRCCALCULATION_DISABLE;
    hspi_radio.Init.CRCPolynomial     = 7;

    if (HAL_SPI_Init(&hspi_radio) != HAL_OK)
    {
        return RADIO_HW_ERR_SPI;
    }
    initialised = true;
    return RADIO_HW_OK;
}

void radio_hw_reset(void)
{
    radio_hw_set_reset(true);
    HAL_Delay(1);
    radio_hw_set_reset(false);
    HAL_Delay(10);
}

void radio_hw_select(bool selected)
{
    HAL_GPIO_WritePin(RADIO_NSS_PORT, RADIO_NSS_PIN,
                      selected ? GPIO_PIN_RESET : GPIO_PIN_SET);
}

void radio_hw_set_reset(bool asserted)
{
    HAL_GPIO_WritePin(RADIO_RST_PORT, RADIO_RST_PIN,
                      asserted ? GPIO_PIN_RESET : GPIO_PIN_SET);
}

void radio_hw_enable_dio0_irq(void)
{
    GPIO_InitTypeDef gpio = {0};

    gpio.Pin  = RADIO_DIO0_PIN;
    gpio.Mode = GPIO_MODE_IT_RISING;
    gpio.Pull = GPIO_PULLDOWN;
    HAL_GPIO_Init(RADIO_DIO0_PORT, &gpio);

    HAL_NVIC_SetPriority(RADIO_DIO0_EXTI_IRQn, RADIO_DIO0_IRQ_PRIORITY, 0u);
    HAL_NVIC_EnableIRQ(RADIO_DIO0_EXTI_IRQn);
}

void radio_hw_drive_dio2_low(bool drive)
{
    GPIO_InitTypeDef gpio = {0};

    HAL_GPIO_WritePin(RADIO_DIO2_PORT, RADIO_DIO2_PIN, GPIO_PIN_RESET);
    gpio.Pin   = RADIO_DIO2_PIN;
    gpio.Mode  = drive ? GPIO_MODE_OUTPUT_PP : GPIO_MODE_INPUT;
    gpio.Pull  = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(RADIO_DIO2_PORT, &gpio);
}

bool radio_hw_dio0(void)
{
    return HAL_GPIO_ReadPin(RADIO_DIO0_PORT, RADIO_DIO0_PIN) == GPIO_PIN_SET;
}

bool radio_hw_dio1(void)
{
    return HAL_GPIO_ReadPin(RADIO_DIO1_PORT, RADIO_DIO1_PIN) == GPIO_PIN_SET;
}

radio_hw_status_t radio_hw_transfer(const uint8_t *tx, uint8_t *rx, size_t len)
{
    if (!initialised)
    {
        return RADIO_HW_ERR_NOT_INIT;
    }
    if (len == 0u || len > UINT16_MAX)
    {
        return RADIO_HW_ERR_ARG;
    }

    /* Bounded loop: one byte per iteration, so NULL tx/rx need no scratch buffer */
    for (size_t i = 0; i < len; i++)
    {
        uint8_t out = (tx != NULL) ? tx[i] : 0x00u;
        uint8_t in  = 0u;
        if (HAL_SPI_TransmitReceive(&hspi_radio, &out, &in, 1u,
                                    RADIO_HW_SPI_TIMEOUT_MS) != HAL_OK)
        {
            return RADIO_HW_ERR_SPI;
        }
        if (rx != NULL)
        {
            rx[i] = in;
        }
    }
    return RADIO_HW_OK;
}

radio_hw_status_t radio_hw_read_reg(uint8_t addr, uint8_t *value)
{
    if (value == NULL || addr > SX1278_ADDR_MASK)
    {
        return RADIO_HW_ERR_ARG;
    }
    uint8_t tx[2] = { (uint8_t)(addr & SX1278_ADDR_MASK), 0x00u };
    uint8_t rx[2] = { 0u, 0u };

    radio_hw_select(true);
    radio_hw_status_t st = radio_hw_transfer(tx, rx, sizeof tx);
    radio_hw_select(false);

    if (st == RADIO_HW_OK)
    {
        *value = rx[1];
    }
    return st;
}

radio_hw_status_t radio_hw_write_reg(uint8_t addr, uint8_t value)
{
    if (addr > SX1278_ADDR_MASK)
    {
        return RADIO_HW_ERR_ARG;
    }
    uint8_t tx[2] = { (uint8_t)(SX1278_WRITE_BIT | addr), value };

    radio_hw_select(true);
    radio_hw_status_t st = radio_hw_transfer(tx, NULL, sizeof tx);
    radio_hw_select(false);
    return st;
}

/* Write a test pattern to RegSyncValue1, read it back, restore the old value. */
static radio_hw_status_t radio_readback_test(uint8_t *readback)
{
    const uint8_t pattern = 0xA5u;
    uint8_t saved = 0u;
    radio_hw_status_t st = radio_hw_read_reg(SX1278_REG_SYNC_VALUE1, &saved);

    if (st == RADIO_HW_OK)
    {
        st = radio_hw_write_reg(SX1278_REG_SYNC_VALUE1, pattern);
    }
    if (st == RADIO_HW_OK)
    {
        st = radio_hw_read_reg(SX1278_REG_SYNC_VALUE1, readback);
    }
    if (st == RADIO_HW_OK)
    {
        st = radio_hw_write_reg(SX1278_REG_SYNC_VALUE1, saved);
    }
    if (st == RADIO_HW_OK && *readback != pattern)
    {
        st = RADIO_HW_ERR_READBACK;
    }
    return st;
}

radio_hw_status_t radio_hw_self_test(radio_hw_test_t *result)
{
    if (result == NULL)
    {
        return RADIO_HW_ERR_ARG;
    }
    uint8_t frf[3] = { 0u, 0u, 0u };

    radio_hw_reset();

    radio_hw_status_t st = radio_hw_read_reg(SX1278_REG_VERSION, &result->version);
    if (st == RADIO_HW_OK)
    {
        st = radio_hw_read_reg(SX1278_REG_OP_MODE, &result->op_mode);
    }
    for (uint8_t i = 0u; (i < 3u) && (st == RADIO_HW_OK); i++)
    {
        st = radio_hw_read_reg((uint8_t)(SX1278_REG_FRF_MSB + i), &frf[i]);
    }
    result->frf = ((uint32_t)frf[0] << 16) | ((uint32_t)frf[1] << 8) | frf[2];

    if (st == RADIO_HW_OK && result->version != SX1278_VERSION_EXPECTED)
    {
        return RADIO_HW_ERR_VERSION;
    }
    if (st == RADIO_HW_OK)
    {
        st = radio_readback_test(&result->readback);
    }
    return st;
}
