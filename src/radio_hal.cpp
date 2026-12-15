/* radio_hal.cpp - RadioLib hardware adapter. See radio_hal.hpp. */
#include "radio_hal.hpp"

#include "main.h"
#include "radio_hw.h"
#include "FreeRTOS.h"
#include "task.h"

/* Values RadioLib passes to pinMode()/digitalWrite()/attachInterrupt() */
static constexpr uint32_t HAL_MODE_INPUT  = 0u;
static constexpr uint32_t HAL_MODE_OUTPUT = 1u;
static constexpr uint32_t HAL_LEVEL_LOW   = 0u;
static constexpr uint32_t HAL_LEVEL_HIGH  = 1u;
static constexpr uint32_t HAL_EDGE_RISING = 1u;
static constexpr uint32_t HAL_EDGE_FALLING = 2u;

Stm32RadioHal::Stm32RadioHal()
    : RadioLibHal(HAL_MODE_INPUT, HAL_MODE_OUTPUT, HAL_LEVEL_LOW, HAL_LEVEL_HIGH,
                  HAL_EDGE_RISING, HAL_EDGE_FALLING)
{
}

/* All radio pins are configured once by radio_hw_init(); nothing to do here. */
void Stm32RadioHal::pinMode(uint32_t pin, uint32_t mode)
{
    (void)pin;
    (void)mode;
}

void Stm32RadioHal::digitalWrite(uint32_t pin, uint32_t value)
{
    const bool low = (value == HAL_LEVEL_LOW);
    switch (pin)
    {
    case RADIO_PIN_NSS: radio_hw_select(low);    break; /* NSS low = selected  */
    case RADIO_PIN_RST: radio_hw_set_reset(low); break; /* RST low = in reset  */
    default:            break;                         /* RADIOLIB_NC, inputs */
    }
}

uint32_t Stm32RadioHal::digitalRead(uint32_t pin)
{
    bool high = false;
    switch (pin)
    {
    case RADIO_PIN_DIO0: high = radio_hw_dio0(); break;
    case RADIO_PIN_DIO1: high = radio_hw_dio1(); break;
    default:             break;
    }
    return high ? HAL_LEVEL_HIGH : HAL_LEVEL_LOW;
}

/* Step 2 uses polling only. The callback is stored now; step 3 wires DIO0 to EXTI. */
void Stm32RadioHal::attachInterrupt(uint32_t interruptNum, void (*interruptCb)(void), uint32_t mode)
{
    (void)mode;
    if (interruptNum == RADIO_PIN_DIO0)
    {
        dio0Callback = interruptCb;
    }
}

void Stm32RadioHal::detachInterrupt(uint32_t interruptNum)
{
    if (interruptNum == RADIO_PIN_DIO0)
    {
        dio0Callback = nullptr;
    }
}

/* Inside a task: sleep so other tasks run. Before the scheduler starts: busy-wait. */
void Stm32RadioHal::delay(RadioLibTime_t ms)
{
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING)
    {
        vTaskDelay(pdMS_TO_TICKS(ms));
    }
    else
    {
        HAL_Delay(ms);
    }
}

void Stm32RadioHal::delayMicroseconds(RadioLibTime_t us)
{
    const RadioLibTime_t start = micros();
    while ((micros() - start) < us)
    {
        /* RadioLib only uses this for delays of a few microseconds */
    }
}

RadioLibTime_t Stm32RadioHal::millis()
{
    return HAL_GetTick();
}

/* Microseconds = 1 ms tick count + elapsed part of the current SysTick period.
 * Wraps at 2^32 us (~71 min), like Arduino's micros(), so differences stay valid. */
RadioLibTime_t Stm32RadioHal::micros()
{
    uint32_t ms;
    uint32_t val;
    do
    {
        ms  = HAL_GetTick();
        val = SysTick->VAL;
    } while (ms != HAL_GetTick()); /* retry if the tick changed while reading */

    const uint32_t load = SysTick->LOAD + 1u;
    return (ms * 1000u) + (((load - val) * 1000u) / load);
}

long Stm32RadioHal::pulseIn(uint32_t pin, uint32_t state, RadioLibTime_t timeout)
{
    (void)pin;
    (void)state;
    (void)timeout;
    return 0; /* not used by SX127x */
}

int16_t Stm32RadioHal::spiBegin()
{
    return RADIOLIB_ERR_NONE; /* SPI1 is set up by radio_hw_init() */
}

void Stm32RadioHal::spiBeginTransaction()
{
}

int16_t Stm32RadioHal::spiTransfer(uint8_t *out, size_t len, uint8_t *in)
{
    return (radio_hw_transfer(out, in, len) == RADIO_HW_OK) ? RADIOLIB_ERR_NONE
                                                            : RADIOLIB_ERR_SPI_CMD_FAILED;
}

void Stm32RadioHal::spiEndTransaction()
{
}

int16_t Stm32RadioHal::spiEnd()
{
    return RADIOLIB_ERR_NONE;
}
