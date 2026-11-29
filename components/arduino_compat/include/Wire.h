#ifndef WIRE_COMPAT_H
#define WIRE_COMPAT_H

#include <cstddef>
#include <cstdint>

class TwoWire {
   public:
    bool begin(int sda = -1, int scl = -1, uint32_t frequency = 100000);
};

extern TwoWire Wire;

/* Utilidades I2C compartidas por los shims de PCF8574 y PCA9685. */
bool compat_i2c_write(uint8_t address, const uint8_t *data, size_t length);
bool compat_i2c_read(uint8_t address, uint8_t *data, size_t length);

#endif
