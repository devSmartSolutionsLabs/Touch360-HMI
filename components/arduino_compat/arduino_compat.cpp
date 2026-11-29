#include "Arduino.h"

#include <cstring>

#include "Adafruit_PCF8574.h"
#include "Adafruit_PWMServoDriver.h"
#include "Preferences.h"
#include "Wire.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "nvs.h"

static const char *TAG = "compat";

HardwareSerial Serial2;
ConsoleSerial Serial;

/* ------------------------------------------------------------------ */
/* UART                                                                */
/* ------------------------------------------------------------------ */
void HardwareSerial::begin(unsigned long baud,
                           uint32_t config,
                           int8_t rx_pin,
                           int8_t tx_pin) {
    (void)config;

    uart_config_t uart_config = {};
    uart_config.baud_rate = (int)baud;
    uart_config.data_bits = UART_DATA_8_BITS;
    uart_config.parity = UART_PARITY_DISABLE;
    uart_config.stop_bits = UART_STOP_BITS_1;
    uart_config.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    uart_config.source_clk = UART_SCLK_DEFAULT;

    if (!installed_) {
        const size_t rx_size = rx_buffer_size_ < 1024 ? 1024 : rx_buffer_size_;
        const esp_err_t error =
            uart_driver_install(port_, rx_size, 2048, 20, &event_queue_, 0);
        if (error != ESP_OK) {
            ESP_LOGE(TAG, "uart_driver_install: %s", esp_err_to_name(error));
            return;
        }
        installed_ = true;
    }

    uart_param_config(port_, &uart_config);
    if (rx_pin >= 0 || tx_pin >= 0) {
        uart_set_pin(port_, tx_pin, rx_pin, UART_PIN_NO_CHANGE,
                     UART_PIN_NO_CHANGE);
    }
    uart_set_rx_timeout(port_, 3);
    start_rx_task();
}

void HardwareSerial::start_rx_task() {
    static bool started = false;
    if (started) {
        return;
    }
    started = true;
    xTaskCreate(&HardwareSerial::rx_task, "uart_rx", 4096, this, 10, nullptr);
}

void HardwareSerial::rx_task(void *argument) {
    HardwareSerial *self = static_cast<HardwareSerial *>(argument);
    uart_event_t event;

    while (true) {
        if (xQueueReceive(self->event_queue_, &event, portMAX_DELAY) == pdTRUE) {
            if (event.type == UART_DATA && self->callback_) {
                self->callback_();
            }
        }
    }
}

int HardwareSerial::available() {
    size_t length = 0;
    if (uart_get_buffered_data_len(port_, &length) != ESP_OK) {
        return 0;
    }
    return (int)length;
}

int HardwareSerial::read() {
    uint8_t value = 0;
    if (uart_read_bytes(port_, &value, 1, 0) == 1) {
        return value;
    }
    return -1;
}

size_t HardwareSerial::write(const uint8_t *data, size_t length) {
    return (size_t)uart_write_bytes(port_, data, length);
}

/* ------------------------------------------------------------------ */
/* GPIO                                                                */
/* ------------------------------------------------------------------ */
void pinMode(uint8_t pin, uint8_t mode) {
    const gpio_num_t gpio = (gpio_num_t)pin;
    gpio_reset_pin(gpio);
    if (mode == OUTPUT) {
        gpio_set_direction(gpio, GPIO_MODE_OUTPUT);
    } else if (mode == INPUT_PULLUP) {
        gpio_set_direction(gpio, GPIO_MODE_INPUT);
        gpio_set_pull_mode(gpio, GPIO_PULLUP_ONLY);
    } else {
        gpio_set_direction(gpio, GPIO_MODE_INPUT);
    }
}

void digitalWrite(uint8_t pin, uint8_t value) {
    gpio_set_level((gpio_num_t)pin, value ? 1 : 0);
}

int digitalRead(uint8_t pin) {
    return gpio_get_level((gpio_num_t)pin);
}

void delay(uint32_t milliseconds) { vTaskDelay(pdMS_TO_TICKS(milliseconds)); }

uint32_t millis() { return (uint32_t)(esp_timer_get_time() / 1000); }

/* ------------------------------------------------------------------ */
/* Preferences sobre NVS                                               */
/* ------------------------------------------------------------------ */
bool Preferences::begin(const char *name, bool read_only) {
    end();
    const esp_err_t error = nvs_open(
        name, read_only ? NVS_READONLY : NVS_READWRITE, &handle_);
    open_ = (error == ESP_OK);
    if (!open_) {
        ESP_LOGW(TAG, "nvs_open(%s): %s", name, esp_err_to_name(error));
    }
    return open_;
}

void Preferences::end() {
    if (open_) {
        nvs_close(handle_);
        handle_ = 0;
        open_ = false;
    }
}

unsigned int Preferences::getUInt(const char *key,
                                  unsigned int default_value) {
    uint32_t value = default_value;
    if (open_) {
        nvs_get_u32(handle_, key, &value);
    }
    return value;
}

unsigned int Preferences::getUInt(const char *key,
                                  unsigned int default_value) const {
    uint32_t value = default_value;
    if (open_) {
        nvs_get_u32(handle_, key, &value);
    }
    return value;
}

int Preferences::getInt(const char *key, int default_value) {
    int32_t value = default_value;
    if (open_) {
        nvs_get_i32(handle_, key, &value);
    }
    return value;
}

size_t Preferences::putUInt(const char *key, unsigned int value) {
    if (!open_) {
        return 0;
    }
    nvs_set_u32(handle_, key, value);
    return nvs_commit(handle_) == ESP_OK ? 1 : 0;
}

size_t Preferences::putInt(const char *key, int value) {
    if (!open_) {
        return 0;
    }
    nvs_set_i32(handle_, key, value);
    return nvs_commit(handle_) == ESP_OK ? 1 : 0;
}

String Preferences::getString(const char *key, const char *default_value) {
    char buffer[96] = {};
    if (open_) {
        size_t length = sizeof(buffer);
        if (nvs_get_str(handle_, key, buffer, &length) != ESP_OK) {
            return String(default_value);
        }
        return String(buffer);
    }
    return String(default_value);
}

size_t Preferences::putString(const char *key, const String &value) {
    return putString(key, value.c_str());
}

size_t Preferences::putString(const char *key, const char *value) {
    if (!open_) {
        return 0;
    }
    nvs_set_str(handle_, key, value);
    return nvs_commit(handle_) == ESP_OK ? 1 : 0;
}

/* ------------------------------------------------------------------ */
/* I2C                                                                 */
/* ------------------------------------------------------------------ */
TwoWire Wire;

static i2c_master_bus_handle_t s_i2c_bus = nullptr;

struct CompatI2cDevice {
    uint8_t address;
    i2c_master_dev_handle_t handle;
};

static CompatI2cDevice s_i2c_devices[4] = {};
static int s_i2c_device_count = 0;

bool TwoWire::begin(int sda, int scl, uint32_t frequency) {
    (void)frequency;
    if (s_i2c_bus != nullptr) {
        return true;
    }

    i2c_master_bus_config_t config = {};
    config.i2c_port = I2C_NUM_0;
    config.sda_io_num = (gpio_num_t)sda;
    config.scl_io_num = (gpio_num_t)scl;
    config.clk_source = I2C_CLK_SRC_DEFAULT;
    config.glitch_ignore_cnt = 7;
    config.flags.enable_internal_pullup = true;

    const esp_err_t error = i2c_new_master_bus(&config, &s_i2c_bus);
    if (error != ESP_OK) {
        ESP_LOGE(TAG, "i2c_new_master_bus: %s", esp_err_to_name(error));
        s_i2c_bus = nullptr;
        return false;
    }
    return true;
}

static i2c_master_dev_handle_t compat_i2c_device(uint8_t address) {
    if (s_i2c_bus == nullptr) {
        return nullptr;
    }
    for (int index = 0; index < s_i2c_device_count; ++index) {
        if (s_i2c_devices[index].address == address) {
            return s_i2c_devices[index].handle;
        }
    }
    if (s_i2c_device_count >= (int)(sizeof(s_i2c_devices) /
                                    sizeof(s_i2c_devices[0]))) {
        return nullptr;
    }

    i2c_device_config_t config = {};
    config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    config.device_address = address;
    config.scl_speed_hz = 100000;

    i2c_master_dev_handle_t handle = nullptr;
    if (i2c_master_bus_add_device(s_i2c_bus, &config, &handle) != ESP_OK) {
        return nullptr;
    }
    s_i2c_devices[s_i2c_device_count].address = address;
    s_i2c_devices[s_i2c_device_count].handle = handle;
    ++s_i2c_device_count;
    return handle;
}

bool compat_i2c_write(uint8_t address, const uint8_t *data, size_t length) {
    i2c_master_dev_handle_t device = compat_i2c_device(address);
    if (device == nullptr) {
        return false;
    }
    return i2c_master_transmit(device, data, length, 100) == ESP_OK;
}

bool compat_i2c_read(uint8_t address, uint8_t *data, size_t length) {
    i2c_master_dev_handle_t device = compat_i2c_device(address);
    if (device == nullptr) {
        return false;
    }
    return i2c_master_receive(device, data, length, 100) == ESP_OK;
}

/* ------------------------------------------------------------------ */
/* PCF8574                                                             */
/* ------------------------------------------------------------------ */
bool Adafruit_PCF8574::begin(uint8_t address) {
    address_ = address;
    output_ = 0xFF;
    ready_ = true;
    return update(), ready_;
}

bool Adafruit_PCF8574::begin(uint8_t address, TwoWire *wire) {
    (void)wire;
    return begin(address);
}

void Adafruit_PCF8574::update() {
    ready_ = compat_i2c_write(address_, &output_, 1);
}

void Adafruit_PCF8574::pinMode(uint8_t pin, uint8_t mode) {
    if (mode == OUTPUT) {
        output_ &= (uint8_t)~(1U << pin);
    } else {
        output_ |= (uint8_t)(1U << pin);
    }
    update();
}

void Adafruit_PCF8574::digitalWrite(uint8_t pin, uint8_t value) {
    if (value) {
        output_ |= (uint8_t)(1U << pin);
    } else {
        output_ &= (uint8_t)~(1U << pin);
    }
    update();
}

bool Adafruit_PCF8574::digitalRead(uint8_t pin) {
    uint8_t value = 0xFF;
    if (!compat_i2c_read(address_, &value, 1)) {
        return true;
    }
    return ((value >> pin) & 1U) != 0;
}

/* ------------------------------------------------------------------ */
/* PCA9685                                                             */
/* ------------------------------------------------------------------ */
Adafruit_PWMServoDriver::Adafruit_PWMServoDriver(uint8_t address, TwoWire *wire)
    : address_(address) {
    (void)wire;
}

Adafruit_PWMServoDriver::Adafruit_PWMServoDriver(uint8_t address, TwoWire &wire)
    : address_(address) {
    (void)wire;
}

void Adafruit_PWMServoDriver::write_reg(uint8_t reg, uint8_t value) {
    const uint8_t buffer[2] = {reg, value};
    compat_i2c_write(address_, buffer, sizeof(buffer));
}

uint8_t Adafruit_PWMServoDriver::read_reg(uint8_t reg) {
    uint8_t value = 0;
    compat_i2c_write(address_, &reg, 1);
    compat_i2c_read(address_, &value, 1);
    return value;
}

bool Adafruit_PWMServoDriver::begin() {
    write_reg(0x00, 0x00);  // MODE1
    write_reg(0x01, 0x04);  // MODE2: totem pole
    write_reg(0x00, 0x20);  // MODE1: auto-increment
    ready_ = true;
    return true;
}

void Adafruit_PWMServoDriver::setOscillatorFrequency(uint32_t frequency) {
    oscillator_frequency_ = frequency;
}

void Adafruit_PWMServoDriver::setPWMFreq(float frequency) {
    float prescale_value =
        ((float)oscillator_frequency_ / (frequency * 4096.0f)) - 1.0f;
    if (prescale_value < 3.0f) {
        prescale_value = 3.0f;
    }
    uint8_t prescale = (uint8_t)(prescale_value + 0.5f);

    const uint8_t old_mode = read_reg(0x00);
    write_reg(0x00, (uint8_t)((old_mode & 0x7F) | 0x10));  // sleep
    write_reg(0xFE, prescale);
    write_reg(0x00, old_mode);
    vTaskDelay(pdMS_TO_TICKS(5));
}

void Adafruit_PWMServoDriver::setPWM(uint8_t channel,
                                     uint16_t on,
                                     uint16_t off) {
    const uint8_t buffer[5] = {
        (uint8_t)(0x06 + 4 * channel),
        (uint8_t)(on & 0xFF),
        (uint8_t)(on >> 8),
        (uint8_t)(off & 0xFF),
        (uint8_t)(off >> 8),
    };
    compat_i2c_write(address_, buffer, sizeof(buffer));
}

void Adafruit_PWMServoDriver::setPin(uint8_t channel,
                                     uint16_t value,
                                     bool invert) {
    (void)invert;
    if (value == 0) {
        setPWM(channel, 0, 4096);
    } else if (value >= 4096) {
        setPWM(channel, 4096, 0);
    } else {
        setPWM(channel, 0, value);
    }
}
