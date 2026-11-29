#include "Motor.hpp"

#include <Adafruit_PCF8574.h>
#include <Adafruit_PWMServoDriver.h>

#include "Stone_HMI_Define.h"
#include "log_store.hpp"

Motor * Motor::motor = nullptr;

Motor * Motor::getInstance() {
	if(motor == nullptr) {
		motor = new Motor("motor");
	}

	return motor;
}

Motor::Motor() : Thread("mtr", 1) {
}

Motor::Motor(const char * name)
	: Thread(name),
	  paperUpStatus(Commodity::MISSING),
	  paperDownStatus(Commodity::MISSING),
	  maxAngularVelocity(0),
	  angularVelocity(0),
	  maxSpinsQuantity(0),
	  currentSpinsQuantity(0),
	  state(MachineState::IDLE),
	  stopReason(StopReason::NONE),
	  phase(RunPhase::STEADY),
	  spinsAtStop(0) {
	this->maxAngularVelocity = this->control->getMaxVelocity();
	this->maxSpinsQuantity =
	    this->control->getRollQuantity(this->control->getSelectedRoll());

	// This motor will run forever
	Thread::start();
}

/* ------------------------------------------------------------------ */
/* Acciones de la máquina de estados                                   */
/* ------------------------------------------------------------------ */
void Motor::startRamp() {
	if(this->secondHandTimer == nullptr) {
		const esp_timer_create_args_t args = {
			.callback = &interruptMotorSecondHand,
			.arg = NULL,
			.dispatch_method = ESP_TIMER_TASK,
			.name = "motor_ramp"
		};
		esp_timer_create(&args, &this->secondHandTimer);
	}
	esp_timer_stop(this->secondHandTimer);
	esp_timer_start_periodic(this->secondHandTimer, 1000000 / 100);
}

void Motor::stopRamp() {
	if(this->secondHandTimer != nullptr) {
		esp_timer_stop(this->secondHandTimer);
	}
}

void Motor::enterRunning(bool resetSpins) {
	if(resetSpins) {
		this->currentSpinsQuantity = 0;
	}
	this->spinsAtStop = 0;
	this->stopReason = StopReason::NONE;
	this->state = MachineState::RUNNING;
	this->phase = RunPhase::ACCELERATING;
	this->angularVelocity = 0;
	this->startRamp();
}

void Motor::goStopped(StopReason reason) {
	this->spinsAtStop = this->currentSpinsQuantity;
	this->stopReason = reason;
	this->state = MachineState::STOPPED;
	this->angularVelocity = 0;
	this->stopRamp();
}

void Motor::startMachine() {
	if(this->state != MachineState::IDLE) {
		return;
	}
	if(this->maxSpinsQuantity == 0) {
		Serial.print("No spins configured\n");
		log_event("START_REJECTED no_spins");
		return;
	}
	if(this->paperUpStatus != Commodity::PRESENT ||
	   this->paperDownStatus != Commodity::PRESENT) {
		Serial.print("Missing commodities\n");
		log_event("START_REJECTED paper");
		return;
	}
	this->enterRunning(false);
	log_event("START spins=%u vel=%d", this->maxSpinsQuantity,
	          this->maxAngularVelocity);
}

void Motor::pause() {
	if(this->state != MachineState::RUNNING) {
		return;
	}
	this->state = MachineState::PAUSED;
	this->angularVelocity = 0;
	this->stopRamp();
	log_event("PAUSE spins=%u", this->currentSpinsQuantity);
}

void Motor::resume() {
	if(this->state != MachineState::PAUSED) {
		return;
	}
	if(this->paperUpStatus != Commodity::PRESENT ||
	   this->paperDownStatus != Commodity::PRESENT) {
		Serial.print("Missing commodities\n");
		log_event("RESUME_REJECTED paper");
		return;
	}
	this->enterRunning(false);
	log_event("RESUME spins=%u", this->currentSpinsQuantity);
}

void Motor::restart() {
	if(this->state != MachineState::COMPLETED) {
		return;
	}
	if(this->maxSpinsQuantity == 0 ||
	   this->paperUpStatus != Commodity::PRESENT ||
	   this->paperDownStatus != Commodity::PRESENT) {
		return;
	}
	this->enterRunning(true);
	log_event("RESTART spins=%u", this->currentSpinsQuantity);
}

void Motor::stopByOperator() {
	if(this->state == MachineState::RUNNING ||
	   this->state == MachineState::PAUSED) {
		this->goStopped(StopReason::OPERATOR);
		log_event("STOP spins=%u", this->spinsAtStop);
	}
}

void Motor::acknowledge() {
	if(this->state != MachineState::STOPPED) {
		return;
	}
	this->currentSpinsQuantity = 0;
	this->spinsAtStop = 0;
	this->stopReason = StopReason::NONE;
	this->state = MachineState::IDLE;
	log_event("ACK->IDLE");
}

void Motor::paperCut(bool upper) {
	if(this->state == MachineState::RUNNING ||
	   this->state == MachineState::PAUSED) {
		this->goStopped(upper ? StopReason::PAPER_UP
		                      : StopReason::PAPER_DOWN);
		log_event("PAPER_CUT %s spins=%u", upper ? "up" : "down",
		          this->spinsAtStop);
	}
}

void Motor::enterTest() {
	if(this->state != MachineState::IDLE) {
		return;
	}
	this->state = MachineState::TEST;
	this->angularVelocity = 100;
	log_event("TEST_ON");
}

void Motor::exitTest() {
	if(this->state != MachineState::TEST) {
		return;
	}
	this->state = MachineState::IDLE;
	this->angularVelocity = 0;
	log_event("TEST_OFF");
}

/* ------------------------------------------------------------------ */
/* Datos                                                               */
/* ------------------------------------------------------------------ */
void Motor::setMaxSpinsQuantity(unsigned int maxSpinsQuantity) {
	this->maxSpinsQuantity = maxSpinsQuantity;
}

void Motor::resetCurrentSpinsQuantity() {
	this->currentSpinsQuantity = 0;
}

int Motor::getAngularVelocity() const { return this->angularVelocity; }

unsigned int Motor::getMaxSpinsQuantity() const {
	return this->maxSpinsQuantity;
}

unsigned int Motor::getCurrentSpinsQuantity() const {
	return this->currentSpinsQuantity;
}

unsigned int Motor::getSpinsAtStop() const { return this->spinsAtStop; }

void Motor::incrementCurrentSpinsQuantity() {
	if(this->currentSpinsQuantity < this->maxSpinsQuantity) {
		++this->currentSpinsQuantity;
	}
}

int Motor::incrementAngularVelocity() {
	if(this->angularVelocity >= this->maxAngularVelocity) {
		this->angularVelocity = this->maxAngularVelocity;
		this->phase = RunPhase::STEADY;
		return this->angularVelocity;
	}
	return ++this->angularVelocity;
}

int Motor::decrementAngularVelocity() {
	if(this->angularVelocity < 1) {
		this->angularVelocity = 0;
		return 0;
	}
	return --this->angularVelocity;
}

void Motor::setMaxAngularVelocity(int maxAngularVelocity) {
	if(maxAngularVelocity > MAX_MOTOR_VELOCITY) {
		maxAngularVelocity = MAX_MOTOR_VELOCITY;
	}
	if(maxAngularVelocity < 0) {
		maxAngularVelocity = 0;
	}
	this->maxAngularVelocity = maxAngularVelocity;
}

int Motor::getMaxAngularVelocity() const { return this->maxAngularVelocity; }

MachineState Motor::getState() const { return this->state; }

RunPhase Motor::getPhase() const { return this->phase; }

StopReason Motor::getStopReason() const { return this->stopReason; }

Commodity Motor::getPaperUpStatus() const { return this->paperUpStatus; }

Commodity Motor::getPaperDownStatus() const { return this->paperDownStatus; }

/* ------------------------------------------------------------------ */
/* Bucle principal                                                     */
/* ------------------------------------------------------------------ */
void Motor::run(void* data) {
	(void)data;
	TickType_t xDelay = 1 / portTICK_PERIOD_MS;

	Wire.begin(4, 16);

	Adafruit_PWMServoDriver motorControl(0x40, Wire);
	motorControl.begin();
	motorControl.setPin(0, 0);
	motorControl.setPin(1, 0);
	motorControl.setPin(2, 0);
	motorControl.setPin(3, 0);
	motorControl.setPin(4, 0);
	motorControl.setPin(5, 0);
	motorControl.setPin(6, 0);
	motorControl.setPin(7, 0); // Attached to this motor
	motorControl.setOscillatorFrequency(27000000);
	motorControl.setPWMFreq(1000);

	Adafruit_PCF8574 remoteControl; // lasers for papers and button inputs

	if(!remoteControl.begin(0x24, &Wire)) {
		Serial.println("Couldn't find PCF8574 in 0x24");
	}
	else {
		remoteControl.pinMode(PIN_SPIN, INPUT_PULLUP);
		remoteControl.pinMode(PIN_PAPER_DOWN, INPUT_PULLUP);
		remoteControl.pinMode(PIN_PAPER_UP, INPUT_PULLUP);
		remoteControl.pinMode(PIN_TEST, INPUT_PULLUP);

		remoteControl.pinMode(PIN_MOTOR, OUTPUT);
		remoteControl.pinMode(PIN_ELECTROVALVE, OUTPUT);

		remoteControl.digitalWrite(PIN_MOTOR, HIGH);
		remoteControl.digitalWrite(PIN_ELECTROVALVE, LOW);
	}

	bool previousSpinRead = false;
	bool previousTestActive = false;
	bool previousMotorOn = false;
	bool previousValveOn = false;
	int lastPwm = -1;

	while(1) {
		vTaskDelay(xDelay);

		/* TEST: solo se permite desde IDLE y vuelve a IDLE. */
		const bool testActive = !remoteControl.digitalRead(PIN_TEST);
		if(testActive && !previousTestActive) {
			this->enterTest();
		}
		else if(!testActive && previousTestActive) {
			this->exitTest();
		}
		previousTestActive = testActive;

		/* Sensores de papel: LOW = presente, HIGH = corte (activo a bajo). */
		if(!remoteControl.digitalRead(PIN_PAPER_UP)) {
			if(this->paperUpStatus != Commodity::PRESENT) {
				this->paperUpStatus = Commodity::PRESENT;
				Serial.print("Paper up present\n");
			}
		}
		else {
			if(this->paperUpStatus != Commodity::CUT) {
				this->paperUpStatus = Commodity::CUT;
				Serial.print("Paper up cut\n");
			}
		}

		if(!remoteControl.digitalRead(PIN_PAPER_DOWN)) {
			if(this->paperDownStatus != Commodity::PRESENT) {
				this->paperDownStatus = Commodity::PRESENT;
				Serial.print("Paper down present\n");
			}
		}
		else {
			if(this->paperDownStatus != Commodity::CUT) {
				this->paperDownStatus = Commodity::CUT;
				Serial.print("Paper down cut\n");
			}
		}

		/* Corte de papel en marcha o pausa -> STOPPED con motivo. */
		if((this->state == MachineState::RUNNING ||
		    this->state == MachineState::PAUSED) &&
		   (this->paperUpStatus == Commodity::CUT ||
		    this->paperDownStatus == Commodity::CUT)) {
			this->paperCut(this->paperUpStatus == Commodity::CUT);
		}

		/* Conteo de vueltas (solo en RUNNING). */
		const bool spinRead = remoteControl.digitalRead(PIN_SPIN);
		if(spinRead && !previousSpinRead &&
		   this->state == MachineState::RUNNING) {
			this->incrementCurrentSpinsQuantity();
		}
		previousSpinRead = spinRead;

		/* Desaceleración y fin de ciclo. */
		if(this->state == MachineState::RUNNING) {
			if(this->phase != RunPhase::DECELERATING &&
			   this->maxSpinsQuantity > 0) {
				unsigned int step = this->maxAngularVelocity / 55;
				if(step == 0) {
					step = 1;
				}
				unsigned int delta =
					this->maxSpinsQuantity * step / 100;
				if(delta > step) {
					delta = step;
				}
				if(this->currentSpinsQuantity >
				   (this->maxSpinsQuantity - delta)) {
					this->phase = RunPhase::DECELERATING;
					this->startRamp();
				}
			}

			if(this->currentSpinsQuantity >= this->maxSpinsQuantity) {
				this->angularVelocity = 0;
				this->phase = RunPhase::STEADY;
				this->stopRamp();
				this->spinsAtStop = this->currentSpinsQuantity;
				this->state = MachineState::COMPLETED;
				log_event("COMPLETED spins=%u",
				          this->currentSpinsQuantity);
			}
		}

		/* Actuadores (solo se escriben cuando cambian). */
		const bool motorOn = (this->state == MachineState::RUNNING) ||
		                     (this->state == MachineState::TEST);
		const bool valveOn = motorOn;
		if(motorOn != previousMotorOn) {
			remoteControl.digitalWrite(PIN_MOTOR, motorOn ? LOW : HIGH);
			previousMotorOn = motorOn;
		}
		if(valveOn != previousValveOn) {
			remoteControl.digitalWrite(PIN_ELECTROVALVE,
			                           valveOn ? LOW : HIGH);
			previousValveOn = valveOn;
		}

		const int pwm = motorOn ? this->angularVelocity : 0;
		if(pwm != lastPwm) {
			motorControl.setPin(7, pwm);
			lastPwm = pwm;
		}
	}
}

void Motor::parseIncome(void * data) {
	(void)data;
}
