#include "Motor.hpp"

#include <Adafruit_PCF8574.h>
#include <Adafruit_PWMServoDriver.h>
#include <cmath>

#include "Stone_HMI_Define.h"
#include "esp_timer.h"
#include "log_store.hpp"
#include "nvs.h"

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
	  spinsAtStop(0),
	  refSpeed(0.0f),
	  measSpeed(0.0f),
	  piIntegral(0.0f),
	  vPeak(0.0f),
	  kp(50.0f),
	  ki(25.0f),
	  kd(2.0f),
	  vMin(0.3f),
	  vMaxScale(3.0f),
	  accel(0.5f),
	  derivFiltered(0.0f),
	  lastMeas(0.0f),
	  lastOutput(0.0f),
	  pulseSeen(false),
	  lastPulseUs(0),
	  lastProfileUs(0),
	  startUs(0),
	  controlCounter(0) {
	this->maxAngularVelocity = this->control->getMaxVelocity();
	this->maxSpinsQuantity =
	    this->control->getRollQuantity(this->control->getSelectedRoll());
	this->loadControlGains();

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
	this->refSpeed = 0.0f;
	this->measSpeed = 0.0f;
	this->piIntegral = 0.0f;
	this->derivFiltered = 0.0f;
	this->lastMeas = 0.0f;
	this->lastOutput = 0.0f;
	this->pulseSeen = false;
	this->controlCounter = 0;
	this->lastPulseUs = esp_timer_get_time();
	this->lastProfileUs = this->lastPulseUs;
	this->startUs = this->lastPulseUs;

	const float vmax = this->maxAngularVelocity * this->vMaxScale / 1200.0f;
	const float crawl = (this->vMin < vmax) ? this->vMin : vmax;
	this->vPeak =
	    sqrtf(this->accel * (float)this->maxSpinsQuantity +
	          crawl * crawl * 0.5f);
	if(this->vPeak > vmax) {
		this->vPeak = vmax;
	}
	if(this->vPeak < 0.05f) {
		this->vPeak = 0.05f;
	}
}

void Motor::goStopped(StopReason reason) {
	this->spinsAtStop = this->currentSpinsQuantity;
	this->stopReason = reason;
	this->state = MachineState::STOPPED;
	this->angularVelocity = 0;
	this->refSpeed = 0.0f;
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
	this->refSpeed = 0.0f;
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
	if(this->state == MachineState::COMPLETED) {
		/* En “finish”, Parar vuelve a IDLE reiniciando el contador. */
		this->currentSpinsQuantity = 0;
		this->spinsAtStop = 0;
		this->stopReason = StopReason::NONE;
		this->angularVelocity = 0;
		this->refSpeed = 0.0f;
		this->state = MachineState::IDLE;
		log_event("COMPLETED->IDLE");
		return;
	}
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

float Motor::getReferenceSpeed() const { return this->refSpeed; }

float Motor::getMeasuredSpeed() const { return this->measSpeed; }

int Motor::getOutputUnits() const { return this->angularVelocity; }

float Motor::getKp() const { return this->kp; }

float Motor::getKi() const { return this->ki; }

float Motor::getKd() const { return this->kd; }

float Motor::getMinSpeed() const { return this->vMin; }

float Motor::getMaxSpeed() const { return this->vMaxScale; }

float Motor::getAccel() const { return this->accel; }

void Motor::loadControlGains() {
	nvs_handle_t handle;
	if(nvs_open("ctrl", NVS_READWRITE, &handle) != ESP_OK) {
		return;
	}
	uint32_t value = 0;

	/* Migración: la versión 1 usaba PI con valores más agresivos. Al pasar a
	 * PID reseteamos una vez a los valores suaves por defecto. */
	uint32_t version = 0;
	nvs_get_u32(handle, "ver", &version);
	if(version < 2) {
		this->kp = 50.0f;
		this->ki = 25.0f;
		this->kd = 2.0f;
		this->vMin = 0.3f;
		this->vMaxScale = 3.0f;
		this->accel = 0.5f;
		nvs_set_u32(handle, "kp_x100", (uint32_t)(this->kp * 100.0f + 0.5f));
		nvs_set_u32(handle, "ki_x100", (uint32_t)(this->ki * 100.0f + 0.5f));
		nvs_set_u32(handle, "kd_x100", (uint32_t)(this->kd * 100.0f + 0.5f));
		nvs_set_u32(handle, "vmin_x1000",
		            (uint32_t)(this->vMin * 1000.0f + 0.5f));
		nvs_set_u32(handle, "vmax_x1000",
		            (uint32_t)(this->vMaxScale * 1000.0f + 0.5f));
		nvs_set_u32(handle, "accel_x1000",
		            (uint32_t)(this->accel * 1000.0f + 0.5f));
		nvs_set_u32(handle, "ver", 3);
		nvs_commit(handle);
		nvs_close(handle);
		return;
	}

	if(nvs_get_u32(handle, "kp_x100", &value) == ESP_OK) {
		this->kp = value / 100.0f;
	}
	if(nvs_get_u32(handle, "ki_x100", &value) == ESP_OK) {
		this->ki = value / 100.0f;
	}
	if(nvs_get_u32(handle, "kd_x100", &value) == ESP_OK) {
		this->kd = value / 100.0f;
	}
	if(nvs_get_u32(handle, "vmin_x1000", &value) == ESP_OK) {
		this->vMin = value / 1000.0f;
	}
	if(nvs_get_u32(handle, "vmax_x1000", &value) == ESP_OK) {
		this->vMaxScale = value / 1000.0f;
	}
	if(nvs_get_u32(handle, "accel_x1000", &value) == ESP_OK) {
		this->accel = value / 1000.0f;
	}

	/* Migración v3: Ki=10 era demasiado lento para corregir el desvío del
	 * VFD. Subimos solo el Ki si venía del valor por defecto antiguo. */
	if(version < 3) {
		if(this->ki < 20.0f) {
			this->ki = 25.0f;
		}
		nvs_set_u32(handle, "ki_x100", (uint32_t)(this->ki * 100.0f + 0.5f));
		nvs_set_u32(handle, "ver", 3);
		nvs_commit(handle);
	}
	nvs_close(handle);
}

void Motor::saveControlGains() {
	nvs_handle_t handle;
	if(nvs_open("ctrl", NVS_READWRITE, &handle) != ESP_OK) {
		return;
	}
	nvs_set_u32(handle, "kp_x100", (uint32_t)(this->kp * 100.0f + 0.5f));
	nvs_set_u32(handle, "ki_x100", (uint32_t)(this->ki * 100.0f + 0.5f));
	nvs_set_u32(handle, "kd_x100", (uint32_t)(this->kd * 100.0f + 0.5f));
	nvs_set_u32(handle, "vmin_x1000",
	            (uint32_t)(this->vMin * 1000.0f + 0.5f));
	nvs_set_u32(handle, "vmax_x1000",
	            (uint32_t)(this->vMaxScale * 1000.0f + 0.5f));
	nvs_set_u32(handle, "accel_x1000",
	            (uint32_t)(this->accel * 1000.0f + 0.5f));
	nvs_set_u32(handle, "ver", 2);
	nvs_commit(handle);
	nvs_close(handle);
}

void Motor::setControlGains(float newKp, float newKi, float newKd,
                            float minSpeed, float maxSpeed, float accel) {
	if(newKp < 0.0f) newKp = 0.0f;
	if(newKi < 0.0f) newKi = 0.0f;
	if(newKd < 0.0f) newKd = 0.0f;
	if(minSpeed < 0.0f) minSpeed = 0.0f;
	if(maxSpeed < 0.1f) maxSpeed = 0.1f;
	if(maxSpeed > 10.0f) maxSpeed = 10.0f;
	if(accel < 0.05f) accel = 0.05f;
	if(accel > 2.0f) accel = 2.0f;
	this->kp = newKp;
	this->ki = newKi;
	this->kd = newKd;
	this->vMin = minSpeed;
	this->vMaxScale = maxSpeed;
	this->accel = accel;
	this->saveControlGains();
	log_event("CTRL_SAVE kp=%.1f ki=%.1f kd=%.1f vmin=%.2f vmax=%.2f a=%.2f",
	          this->kp, this->ki, this->kd, this->vMin, this->vMaxScale,
	          this->accel);
}

void Motor::updateSpeedLoop(float dt) {
	/* Pendiente máxima de salida: 400 unidades/s (0->1200 en 3 s). */
	const float slewRate = 400.0f;
	/* Rampa del empujón de arranque: mínimo 80 unidades en 1500 ms. */
	const float startMin = 80.0f;
	const float startRampSec = 1.5f;

	const float a = this->accel;
	const float vmax = this->maxAngularVelocity * this->vMaxScale / 1200.0f;
	/* Feedforward coherente con la escala: 1200 unidades = vMaxScale rev/s. */
	const float ffGain = 1200.0f / this->vMaxScale;
	const float crawl = (this->vMin < vmax) ? this->vMin : vmax;
	const float remaining =
	    (float)this->maxSpinsQuantity - (float)this->currentSpinsQuantity;

	this->vPeak =
	    sqrtf(a * (float)this->maxSpinsQuantity + crawl * crawl * 0.5f);
	if(this->vPeak > vmax) {
		this->vPeak = vmax;
	}
	if(this->vPeak < 0.05f) {
		this->vPeak = 0.05f;
	}

	const float decelDistance =
	    (this->refSpeed * this->refSpeed - crawl * crawl) / (2.0f * a);

	if(remaining > decelDistance) {
		if(this->refSpeed < this->vPeak) {
			this->refSpeed += a * dt;
			if(this->refSpeed > this->vPeak) {
				this->refSpeed = this->vPeak;
			}
		}
		this->phase = (this->refSpeed < this->vPeak)
		                  ? RunPhase::ACCELERATING
		                  : RunPhase::STEADY;
	} else {
		if(this->refSpeed > crawl) {
			this->refSpeed -= a * dt;
			if(this->refSpeed < crawl) {
				this->refSpeed = crawl;
			}
		}
		this->phase = RunPhase::DECELERATING;
	}

	++this->controlCounter;
	if(this->controlCounter < 20) {
		return;
	}
	this->controlCounter = 0;

	/* PID con derivada sobre la medición (evita derivative kick). */
	const float error = this->refSpeed - this->measSpeed;

	/* Anti-windup condicional: no integrar si saturado y el error empuja
	 * más allá del límite. */
	const bool saturatedHigh = (this->lastOutput >= 1199.0f) && (error > 0.0f);
	const bool saturatedLow = (this->lastOutput <= 1.0f) && (error < 0.0f);
	if(!saturatedHigh && !saturatedLow) {
		this->piIntegral += error * 0.02f;
		if(this->piIntegral > 2000.0f) this->piIntegral = 2000.0f;
		if(this->piIntegral < -2000.0f) this->piIntegral = -2000.0f;
	}

	/* Derivada de la medición filtrada. */
	const float deriv = -(this->measSpeed - this->lastMeas) / 0.02f;
	this->derivFiltered = 0.8f * this->derivFiltered + 0.2f * deriv;
	this->lastMeas = this->measSpeed;

	float output = ffGain * this->refSpeed + this->kp * error +
	               this->ki * this->piIntegral + this->kd * this->derivFiltered;

	/* Empujón de arranque rampeado hasta el primer pulso. */
	if(!this->pulseSeen && this->refSpeed > 0.05f) {
		const float elapsed = (esp_timer_get_time() - this->startUs) / 1000000.0f;
		float ramp = startMin * (elapsed / startRampSec);
		if(ramp > startMin) {
			ramp = startMin;
		}
		if(output < ramp) {
			output = ramp;
		}
	}

	if(output < 0.0f) output = 0.0f;
	if(output > 1200.0f) output = 1200.0f;

	/* Límite de pendiente de la salida (slew rate). */
	const float maxStep = slewRate * 0.02f;
	if(output > this->lastOutput + maxStep) {
		output = this->lastOutput + maxStep;
	}
	if(output < this->lastOutput - maxStep) {
		output = this->lastOutput - maxStep;
	}
	this->lastOutput = output;
	this->angularVelocity = (int)output;

	/* Protección: sin pulsos durante 10 s en marcha. */
	const int64_t now = esp_timer_get_time();
	if(this->refSpeed > 0.05f && (now - this->lastPulseUs) > 10000000LL) {
		Serial.print("Sensor de vueltas sin pulsos\n");
		log_event("SENSOR_LOST spins=%u", this->currentSpinsQuantity);
		this->goStopped(StopReason::OTHER);
	}
}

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

		/* Conteo de vueltas + medición de velocidad (1 pulso/vuelta). */
		const bool spinRead = remoteControl.digitalRead(PIN_SPIN);
		if(spinRead && !previousSpinRead &&
		   this->state == MachineState::RUNNING) {
			this->incrementCurrentSpinsQuantity();
			const int64_t pulseUs = esp_timer_get_time();
			if(!this->pulseSeen) {
				this->pulseSeen = true;
				this->lastPulseUs = pulseUs;
			} else {
				const float period =
				    (pulseUs - this->lastPulseUs) / 1000000.0f;
				if(period > 0.02f) {
					const float instant = 1.0f / period;
					this->measSpeed =
					    (this->measSpeed > 0.0f)
					        ? (this->measSpeed * 0.6f + instant * 0.4f)
					        : instant;
				}
				this->lastPulseUs = pulseUs;
			}
		}
		previousSpinRead = spinRead;

		/* Perfil trapezoidal + PI (solo en RUNNING). */
		if(this->state == MachineState::RUNNING) {
			const int64_t nowUs = esp_timer_get_time();
			float dt = (nowUs - this->lastProfileUs) / 1000000.0f;
			if(dt < 0.0005f) {
				dt = 0.0005f;
			}
			if(dt > 0.05f) {
				dt = 0.05f;
			}
			this->lastProfileUs = nowUs;

			this->updateSpeedLoop(dt);

			if(this->state == MachineState::RUNNING &&
			   this->currentSpinsQuantity >= this->maxSpinsQuantity) {
				this->angularVelocity = 0;
				this->refSpeed = 0.0f;
				this->phase = RunPhase::STEADY;
				this->spinsAtStop = this->currentSpinsQuantity;
				this->state = MachineState::COMPLETED;
				log_event("COMPLETED spins=%u vreal=%.2f",
				          this->currentSpinsQuantity, this->measSpeed);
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
