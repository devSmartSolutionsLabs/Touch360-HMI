#include "Control.hpp"
#include "Motor.hpp"
#include "Status.hpp"
#include "Watcher.hpp"

Motor *motor;

/* Rampa de velocidad del motor. */
void IRAM_ATTR interruptMotorSecondHand(void *arg) {
    (void)arg;

    if (motor->getState() != MachineState::RUNNING) {
        motor->stopRamp();
        return;
    }

    if (motor->getPhase() == RunPhase::ACCELERATING) {
        if (motor->incrementAngularVelocity() >=
            motor->getMaxAngularVelocity()) {
            motor->stopRamp();
        }
    } else if (motor->getPhase() == RunPhase::DECELERATING) {
        if (motor->decrementAngularVelocity() <= 0) {
            motor->stopRamp();
        }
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
