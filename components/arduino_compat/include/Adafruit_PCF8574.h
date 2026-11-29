#ifndef ADAFRUIT_PCF8574_COMPAT_H
#define ADAFRUIT_PCF8574_COMPAT_H

#include <cstdint>

#include "Wire.h"

class Adafruit_PCF8574 {
   public:
    bool begin(uint8_t address = 0x20);
    bool begin(uint8_t address, TwoWire *wire);

    void pinMode(uint8_t pin, uint8_t mode);
    void digitalWrite(uint8_t pin, uint8_t value);
    bool digitalRead(uint8_t pin);

   private:
    void update();

    uint8_t address_ = 0x20;
    uint8_t output_ = 0xFF;
    bool ready_ = false;
};

#endif
