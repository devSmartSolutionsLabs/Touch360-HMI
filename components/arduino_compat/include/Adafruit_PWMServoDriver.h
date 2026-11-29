#ifndef ADAFRUIT_PWM_SERVO_DRIVER_COMPAT_H
#define ADAFRUIT_PWM_SERVO_DRIVER_COMPAT_H

#include <cstdint>

#include "Wire.h"

class Adafruit_PWMServoDriver {
   public:
    Adafruit_PWMServoDriver(uint8_t address = 0x40, TwoWire *wire = nullptr);
    Adafruit_PWMServoDriver(uint8_t address, TwoWire &wire);

    bool begin();
    void setOscillatorFrequency(uint32_t frequency);
    void setPWMFreq(float frequency);
    void setPWM(uint8_t channel, uint16_t on, uint16_t off);
    void setPin(uint8_t channel, uint16_t value, bool invert = false);

   private:
    void write_reg(uint8_t reg, uint8_t value);
    uint8_t read_reg(uint8_t reg);

    uint8_t address_ = 0x40;
    uint32_t oscillator_frequency_ = 27000000;
    bool ready_ = false;
};

#endif
