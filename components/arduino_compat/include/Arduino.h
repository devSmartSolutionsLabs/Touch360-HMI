/*
 * Capa de compatibilidad Arduino -> ESP-IDF 6.1.
 * Permite compilar sin cambios el código de la rama update/hmi-interconnection.
 */
#ifndef ARDUINO_H_COMPAT_H
#define ARDUINO_H_COMPAT_H

#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <functional>

#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_attr.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define HIGH 1
#define LOW 0

#define INPUT 0
#define OUTPUT 1
#define INPUT_PULLUP 2

#define SERIAL_8N1 0

/* ------------------------------------------------------------------ */
/* String mínimo (suficiente para el código del proyecto)              */
/* ------------------------------------------------------------------ */
class String {
   public:
    String() { buffer_[0] = '\0'; }
    String(const char *text) { set(text); }
    String(const String &other) { set(other.buffer_); }
    String(int value) {
        snprintf(buffer_, sizeof(buffer_), "%d", value);
    }
    String(unsigned int value) {
        snprintf(buffer_, sizeof(buffer_), "%u", value);
    }
    String(float value) {
        snprintf(buffer_, sizeof(buffer_), "%.2f", (double)value);
    }

    String &operator=(const char *text) {
        set(text);
        return *this;
    }
    String &operator=(const String &other) {
        if (this != &other) {
            set(other.buffer_);
        }
        return *this;
    }

    const char *c_str() const { return buffer_; }
    size_t length() const { return strlen(buffer_); }

    bool operator==(const String &other) const {
        return strcmp(buffer_, other.buffer_) == 0;
    }
    bool operator!=(const String &other) const { return !(*this == other); }

    String operator+(const String &other) const {
        String result;
        snprintf(result.buffer_, sizeof(result.buffer_), "%s%s", buffer_,
                 other.buffer_);
        return result;
    }

    friend String operator+(const char *left, const String &right) {
        String result;
        snprintf(result.buffer_, sizeof(result.buffer_), "%s%s", left,
                 right.buffer_);
        return result;
    }

   private:
    void set(const char *text) {
        if (text == nullptr) {
            buffer_[0] = '\0';
            return;
        }
        snprintf(buffer_, sizeof(buffer_), "%s", text);
    }

    char buffer_[96];
};

/* ------------------------------------------------------------------ */
/* Serial de consola                                                   */
/* ------------------------------------------------------------------ */
class ConsoleSerial {
   public:
    void begin(unsigned long) {}
    void print(const char *text) {
        if (text != nullptr) {
            fputs(text, stdout);
        }
    }
    void print(char value) { fputc(value, stdout); }
    void print(int value) { printf("%d", value); }
    void print(unsigned int value) { printf("%u", value); }
    void println(const char *text = "") {
        print(text);
        fputc('\n', stdout);
    }
    void println(int value) { printf("%d\n", value); }
    void printf(const char *format, ...) {
        va_list args;
        va_start(args, format);
        vprintf(format, args);
        va_end(args);
    }
};

/* ------------------------------------------------------------------ */
/* HardwareSerial sobre el driver UART de ESP-IDF                      */
/* ------------------------------------------------------------------ */
class HardwareSerial {
   public:
    void setRxBufferSize(size_t size) { rx_buffer_size_ = size; }

    void begin(unsigned long baud,
               uint32_t config = SERIAL_8N1,
               int8_t rx_pin = -1,
               int8_t tx_pin = -1);

    void onReceive(const std::function<void()> &callback) {
        callback_ = callback;
    }

    int available();
    int read();
    size_t write(const uint8_t *data, size_t length);
    size_t write(const char *text) {
        return write((const uint8_t *)text, strlen(text));
    }
    size_t write(uint8_t value) { return write(&value, 1); }

    uart_port_t port() const { return port_; }

   private:
    static void rx_task(void *argument);
    void start_rx_task();

    uart_port_t port_ = UART_NUM_2;
    size_t rx_buffer_size_ = 512;
    bool installed_ = false;
    QueueHandle_t event_queue_ = nullptr;
    std::function<void()> callback_;
};

extern HardwareSerial Serial2;
extern ConsoleSerial Serial;

/* ------------------------------------------------------------------ */
/* GPIO estilo Arduino                                                 */
/* ------------------------------------------------------------------ */
void pinMode(uint8_t pin, uint8_t mode);
void digitalWrite(uint8_t pin, uint8_t value);
int digitalRead(uint8_t pin);

void delay(uint32_t milliseconds);
uint32_t millis();

#endif
