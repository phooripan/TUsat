/* radio_hal.hpp - RadioLib hardware adapter for STM32Cube HAL + FreeRTOS.
 *
 * RadioLib talks to hardware only through a RadioLibHal object. This one maps
 * RadioLib's "pins" to the radio_hw layer, so RadioLib never touches the HAL
 * directly. Pin numbers below are logical IDs, not STM32 pin numbers.
 */
#ifndef RADIO_HAL_HPP
#define RADIO_HAL_HPP

#include <RadioLib.h>

enum RadioPin : uint32_t {
    RADIO_PIN_NSS  = 1,
    RADIO_PIN_RST  = 2,
    RADIO_PIN_DIO0 = 3,
    RADIO_PIN_DIO1 = 4,
};

class Stm32RadioHal : public RadioLibHal {
public:
    Stm32RadioHal();

    void pinMode(uint32_t pin, uint32_t mode) override;
    void digitalWrite(uint32_t pin, uint32_t value) override;
    uint32_t digitalRead(uint32_t pin) override;
    void attachInterrupt(uint32_t interruptNum, void (*interruptCb)(void), uint32_t mode) override;
    void detachInterrupt(uint32_t interruptNum) override;
    void delay(RadioLibTime_t ms) override;
    void delayMicroseconds(RadioLibTime_t us) override;
    RadioLibTime_t millis() override;
    RadioLibTime_t micros() override;
    long pulseIn(uint32_t pin, uint32_t state, RadioLibTime_t timeout) override;
    int16_t spiBegin() override;
    void spiBeginTransaction() override;
    int16_t spiTransfer(uint8_t *out, size_t len, uint8_t *in) override;
    void spiEndTransaction() override;
    int16_t spiEnd() override;

    /** DIO0 callback registered by RadioLib; called from the EXTI interrupt (step 3). */
    void (*dio0Callback)(void) = nullptr;
};

#endif /* RADIO_HAL_HPP */
