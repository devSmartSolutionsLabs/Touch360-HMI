#include "Control.hpp"
#include "Motor.hpp"
#include "Status.hpp"
#include "Watcher.hpp"

Motor *motor;

/* Control de la aceleración del motor (igual que la rama original). */
void IRAM_ATTR interruptMotorSecondHand(void *arg) {
    (void)arg;
    if (motor->getStatus() == Status::RUNNING) {
        motor->incrementAngularVelocity();
    }
    if (motor->getStatus() == Status::RUNNING_WITH_BREAK &&
        motor->decrementAngularVelocity() == 0) {
        esp_timer_stop(motor->secondHandTimer);
        motor->secondHandTimer = nullptr;
    }
}

void setup() {
    Serial2.begin(115200, SERIAL_8N1, 5, 14);
    pinMode(25, OUTPUT);
    pinMode(26, OUTPUT);
    pinMode(27, OUTPUT);
    Serial.begin(115200);

    motor = Motor::getInstance();

    Watcher *watcher = new Watcher("wtc");
    watcher->start();
}

void loop() { vTaskDelay(1 / portTICK_PERIOD_MS); }
